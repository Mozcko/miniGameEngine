// mge mesh optimize / mge mesh lod (#384). The CLI may print with std::cout (see Main.cpp).
#include "MeshTools.h"

#include <mge/procgen/MeshData.h>

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace mge::cli {

    namespace {

        using json::Value;

        constexpr std::uint32_t kGlbMagic = 0x46546C67;  // "glTF"
        constexpr std::uint32_t kChunkJson = 0x4E4F534A; // "JSON"
        constexpr std::uint32_t kChunkBin = 0x004E4942;  // "BIN\0"
        constexpr int kArrayBuffer = 34962;              // bufferView.target for vertex attributes
        constexpr int kElementArrayBuffer = 34963;       // … and for indices
        constexpr int kFloat = 5126, kByte = 5120, kUnsignedByte = 5121, kShort = 5122, kUnsignedShort = 5123,
                      kUnsignedInt = 5125;

        // --- Bytes, base64, files ---

        std::uint32_t readU32(const std::uint8_t* p) {
            return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
                   (std::uint32_t(p[3]) << 24);
        }

        void appendU32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
        }

        void alignTo(std::vector<std::uint8_t>& bytes, std::size_t alignment, std::uint8_t pad = 0) {
            while (bytes.size() % alignment != 0) bytes.push_back(pad);
        }

        const char kBase64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

        std::string base64Encode(const std::vector<std::uint8_t>& data) {
            std::string out;
            out.reserve((data.size() + 2) / 3 * 4);
            for (std::size_t i = 0; i < data.size(); i += 3) {
                const std::uint32_t b0 = data[i];
                const std::uint32_t b1 = i + 1 < data.size() ? data[i + 1] : 0;
                const std::uint32_t b2 = i + 2 < data.size() ? data[i + 2] : 0;
                const std::uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
                out.push_back(kBase64[(triple >> 18) & 63]);
                out.push_back(kBase64[(triple >> 12) & 63]);
                out.push_back(i + 1 < data.size() ? kBase64[(triple >> 6) & 63] : '=');
                out.push_back(i + 2 < data.size() ? kBase64[triple & 63] : '=');
            }
            return out;
        }

        bool base64Decode(std::string_view text, std::vector<std::uint8_t>& out) {
            int table[256];
            std::fill(std::begin(table), std::end(table), -1);
            for (int i = 0; i < 64; ++i) table[static_cast<unsigned char>(kBase64[i])] = i;
            std::uint32_t acc = 0;
            int bits = 0;
            for (const char c : text) {
                if (c == '=') break;
                if (c == '\n' || c == '\r' || c == ' ') continue;
                const int v = table[static_cast<unsigned char>(c)];
                if (v < 0) return false;
                acc = (acc << 6) | static_cast<std::uint32_t>(v);
                bits += 6;
                if (bits >= 8) {
                    bits -= 8;
                    out.push_back(static_cast<std::uint8_t>(acc >> bits));
                }
            }
            return true;
        }

        bool readFile(const std::filesystem::path& file, std::vector<std::uint8_t>& out) {
            std::ifstream in(file, std::ios::binary);
            if (!in) return false;
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            return true;
        }

        // --- glTF accessors ---

        std::size_t componentSize(int componentType) {
            switch (componentType) {
            case kByte:
            case kUnsignedByte: return 1;
            case kShort:
            case kUnsignedShort: return 2;
            case kUnsignedInt:
            case kFloat: return 4;
            default: return 0;
            }
        }

        std::size_t componentCount(const std::string& type) {
            if (type == "SCALAR") return 1;
            if (type == "VEC2") return 2;
            if (type == "VEC3") return 3;
            if (type == "VEC4" || type == "MAT2") return 4;
            if (type == "MAT3") return 9;
            if (type == "MAT4") return 16;
            return 0;
        }

        const char* typeName(std::size_t components) {
            switch (components) {
            case 1: return "SCALAR";
            case 2: return "VEC2";
            case 3: return "VEC3";
            default: return "VEC4";
            }
        }

        // An accessor as tightly packed elements
        struct Stream {
            int componentType = kFloat;
            std::size_t components = 0;
            bool normalized = false;
            std::size_t count = 0;
            std::vector<std::uint8_t> bytes; // count × elementSize()
            std::size_t elementSize() const { return componentSize(componentType) * components; }
        };

        bool readStream(const GltfDocument& doc, int accessorIndex, Stream& out, std::string& error) {
            const Value& accessors = doc.json["accessors"];
            if (accessorIndex < 0 || static_cast<std::size_t>(accessorIndex) >= accessors.size()) {
                error = "accessor " + std::to_string(accessorIndex) + " does not exist";
                return false;
            }
            const Value& a = accessors[static_cast<std::size_t>(accessorIndex)];
            if (a.contains("sparse")) {
                error = "accessor " + std::to_string(accessorIndex) + " is sparse (not supported)";
                return false;
            }
            out.componentType = a.integer("componentType");
            out.components = componentCount(a.string("type"));
            out.normalized = a.boolean("normalized");
            out.count = static_cast<std::size_t>(a.number("count"));
            const std::size_t element = out.elementSize();
            if (element == 0) {
                error = "accessor " + std::to_string(accessorIndex) + " has an unknown type";
                return false;
            }
            out.bytes.assign(out.count * element, 0);
            if (!a.contains("bufferView")) return true; // All zeros (glTF allows it)
            const Value& views = doc.json["bufferViews"];
            const auto viewIndex = static_cast<std::size_t>(a.integer("bufferView"));
            if (viewIndex >= views.size()) {
                error = "accessor " + std::to_string(accessorIndex) + ": missing buffer view";
                return false;
            }
            const Value& view = views[viewIndex];
            const auto bufferIndex = static_cast<std::size_t>(view.integer("buffer"));
            if (bufferIndex >= doc.buffers.size()) {
                error = "buffer view " + std::to_string(viewIndex) + ": missing buffer";
                return false;
            }
            const std::vector<std::uint8_t>& buffer = doc.buffers[bufferIndex];
            const auto stride =
                static_cast<std::size_t>(view.integer("byteStride", static_cast<int>(element)));
            const auto base = static_cast<std::size_t>(view.number("byteOffset")) +
                              static_cast<std::size_t>(a.number("byteOffset"));
            if (out.count > 0 && base + (out.count - 1) * stride + element > buffer.size()) {
                error = "accessor " + std::to_string(accessorIndex) + " reads past the end of its buffer";
                return false;
            }
            for (std::size_t i = 0; i < out.count; ++i)
                std::memcpy(out.bytes.data() + i * element, buffer.data() + base + i * stride, element);
            return true;
        }

        double componentValue(const std::uint8_t* p, int componentType, bool normalized) {
            switch (componentType) {
            case kFloat: {
                float f;
                std::memcpy(&f, p, 4);
                return f;
            }
            case kByte: {
                const auto v = static_cast<std::int8_t>(p[0]);
                return normalized ? std::max(v / 127.0, -1.0) : v;
            }
            case kUnsignedByte: return normalized ? p[0] / 255.0 : p[0];
            case kShort: {
                std::int16_t v;
                std::memcpy(&v, p, 2);
                return normalized ? std::max(v / 32767.0, -1.0) : v;
            }
            case kUnsignedShort: {
                std::uint16_t v;
                std::memcpy(&v, p, 2);
                return normalized ? v / 65535.0 : v;
            }
            case kUnsignedInt: {
                std::uint32_t v;
                std::memcpy(&v, p, 4);
                return v;
            }
            default: return 0.0;
            }
        }

        // The stored value of one component (not normalized): what accessor.min/max hold
        double rawValue(const Stream& s, std::size_t element, std::size_t component) {
            const std::size_t size = componentSize(s.componentType);
            return componentValue(s.bytes.data() + element * s.elementSize() + component * size,
                                  s.componentType, false);
        }

        std::vector<float> toFloats(const Stream& s, std::size_t components) {
            std::vector<float> out(s.count * components, 0.0f);
            const std::size_t size = componentSize(s.componentType);
            for (std::size_t i = 0; i < s.count; ++i)
                for (std::size_t c = 0; c < components && c < s.components; ++c)
                    out[i * components + c] = static_cast<float>(componentValue(
                        s.bytes.data() + i * s.elementSize() + c * size, s.componentType, s.normalized));
            return out;
        }

        std::vector<std::uint32_t> toIndices(const Stream& s) {
            std::vector<std::uint32_t> out(s.count);
            for (std::size_t i = 0; i < s.count; ++i) out[i] = static_cast<std::uint32_t>(rawValue(s, i, 0));
            return out;
        }

        // --- Writing new data into the document ---

        // New bytes go into one extra buffer, merged with the others by writeGltfDocument
        struct Writer {
            GltfDocument& doc;
            std::size_t buffer;

            explicit Writer(GltfDocument& d) : doc(d), buffer(d.buffers.size()) {
                doc.buffers.emplace_back();
                doc.json.object()["buffers"].array().push_back(
                    Value(Value::Object{{"byteLength", Value(0)}}));
            }

            int addView(const std::vector<std::uint8_t>& bytes, int target, std::size_t stride = 0) {
                std::vector<std::uint8_t>& out = doc.buffers[buffer];
                alignTo(out, 4);
                Value::Object view{{"buffer", Value(static_cast<int>(buffer))},
                                   {"byteOffset", Value(static_cast<double>(out.size()))},
                                   {"byteLength", Value(static_cast<double>(bytes.size()))},
                                   {"target", Value(target)}};
                if (stride > 0) view["byteStride"] = Value(static_cast<double>(stride));
                out.insert(out.end(), bytes.begin(), bytes.end());
                doc.json.object()["buffers"].array()[buffer].object()["byteLength"] =
                    Value(static_cast<double>(out.size()));
                Value::Array& views = doc.json.object()["bufferViews"].array();
                views.push_back(Value(std::move(view)));
                return static_cast<int>(views.size()) - 1;
            }

            int addAccessor(Value::Object accessor) {
                Value::Array& accessors = doc.json.object()["accessors"].array();
                accessors.push_back(Value(std::move(accessor)));
                return static_cast<int>(accessors.size()) - 1;
            }

            int addIndices(const std::vector<std::uint32_t>& indices, std::size_t vertexCount) {
                std::vector<std::uint8_t> bytes;
                const bool wide = vertexCount > 65535;
                for (const std::uint32_t i : indices) {
                    if (wide) {
                        appendU32(bytes, i);
                    } else {
                        bytes.push_back(static_cast<std::uint8_t>(i));
                        bytes.push_back(static_cast<std::uint8_t>(i >> 8));
                    }
                }
                const int view = addView(bytes, kElementArrayBuffer);
                return addAccessor({{"bufferView", Value(view)},
                                    {"componentType", Value(wide ? kUnsignedInt : kUnsignedShort)},
                                    {"count", Value(static_cast<double>(indices.size()))},
                                    {"type", Value("SCALAR")}});
            }

            // A vertex stream; `like` = the accessor it replaces (name, min/max presence)
            int addVertexStream(const Stream& s, const Value& like) {
                const std::size_t element = s.elementSize();
                const std::size_t stride = (element + 3) / 4 * 4; // Vertex attributes need 4-byte strides
                std::vector<std::uint8_t> bytes(s.count * stride, 0);
                for (std::size_t i = 0; i < s.count; ++i)
                    std::memcpy(bytes.data() + i * stride, s.bytes.data() + i * element, element);
                const int view = addView(bytes, kArrayBuffer, stride != element ? stride : 0);
                Value::Object accessor{{"bufferView", Value(view)},
                                       {"componentType", Value(s.componentType)},
                                       {"count", Value(static_cast<double>(s.count))},
                                       {"type", Value(typeName(s.components))}};
                if (s.normalized) accessor["normalized"] = Value(true);
                if (like.contains("name")) accessor["name"] = like["name"];
                if (like.contains("min") || like.contains("max")) {
                    Value::Array lo, hi;
                    for (std::size_t c = 0; c < s.components; ++c) {
                        double mn = std::numeric_limits<double>::max(), mx = -mn;
                        for (std::size_t i = 0; i < s.count; ++i) {
                            const double v = rawValue(s, i, c);
                            mn = std::min(mn, v);
                            mx = std::max(mx, v);
                        }
                        if (s.count == 0) mn = mx = 0.0;
                        lo.push_back(Value(mn));
                        hi.push_back(Value(mx));
                    }
                    accessor["min"] = Value(std::move(lo));
                    accessor["max"] = Value(std::move(hi));
                }
                return addAccessor(std::move(accessor));
            }
        };

        // --- Quantization (KHR_mesh_quantization) ---

        Stream quantize(const Stream& s, int componentType, bool normalized) {
            const std::vector<float> values = toFloats(s, s.components);
            Stream out;
            out.componentType = componentType;
            out.components = s.components;
            out.normalized = normalized;
            out.count = s.count;
            out.bytes.resize(out.count * out.elementSize());
            for (std::size_t i = 0; i < values.size(); ++i) {
                const float v = values[i];
                std::uint8_t* p = out.bytes.data() + i * componentSize(componentType);
                if (componentType == kByte) {
                    const auto q = static_cast<std::int8_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 127.0f));
                    std::memcpy(p, &q, 1);
                } else if (componentType == kUnsignedByte) {
                    p[0] = static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
                } else if (componentType == kUnsignedShort) {
                    const auto q =
                        static_cast<std::uint16_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 65535.0f));
                    std::memcpy(p, &q, 2);
                }
            }
            return out;
        }

        // The stream as it should be written with --quantize (or unchanged)
        Stream quantizedStream(const std::string& attribute, const Stream& s, bool& quantized) {
            if (s.componentType != kFloat) return s;
            if (attribute == "NORMAL" && s.components == 3) {
                quantized = true;
                return quantize(s, kByte, true);
            }
            if (attribute == "TANGENT" && s.components == 4) {
                quantized = true;
                return quantize(s, kByte, true);
            }
            if (attribute.rfind("COLOR_", 0) == 0 && s.components == 4) {
                return quantize(s, kUnsignedByte, true); // Core glTF: no extension needed
            }
            if (attribute.rfind("TEXCOORD_", 0) == 0 && s.components == 2) {
                const std::vector<float> v = toFloats(s, 2);
                if (std::all_of(v.begin(), v.end(), [](float x) { return x >= 0.0f && x <= 1.0f; })) {
                    quantized = true;
                    return quantize(s, kUnsignedShort, true);
                }
            }
            return s;
        }

        void addExtension(GltfDocument& doc, const char* name, bool required) {
            const auto add = [&](const char* key) {
                Value::Array& list = doc.json.object()[key].array();
                if (std::none_of(list.begin(), list.end(),
                                 [&](const Value& v) { return v.asString() == name; }))
                    list.push_back(Value(name));
            };
            add("extensionsUsed");
            if (required) add("extensionsRequired");
        }

        // --- Statistics ---

        MeshStats statsOf(const std::vector<std::uint32_t>& indices, const std::vector<float>& positions,
                          std::size_t vertexCount) {
            MeshStats stats;
            stats.vertices = vertexCount;
            stats.triangles = indices.size() / 3;
            if (indices.empty() || vertexCount == 0) return stats;
            const meshopt_VertexCacheStatistics cache =
                meshopt_analyzeVertexCache(indices.data(), indices.size(), vertexCount, 16, 0, 0);
            stats.acmr = cache.acmr;
            stats.atvr = cache.atvr;
            const meshopt_OverdrawStatistics overdraw = meshopt_analyzeOverdraw(
                indices.data(), indices.size(), positions.data(), vertexCount, sizeof(float) * 3);
            stats.overdraw = overdraw.overdraw;
            return stats;
        }

        void accumulate(MeshStats& total, const MeshStats& s) {
            const double triangles = static_cast<double>(total.triangles + s.triangles);
            const double vertices = static_cast<double>(total.vertices + s.vertices);
            if (triangles > 0) {
                total.acmr =
                    (total.acmr * double(total.triangles) + s.acmr * double(s.triangles)) / triangles;
                total.overdraw =
                    (total.overdraw * double(total.triangles) + s.overdraw * double(s.triangles)) / triangles;
            }
            if (vertices > 0)
                total.atvr = (total.atvr * double(total.vertices) + s.atvr * double(s.vertices)) / vertices;
            total.triangles += s.triangles;
            total.vertices += s.vertices;
        }

        Value statsJson(const MeshStats& s) {
            return Value(Value::Object{{"vertices", Value(static_cast<double>(s.vertices))},
                                       {"triangles", Value(static_cast<double>(s.triangles))},
                                       {"acmr", Value(std::round(s.acmr * 1000.0) / 1000.0)},
                                       {"atvr", Value(std::round(s.atvr * 1000.0) / 1000.0)},
                                       {"overdraw", Value(std::round(s.overdraw * 1000.0) / 1000.0)}});
        }

        // The accessors a primitive's vertices live in (attributes + morph targets), as a sharing key
        std::vector<int> vertexAccessors(const Value& primitive) {
            std::vector<int> out;
            for (const auto& [name, index] : primitive["attributes"].asObject()) out.push_back(index.asInt());
            for (const Value& target : primitive["targets"].asArray())
                for (const auto& [name, index] : target.asObject()) out.push_back(index.asInt());
            std::sort(out.begin(), out.end());
            return out;
        }

        bool readTriangles(const GltfDocument& doc, const Value& primitive, std::size_t& vertexCount,
                           std::vector<std::uint32_t>& indices, std::vector<float>& positions,
                           std::string& why) {
            if (primitive.integer("mode", 4) != 4) {
                why = "not a triangle list";
                return false;
            }
            if (primitive["extensions"].contains("KHR_draco_mesh_compression") ||
                primitive["extensions"].contains("EXT_meshopt_compression")) {
                why = "compressed";
                return false;
            }
            const Value& attributes = primitive["attributes"];
            if (!attributes.contains("POSITION")) {
                why = "no POSITION";
                return false;
            }
            Stream position;
            if (!readStream(doc, attributes["POSITION"].asInt(), position, why)) return false;
            vertexCount = position.count;
            positions = toFloats(position, 3);
            if (primitive.contains("indices")) {
                Stream index;
                if (!readStream(doc, primitive["indices"].asInt(), index, why)) return false;
                indices = toIndices(index);
            } else {
                indices.resize(vertexCount);
                for (std::size_t i = 0; i < vertexCount; ++i) indices[i] = static_cast<std::uint32_t>(i);
            }
            indices.resize(indices.size() / 3 * 3);
            if (std::any_of(indices.begin(), indices.end(),
                            [&](std::uint32_t i) { return i >= vertexCount; })) {
                why = "indices out of range";
                return false;
            }
            if (indices.empty()) {
                why = "no triangles";
                return false;
            }
            return true;
        }

        // --- Compaction (writeGltfDocument) ---

        // Extensions known not to reference accessors or buffer views beyond the ones handled here
        bool safeToCompact(const Value& json) {
            static const std::set<std::string> kSafe = {
                "KHR_mesh_quantization",      "MSFT_lod",
                "KHR_lights_punctual",        "KHR_texture_transform",
                "KHR_materials_unlit",        "KHR_materials_emissive_strength",
                "KHR_materials_ior",          "KHR_materials_specular",
                "KHR_materials_transmission", "KHR_materials_volume",
                "KHR_materials_clearcoat",    "KHR_materials_sheen",
                "KHR_materials_iridescence",  "KHR_materials_anisotropy",
                "KHR_materials_variants",     "KHR_texture_basisu",
                "EXT_texture_webp",           "EXT_mesh_gpu_instancing",
                "KHR_animation_pointer",      "KHR_materials_dispersion"};
            for (const Value& name : json["extensionsUsed"].asArray())
                if (!kSafe.count(name.asString())) return false;
            return true;
        }

        template <typename Fn> void forEachAccessorRef(Value& json, Fn&& fn) {
            if (json["meshes"].isArray())
                for (Value& mesh : json.object()["meshes"].array()) {
                    if (!mesh["primitives"].isArray()) continue;
                    for (Value& primitive : mesh.object()["primitives"].array()) {
                        Value::Object& p = primitive.object();
                        if (p.count("attributes"))
                            for (auto& [name, index] : p["attributes"].object()) fn(index);
                        if (p.count("indices")) fn(p["indices"]);
                        if (p.count("targets"))
                            for (Value& target : p["targets"].array())
                                for (auto& [name, index] : target.object()) fn(index);
                    }
                }
            if (json["skins"].isArray())
                for (Value& skin : json.object()["skins"].array())
                    if (skin.contains("inverseBindMatrices")) fn(skin.object()["inverseBindMatrices"]);
            if (json["animations"].isArray())
                for (Value& animation : json.object()["animations"].array()) {
                    if (!animation["samplers"].isArray()) continue;
                    for (Value& sampler : animation.object()["samplers"].array()) {
                        if (sampler.contains("input")) fn(sampler.object()["input"]);
                        if (sampler.contains("output")) fn(sampler.object()["output"]);
                    }
                }
            if (json["nodes"].isArray())
                for (Value& node : json.object()["nodes"].array()) {
                    if (!node["extensions"]["EXT_mesh_gpu_instancing"]["attributes"].isObject()) continue;
                    for (auto& [name, index] : node.object()["extensions"]
                                                   .object()["EXT_mesh_gpu_instancing"]
                                                   .object()["attributes"]
                                                   .object())
                        fn(index);
                }
        }

        template <typename Fn> void forEachViewRef(Value& json, Fn&& fn) {
            if (json["accessors"].isArray())
                for (Value& accessor : json.object()["accessors"].array()) {
                    Value::Object& a = accessor.object();
                    if (a.count("bufferView")) fn(a["bufferView"]);
                    if (a.count("sparse")) {
                        Value::Object& sparse = a["sparse"].object();
                        if (sparse.count("indices") && sparse["indices"].contains("bufferView"))
                            fn(sparse["indices"].object()["bufferView"]);
                        if (sparse.count("values") && sparse["values"].contains("bufferView"))
                            fn(sparse["values"].object()["bufferView"]);
                    }
                }
            if (json["images"].isArray())
                for (Value& image : json.object()["images"].array())
                    if (image.contains("bufferView")) fn(image.object()["bufferView"]);
        }

        // Drops unreferenced accessors and views, then merges every view into buffer 0 (returned)
        std::vector<std::uint8_t> compact(GltfDocument& doc) {
            Value& json = doc.json;
            const bool safe = safeToCompact(json);
            const std::size_t accessorCount = json["accessors"].size();
            std::vector<bool> usedAccessor(accessorCount, !safe);
            forEachAccessorRef(json, [&](Value& v) {
                if (v.asInt(-1) >= 0 && std::size_t(v.asInt()) < accessorCount)
                    usedAccessor[std::size_t(v.asInt())] = true;
            });
            std::vector<int> accessorMap(accessorCount, -1);
            Value::Array accessors;
            for (std::size_t i = 0; i < accessorCount; ++i)
                if (usedAccessor[i]) {
                    accessorMap[i] = static_cast<int>(accessors.size());
                    accessors.push_back(json["accessors"][i]);
                }
            forEachAccessorRef(json, [&](Value& v) {
                if (v.asInt(-1) >= 0 && std::size_t(v.asInt()) < accessorCount)
                    v = Value(accessorMap[std::size_t(v.asInt())]);
            });
            if (accessorCount > 0) json.object()["accessors"] = Value(std::move(accessors));

            const std::size_t viewCount = json["bufferViews"].size();
            std::vector<bool> usedView(viewCount, !safe);
            forEachViewRef(json, [&](Value& v) {
                if (v.asInt(-1) >= 0 && std::size_t(v.asInt()) < viewCount)
                    usedView[std::size_t(v.asInt())] = true;
            });
            std::vector<int> viewMap(viewCount, -1);
            Value::Array views;
            std::vector<std::uint8_t> merged;
            for (std::size_t i = 0; i < viewCount; ++i) {
                if (!usedView[i]) continue;
                Value view = json["bufferViews"][i];
                const auto buffer = static_cast<std::size_t>(view.integer("buffer"));
                const auto offset = static_cast<std::size_t>(view.number("byteOffset"));
                const auto length = static_cast<std::size_t>(view.number("byteLength"));
                alignTo(merged, 4);
                const std::size_t start = merged.size();
                if (buffer < doc.buffers.size() && offset + length <= doc.buffers[buffer].size())
                    merged.insert(merged.end(), doc.buffers[buffer].begin() + std::ptrdiff_t(offset),
                                  doc.buffers[buffer].begin() + std::ptrdiff_t(offset + length));
                else
                    merged.resize(merged.size() + length, 0);
                view.object()["buffer"] = Value(0);
                view.object()["byteOffset"] = Value(static_cast<double>(start));
                viewMap[i] = static_cast<int>(views.size());
                views.push_back(std::move(view));
            }
            forEachViewRef(json, [&](Value& v) {
                if (v.asInt(-1) >= 0 && std::size_t(v.asInt()) < viewCount)
                    v = Value(viewMap[std::size_t(v.asInt())]);
            });
            if (viewCount > 0) json.object()["bufferViews"] = Value(std::move(views));
            alignTo(merged, 4);
            doc.buffers.clear();
            return merged;
        }

        std::vector<float> parseFloats(const std::string& text, bool& ok) {
            std::vector<float> out;
            std::stringstream ss(text);
            std::string item;
            ok = true;
            while (std::getline(ss, item, ',')) {
                try {
                    std::size_t used = 0;
                    out.push_back(std::stof(item, &used));
                    if (used != item.size()) ok = false;
                } catch (...) {
                    ok = false;
                }
            }
            return out;
        }

    } // namespace

    // --- Reading and writing documents ---

    bool readGltfDocument(const std::filesystem::path& file, GltfDocument& out, std::string& error) {
        std::vector<std::uint8_t> bytes;
        if (!readFile(file, bytes)) {
            error = "cannot read " + file.string();
            return false;
        }
        std::string_view text;
        std::vector<std::uint8_t> bin;
        bool glb = false;
        if (bytes.size() >= 12 && readU32(bytes.data()) == kGlbMagic) {
            glb = true;
            std::size_t offset = 12;
            const std::size_t total = std::min<std::size_t>(readU32(bytes.data() + 8), bytes.size());
            while (offset + 8 <= total) {
                const std::uint32_t length = readU32(bytes.data() + offset);
                const std::uint32_t type = readU32(bytes.data() + offset + 4);
                if (offset + 8 + length > total) {
                    error = "truncated GLB chunk";
                    return false;
                }
                const auto* data = bytes.data() + offset + 8;
                if (type == kChunkJson)
                    text = std::string_view(reinterpret_cast<const char*>(data), length);
                else if (type == kChunkBin)
                    bin.assign(data, data + length);
                offset += 8 + (length + 3) / 4 * 4;
            }
            if (text.empty()) {
                error = "GLB without a JSON chunk";
                return false;
            }
        } else {
            text = std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        }
        json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            error = "invalid glTF JSON: " + parsed.error;
            return false;
        }
        out.json = std::move(*parsed.value);
        if (!out.json.isObject() || out.json["asset"].string("version") != "2.0") {
            error = "not a glTF 2.0 file";
            return false;
        }
        out.buffers.clear();
        const Value& buffers = out.json["buffers"];
        for (std::size_t i = 0; i < buffers.size(); ++i) {
            const Value& buffer = buffers[i];
            std::vector<std::uint8_t> data;
            if (!buffer.contains("uri")) {
                if (!glb || i != 0) {
                    error = "buffer " + std::to_string(i) + " has no data";
                    return false;
                }
                data = bin;
            } else {
                const std::string uri = buffer.string("uri");
                if (uri.rfind("data:", 0) == 0) {
                    const std::size_t comma = uri.find(',');
                    if (comma == std::string::npos || uri.find(";base64") > comma ||
                        !base64Decode(std::string_view(uri).substr(comma + 1), data)) {
                        error = "buffer " + std::to_string(i) + ": unsupported data URI";
                        return false;
                    }
                } else if (!readFile(file.parent_path() / std::filesystem::u8path(uri), data)) {
                    error = "cannot read buffer " + uri;
                    return false;
                }
            }
            out.buffers.push_back(std::move(data));
        }
        return true;
    }

    std::vector<std::uint8_t> glbBytes(GltfDocument doc) {
        std::vector<std::uint8_t> bin = compact(doc);
        if (bin.empty()) {
            doc.json.object().erase("buffers");
        } else {
            doc.json.object()["buffers"] = Value(
                Value::Array{Value(Value::Object{{"byteLength", Value(static_cast<double>(bin.size()))}})});
        }
        std::string text = json::write(doc.json);
        while (text.size() % 4 != 0) text.push_back(' ');
        std::vector<std::uint8_t> out;
        appendU32(out, kGlbMagic);
        appendU32(out, 2);
        appendU32(out, static_cast<std::uint32_t>(12 + 8 + text.size() + (bin.empty() ? 0 : 8 + bin.size())));
        appendU32(out, static_cast<std::uint32_t>(text.size()));
        appendU32(out, kChunkJson);
        out.insert(out.end(), text.begin(), text.end());
        if (!bin.empty()) {
            appendU32(out, static_cast<std::uint32_t>(bin.size()));
            appendU32(out, kChunkBin);
            out.insert(out.end(), bin.begin(), bin.end());
        }
        return out;
    }

    bool writeGltfDocument(const std::filesystem::path& file, GltfDocument doc, std::string& error) {
        std::vector<std::uint8_t> bytes;
        std::string ext = file.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return char(std::tolower(c)); });
        if (ext == ".glb") {
            bytes = glbBytes(std::move(doc));
        } else {
            const std::vector<std::uint8_t> bin = compact(doc);
            if (bin.empty())
                doc.json.object().erase("buffers");
            else
                doc.json.object()["buffers"] = Value(Value::Array{Value(Value::Object{
                    {"byteLength", Value(static_cast<double>(bin.size()))},
                    {"uri", Value("data:application/octet-stream;base64," + base64Encode(bin))}})});
            const std::string text = json::write(doc.json, 2);
            bytes.assign(text.begin(), text.end());
        }
        std::ofstream out(file, std::ios::binary);
        if (!out) {
            error = "cannot write " + file.string();
            return false;
        }
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return static_cast<bool>(out);
    }

    std::vector<std::uint8_t> meshToGlb(const MeshData& mesh, const std::string& name) {
        GltfDocument doc;
        doc.json = Value(Value::Object{
            {"asset", Value(Value::Object{{"version", Value("2.0")}, {"generator", Value("mge mesh")}})},
            {"scene", Value(0)},
            {"scenes", Value(Value::Array{Value(Value::Object{{"nodes", Value(Value::Array{Value(0)})}})})},
            {"nodes", Value(Value::Array{Value(Value::Object{{"name", Value(name)}, {"mesh", Value(0)}})})}});
        Writer writer(doc);
        const auto floatStream = [&](const float* data, std::size_t components) {
            Stream s;
            s.components = components;
            s.count = mesh.vertexCount();
            s.bytes.resize(s.count * components * 4);
            std::memcpy(s.bytes.data(), data, s.bytes.size());
            return s;
        };
        Value::Object attributes;
        Value minMax(Value::Object{{"min", Value(0)}});
        attributes["POSITION"] = Value(writer.addVertexStream(floatStream(&mesh.positions[0].x, 3), minMax));
        if (mesh.normals.size() == mesh.vertexCount())
            attributes["NORMAL"] = Value(writer.addVertexStream(floatStream(&mesh.normals[0].x, 3), Value()));
        if (mesh.uvs.size() == mesh.vertexCount())
            attributes["TEXCOORD_0"] = Value(writer.addVertexStream(floatStream(&mesh.uvs[0].x, 2), Value()));
        if (mesh.colors.size() == mesh.vertexCount())
            attributes["COLOR_0"] = Value(writer.addVertexStream(floatStream(&mesh.colors[0].x, 4), Value()));
        Value::Object primitive{{"attributes", Value(std::move(attributes))}};
        if (!mesh.indices.empty())
            primitive["indices"] = Value(writer.addIndices(mesh.indices, mesh.vertexCount()));
        doc.json.object()["meshes"] = Value(Value::Array{Value(Value::Object{
            {"name", Value(name)}, {"primitives", Value(Value::Array{Value(std::move(primitive))})}})});
        return glbBytes(std::move(doc));
    }

    // --- mge mesh optimize ---

    bool optimizeDocument(GltfDocument& doc, const OptimizeOptions& options, OptimizeReport& report,
                          std::string& error) {
        report = {};
        if (!doc.json["meshes"].isArray()) return true;
        // Vertex accessors used by more than one primitive can't be reordered for one of them
        std::map<std::vector<int>, int> users;
        for (const Value& mesh : doc.json["meshes"].asArray())
            for (const Value& primitive : mesh["primitives"].asArray()) ++users[vertexAccessors(primitive)];

        Writer writer(doc);
        bool quantized = false;
        Value::Array& meshes = doc.json.object()["meshes"].array();
        for (std::size_t m = 0; m < meshes.size(); ++m) {
            if (!meshes[m]["primitives"].isArray()) continue;
            Value::Array& primitives = meshes[m].object()["primitives"].array();
            for (std::size_t p = 0; p < primitives.size(); ++p) {
                PrimitiveReport entry;
                entry.mesh = static_cast<int>(m);
                entry.primitive = static_cast<int>(p);
                Value& primitive = primitives[p];
                std::size_t vertexCount = 0;
                std::vector<std::uint32_t> indices;
                std::vector<float> positions;
                if (!readTriangles(doc, primitive, vertexCount, indices, positions, entry.skipped)) {
                    report.primitives.push_back(entry);
                    continue;
                }
                entry.before = statsOf(indices, positions, vertexCount);

                meshopt_optimizeVertexCache(indices.data(), indices.data(), indices.size(), vertexCount);
                meshopt_optimizeOverdraw(indices.data(), indices.data(), indices.size(), positions.data(),
                                         vertexCount, sizeof(float) * 3, options.overdrawThreshold);

                const bool shared = users[vertexAccessors(primitive)] > 1;
                std::size_t newCount = vertexCount;
                if (!shared) {
                    std::vector<unsigned int> remap(vertexCount);
                    newCount = meshopt_optimizeVertexFetchRemap(remap.data(), indices.data(), indices.size(),
                                                                vertexCount);
                    meshopt_remapIndexBuffer(indices.data(), indices.data(), indices.size(), remap.data());
                    const auto remapStream = [&](int accessor, const std::string& attribute,
                                                 bool allowQuantize) -> int {
                        Stream s;
                        if (!readStream(doc, accessor, s, error)) return -1;
                        if (s.count != vertexCount) {
                            error = "attribute " + attribute + " has a different vertex count than POSITION";
                            return -1;
                        }
                        Stream r = s;
                        r.count = newCount;
                        r.bytes.assign(newCount * s.elementSize(), 0);
                        meshopt_remapVertexBuffer(r.bytes.data(), s.bytes.data(), vertexCount,
                                                  s.elementSize(), remap.data());
                        if (attribute == "POSITION") positions = toFloats(r, 3);
                        if (options.quantize && allowQuantize) r = quantizedStream(attribute, r, quantized);
                        return writer.addVertexStream(
                            r, doc.json["accessors"][static_cast<std::size_t>(accessor)]);
                    };
                    for (auto& [name, index] : primitive.object()["attributes"].object()) {
                        const int replaced = remapStream(index.asInt(), name, true);
                        if (replaced < 0) return false;
                        index = Value(replaced);
                    }
                    if (primitive.contains("targets"))
                        for (Value& target : primitive.object()["targets"].array())
                            for (auto& [name, index] : target.object()) {
                                const int replaced = remapStream(index.asInt(), name, false);
                                if (replaced < 0) return false;
                                index = Value(replaced);
                            }
                    entry.remapped = true;
                }
                primitive.object()["indices"] = Value(writer.addIndices(indices, newCount));
                entry.after = statsOf(indices, positions, newCount);
                accumulate(report.before, entry.before);
                accumulate(report.after, entry.after);
                report.primitives.push_back(entry);
            }
        }
        if (quantized) addExtension(doc, "KHR_mesh_quantization", true);
        report.quantized = quantized;
        return true;
    }

    // --- mge mesh lod ---

    bool buildLods(GltfDocument& doc, const LodOptions& options, LodReport& report, std::string& error) {
        report = {};
        if (options.ratios.empty()) {
            error = "no LOD ratios";
            return false;
        }
        for (const float r : options.ratios)
            if (!(r > 0.0f && r < 1.0f)) {
                error = "LOD ratios must be between 0 and 1 (exclusive)";
                return false;
            }
        std::vector<float> coverage = options.coverage;
        const std::size_t levels = options.ratios.size() + 1;
        if (coverage.empty()) {
            float c = 0.4f;
            for (std::size_t k = 0; k < levels; ++k, c *= 0.5f) coverage.push_back(c);
        }
        if (coverage.size() != levels) {
            error = "--coverage needs one value per level including LOD 0 (" + std::to_string(levels) + ")";
            return false;
        }
        if (!doc.json["nodes"].isArray() || !doc.json["meshes"].isArray()) return true;

        // Meshes of the nodes that don't have an LOD chain yet
        std::set<int> meshesToReduce;
        for (const Value& node : doc.json["nodes"].asArray())
            if (node.contains("mesh") && !node["extensions"].contains("MSFT_lod"))
                meshesToReduce.insert(node.integer("mesh"));

        Writer writer(doc);
        std::map<int, std::vector<int>> lodMeshes; // mesh → its LOD 1… meshes
        for (const int m : meshesToReduce) {
            if (m < 0 || static_cast<std::size_t>(m) >= doc.json["meshes"].size()) continue;
            const Value source = doc.json["meshes"][static_cast<std::size_t>(m)];
            LodMeshReport meshReport;
            meshReport.mesh = m;
            meshReport.name = source.string("name");
            meshReport.levels.resize(options.ratios.size());
            std::vector<std::vector<Value>> perLevel(options.ratios.size());
            for (const Value& primitive : source["primitives"].asArray()) {
                std::size_t vertexCount = 0;
                std::vector<std::uint32_t> indices;
                std::vector<float> positions;
                std::string why;
                if (!readTriangles(doc, primitive, vertexCount, indices, positions, why)) {
                    for (auto& list : perLevel) list.push_back(primitive); // Kept as is at every level
                    continue;
                }
                meshReport.triangles += indices.size() / 3;
                std::vector<std::uint32_t> previous = indices;
                for (std::size_t k = 0; k < options.ratios.size(); ++k) {
                    const auto target = std::max<std::size_t>(
                        3, static_cast<std::size_t>(double(indices.size()) * options.ratios[k] / 3.0) * 3);
                    std::vector<std::uint32_t> simplified(indices.size());
                    float resultError = 0.0f;
                    const std::size_t count = meshopt_simplify(
                        simplified.data(), indices.data(), indices.size(), positions.data(), vertexCount,
                        sizeof(float) * 3, target, options.targetError, 0, &resultError);
                    simplified.resize(count);
                    if (simplified.empty()) simplified = previous; // Collapsed: keep the previous level
                    meshopt_optimizeVertexCache(simplified.data(), simplified.data(), simplified.size(),
                                                vertexCount);
                    Value lod = primitive;
                    lod.object()["indices"] = Value(writer.addIndices(simplified, vertexCount));
                    lod.object().erase("mode");
                    perLevel[k].push_back(std::move(lod));
                    meshReport.levels[k].ratio = options.ratios[k];
                    meshReport.levels[k].triangles += simplified.size() / 3;
                    meshReport.levels[k].error = std::max(meshReport.levels[k].error, double(resultError));
                    previous = std::move(simplified);
                }
            }
            for (std::size_t k = 0; k < options.ratios.size(); ++k) {
                Value mesh = source;
                mesh.object()["primitives"] = Value(Value::Array(perLevel[k].begin(), perLevel[k].end()));
                mesh.object()["name"] = Value(meshReport.name + "_LOD" + std::to_string(k + 1));
                Value::Array& meshes = doc.json.object()["meshes"].array();
                meshes.push_back(std::move(mesh));
                lodMeshes[m].push_back(static_cast<int>(meshes.size()) - 1);
            }
            report.meshes.push_back(std::move(meshReport));
        }

        Value::Array& nodes = doc.json.object()["nodes"].array();
        const std::size_t originalNodes = nodes.size();
        for (std::size_t n = 0; n < originalNodes; ++n) {
            if (!nodes[n].contains("mesh") || nodes[n]["extensions"].contains("MSFT_lod")) continue;
            const auto it = lodMeshes.find(nodes[n].integer("mesh"));
            if (it == lodMeshes.end()) continue;
            Value::Array ids;
            for (std::size_t k = 0; k < it->second.size(); ++k) {
                Value::Object lodNode{
                    {"mesh", Value(it->second[k])},
                    {"name", Value(nodes[n].string("name") + "_LOD" + std::to_string(k + 1))}};
                for (const char* key : {"skin", "translation", "rotation", "scale", "matrix", "weights"})
                    if (nodes[n].contains(key)) lodNode[key] = nodes[n][key];
                nodes.push_back(Value(std::move(lodNode)));
                ids.push_back(Value(static_cast<double>(nodes.size() - 1)));
            }
            Value::Object& node = nodes[n].object();
            node["extensions"].object()["MSFT_lod"] = Value(Value::Object{{"ids", Value(std::move(ids))}});
            Value::Array cov;
            for (const float c : coverage) cov.push_back(Value(static_cast<double>(c)));
            node["extras"].object()["MSFT_screencoverage"] = Value(std::move(cov));
            ++report.nodes;
        }
        if (report.nodes > 0) addExtension(doc, "MSFT_lod", false);
        return true;
    }

    // --- Reports ---

    json::Value reportJson(const OptimizeReport& report) {
        Value::Array primitives;
        for (const PrimitiveReport& p : report.primitives) {
            Value::Object entry{{"mesh", Value(p.mesh)}, {"primitive", Value(p.primitive)}};
            if (!p.skipped.empty()) {
                entry["skipped"] = Value(p.skipped);
            } else {
                entry["before"] = statsJson(p.before);
                entry["after"] = statsJson(p.after);
                entry["vertexFetchReordered"] = Value(p.remapped);
            }
            primitives.push_back(Value(std::move(entry)));
        }
        return Value(Value::Object{{"command", Value("optimize")},
                                   {"before", statsJson(report.before)},
                                   {"after", statsJson(report.after)},
                                   {"quantized", Value(report.quantized)},
                                   {"primitives", Value(std::move(primitives))}});
    }

    json::Value reportJson(const LodReport& report) {
        Value::Array meshes;
        for (const LodMeshReport& m : report.meshes) {
            Value::Array levels;
            for (const LodLevelReport& l : m.levels)
                levels.push_back(Value(Value::Object{{"ratio", Value(double(l.ratio))},
                                                     {"triangles", Value(static_cast<double>(l.triangles))},
                                                     {"error", Value(std::round(l.error * 1e5) / 1e5)}}));
            meshes.push_back(Value(Value::Object{{"mesh", Value(m.mesh)},
                                                 {"name", Value(m.name)},
                                                 {"triangles", Value(static_cast<double>(m.triangles))},
                                                 {"levels", Value(std::move(levels))}}));
        }
        return Value(Value::Object{
            {"command", Value("lod")}, {"nodes", Value(report.nodes)}, {"meshes", Value(std::move(meshes))}});
    }

    // --- Command ---

    namespace {

        void printMeshHelp() {
            std::cout
                << "Usage:\n"
                << "  mge mesh optimize <in.glb|in.gltf> -o <out> [--quantize] [--json]\n"
                << "  mge mesh lod <in.glb|in.gltf> -o <out> [--ratios 0.5,0.25,0.1] [--error 0.02]\n"
                << "                [--coverage c0,c1,...] [--json]\n\n"
                << "optimize  Reorders triangles and vertices for the GPU vertex cache, overdraw and vertex\n"
                << "          fetch (meshoptimizer). --quantize stores normals/tangents as bytes and 0..1 "
                   "UVs\n"
                << "          as 16-bit (KHR_mesh_quantization), colours as bytes.\n"
                << "lod       Adds simplified levels (index-count ratios) to every mesh node as MSFT_lod, "
                   "with\n"
                << "          MSFT_screencoverage hints (default 0.4, halving per level; the last one "
                   "culls).\n\n"
                << "The output is a .glb, or a .gltf with embedded data for any other extension. --json "
                   "prints\n"
                << "the report as JSON (vertices, triangles, ACMR/ATVR, overdraw before and after).\n";
        }

        // External image URIs are relative to the input: make them relative to the output
        void rebaseImageUris(GltfDocument& doc, const std::filesystem::path& in,
                             const std::filesystem::path& out) {
            if (!doc.json["images"].isArray()) return;
            const std::filesystem::path inDir = std::filesystem::absolute(in).parent_path();
            const std::filesystem::path outDir = std::filesystem::absolute(out).parent_path();
            if (inDir == outDir) return;
            for (Value& image : doc.json.object()["images"].array()) {
                const std::string uri = image.string("uri");
                if (uri.empty() || uri.rfind("data:", 0) == 0 || uri.find("://") != std::string::npos)
                    continue;
                const std::filesystem::path path = std::filesystem::u8path(uri);
                if (path.is_absolute()) continue;
                std::error_code ec;
                const std::filesystem::path rebased = std::filesystem::relative(inDir / path, outDir, ec);
                if (!ec && !rebased.empty()) image.object()["uri"] = Value(rebased.generic_u8string());
            }
        }

    } // namespace

    int cmdMesh(int argc, char* argv[]) {
        if (argc < 1 || std::string_view(argv[0]) == "--help" || std::string_view(argv[0]) == "-h") {
            printMeshHelp();
            return argc < 1 ? 2 : 0;
        }
        const std::string sub = argv[0];
        if (sub != "optimize" && sub != "lod") {
            std::cerr << "Error: unknown mesh command '" << sub << "'.\n\n";
            printMeshHelp();
            return 2;
        }
        std::filesystem::path input, output;
        bool asJson = false;
        OptimizeOptions optimize;
        LodOptions lod;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            const auto value = [&](const char* flag) -> const char* {
                if (i + 1 >= argc) {
                    std::cerr << "Error: " << flag << " needs a value.\n";
                    return nullptr;
                }
                return argv[++i];
            };
            if (arg == "-h" || arg == "--help") {
                printMeshHelp();
                return 0;
            } else if (arg == "-o" || arg == "--output") {
                const char* v = value("-o");
                if (!v) return 2;
                output = std::filesystem::u8path(v);
            } else if (arg == "--json") {
                asJson = true;
            } else if (arg == "--quantize" && sub == "optimize") {
                optimize.quantize = true;
            } else if ((arg == "--ratios" || arg == "--coverage") && sub == "lod") {
                const char* v = value(arg == "--ratios" ? "--ratios" : "--coverage");
                if (!v) return 2;
                bool ok = false;
                std::vector<float> values = parseFloats(v, ok);
                if (!ok || values.empty()) {
                    std::cerr << "Error: " << arg << " expects comma-separated numbers.\n";
                    return 2;
                }
                (arg == "--ratios" ? lod.ratios : lod.coverage) = std::move(values);
            } else if (arg == "--error" && sub == "lod") {
                const char* v = value("--error");
                if (!v) return 2;
                bool ok = false;
                const std::vector<float> values = parseFloats(v, ok);
                if (!ok || values.size() != 1 || values[0] < 0.0f) {
                    std::cerr << "Error: --error expects one non-negative number.\n";
                    return 2;
                }
                lod.targetError = values[0];
            } else if (!arg.empty() && arg[0] == '-') {
                std::cerr << "Error: unknown option '" << arg << "' for mge mesh " << sub << ".\n";
                return 2;
            } else if (input.empty()) {
                input = std::filesystem::u8path(std::string(arg));
            } else {
                std::cerr << "Error: unexpected argument '" << arg << "'.\n";
                return 2;
            }
        }
        if (input.empty() || output.empty()) {
            std::cerr << "Error: mge mesh " << sub << " needs an input file and -o <output>.\n";
            return 2;
        }

        GltfDocument doc;
        std::string error;
        if (!readGltfDocument(input, doc, error)) {
            std::cerr << "Error: " << input.string() << ": " << error << "\n";
            return 1;
        }
        json::Value report;
        if (sub == "optimize") {
            OptimizeReport r;
            if (!optimizeDocument(doc, optimize, r, error)) {
                std::cerr << "Error: " << error << "\n";
                return 1;
            }
            report = reportJson(r);
            if (!asJson) {
                std::cout << "Optimized " << input.string() << " -> " << output.string() << "\n"
                          << "  triangles " << r.before.triangles << ", vertices " << r.before.vertices
                          << " -> " << r.after.vertices << "\n"
                          << "  ACMR " << r.before.acmr << " -> " << r.after.acmr << ", overdraw "
                          << r.before.overdraw << " -> " << r.after.overdraw
                          << (r.quantized ? "\n  quantized (KHR_mesh_quantization)\n" : "\n");
                for (const PrimitiveReport& p : r.primitives)
                    if (!p.skipped.empty())
                        std::cout << "  mesh " << p.mesh << " primitive " << p.primitive
                                  << " skipped: " << p.skipped << "\n";
            }
        } else {
            LodReport r;
            if (!buildLods(doc, lod, r, error)) {
                std::cerr << "Error: " << error << "\n";
                return 1;
            }
            report = reportJson(r);
            if (!asJson) {
                std::cout << "Added LODs to " << r.nodes << " node(s): " << input.string() << " -> "
                          << output.string() << "\n";
                for (const LodMeshReport& m : r.meshes) {
                    std::cout << "  " << (m.name.empty() ? "mesh " + std::to_string(m.mesh) : m.name) << ": "
                              << m.triangles;
                    for (const LodLevelReport& l : m.levels) std::cout << " -> " << l.triangles;
                    std::cout << " triangles\n";
                }
            }
        }
        rebaseImageUris(doc, input, output);
        if (!writeGltfDocument(output, std::move(doc), error)) {
            std::cerr << "Error: " << error << "\n";
            return 1;
        }
        if (asJson) std::cout << json::write(report, 2) << "\n";
        return 0;
    }

} // namespace mge::cli
