#include <mge/narrative/SceneConvention.h>

#include <mge/core/LocalLights.h>
#include <mge/core/anim/Staging.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/Transform.h>
#include <mge/gltf/GltfModel.h>
#include <mge/narrative/ShotDirector.h>
#include <mge/physics/CollisionWorld.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>

namespace mge::narrative {

    namespace {
        // Longest first: "ZONE_CAM_" must win over a shorter prefix
        constexpr std::array<std::string_view, 7> kPrefixes{"ZONE_REVERB_", "ZONE_CAM_", "SPAWN_", "LIGHT_",
                                                            "MARK_",        "CAM_",      "HS_"};
        constexpr std::array<std::string_view, 14> kOptionKeys{"fov",  "p",    "blend", "track", "r",
                                                               "cone", "spot", "range", "i",     "c",
                                                               "in",   "out",  "fade",  "pose"};

        std::string_view stripDuplicateSuffix(std::string_view name) {
            // Blender: "HS_safe.001" (exactly three digits, so "fade1.5" keeps its value)
            const std::size_t dot = name.rfind('.');
            if (dot != std::string_view::npos && dot + 4 == name.size() &&
                std::all_of(name.begin() + long(dot) + 1, name.end(),
                            [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }))
                return name.substr(0, dot);
            return name;
        }

        float number(const ConventionName& n, std::string_view key, float fallback, const std::string& node,
                     std::vector<std::string>& warnings) {
            const auto it = n.options.find(key);
            if (it == n.options.end()) return fallback;
            char* end = nullptr;
            const float v = std::strtof(it->second.c_str(), &end);
            if (it->second.empty() || end != it->second.c_str() + it->second.size()) {
                warnings.push_back(node + ": option '" + std::string(key) + "' needs a number, got '" +
                                   it->second + "'");
                return fallback;
            }
            return v;
        }

        struct Decomposed {
            glm::vec3 position{0.0f};
            glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
            glm::vec3 scale{1.0f};
        };
        Decomposed decompose(const glm::mat4& m) {
            Decomposed d;
            d.position = glm::vec3(m[3]);
            glm::mat3 r(m);
            for (int c = 0; c < 3; ++c) {
                d.scale[c] = glm::length(r[c]);
                if (d.scale[c] > 1e-8f) r[c] /= d.scale[c];
            }
            if (glm::determinant(r) < 0.0f) { // Mirrored: fold the reflection into the scale
                d.scale.x = -d.scale.x;
                r[0] = -r[0];
            }
            d.rotation = glm::normalize(glm::quat_cast(r));
            return d;
        }

        // World-axis box of the node's volume: its mesh bounds, else the unit cube (±1)
        Aabb volumeOf(const GltfModel& model, int node, const glm::mat4& world) {
            Aabb local({-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f});
            const int meshIndex = model.nodes[std::size_t(node)].meshIndex;
            if (meshIndex >= 0 && std::size_t(meshIndex) < model.meshes.size()) {
                bool any = false;
                for (const GltfPrimitive& p : model.meshes[std::size_t(meshIndex)].primitives)
                    for (const glm::vec3& v : p.mesh.positions) {
                        if (!any) local = Aabb(v, v);
                        local.min = glm::min(local.min, v);
                        local.max = glm::max(local.max, v);
                        any = true;
                    }
            }
            Aabb box(glm::vec3(1e30f), glm::vec3(-1e30f));
            for (int i = 0; i < 8; ++i) {
                const glm::vec3 corner((i & 1) ? local.max.x : local.min.x,
                                       (i & 2) ? local.max.y : local.min.y,
                                       (i & 4) ? local.max.z : local.min.z);
                const glm::vec3 w = glm::vec3(world * glm::vec4(corner, 1.0f));
                box.min = glm::min(box.min, w);
                box.max = glm::max(box.max, w);
            }
            return box;
        }

        glm::vec3 hexColor(const std::string& text, glm::vec3 fallback, const std::string& node,
                           std::vector<std::string>& warnings) {
            if (text.size() != 6 || !std::all_of(text.begin(), text.end(), [](char c) {
                    return std::isxdigit(static_cast<unsigned char>(c)) != 0;
                })) {
                warnings.push_back(node + ": option 'c' needs rrggbb, got '" + text + "'");
                return fallback;
            }
            const unsigned long v = std::strtoul(text.c_str(), nullptr, 16);
            return glm::vec3(float((v >> 16) & 0xFF), float((v >> 8) & 0xFF), float(v & 0xFF)) / 255.0f;
        }
    } // namespace

    ConventionName parseConventionName(std::string_view nodeName) {
        ConventionName result;
        const std::string_view name = stripDuplicateSuffix(nodeName);
        for (std::string_view prefix : kPrefixes)
            if (name.substr(0, prefix.size()) == prefix) {
                result.prefix = std::string(prefix);
                break;
            }
        if (result.prefix.empty()) return result;
        std::string_view rest = name.substr(result.prefix.size());
        std::size_t sep = rest.find("__");
        result.name = std::string(rest.substr(0, sep));
        while (sep != std::string_view::npos) {
            rest = rest.substr(sep + 2);
            sep = rest.find("__");
            const std::string_view token = rest.substr(0, sep);
            if (token.empty()) continue;
            std::string_view key;
            for (std::string_view k : kOptionKeys)
                if (token.substr(0, k.size()) == k && k.size() > key.size()) key = k;
            if (key.empty())
                result.options["?" + std::string(token)] = ""; // Unknown: reported by parseSceneConvention
            else
                result.options[std::string(key)] = std::string(token.substr(key.size()));
        }
        return result;
    }

    const ConventionCamera* SceneConvention::camera(std::string_view shot) const {
        for (const ConventionCamera& c : cameras)
            if (c.shot == shot) return &c;
        return nullptr;
    }

    const ConventionMarker* SceneConvention::spawn(std::string_view name) const {
        for (const ConventionMarker& m : spawns)
            if (m.name == name) return &m;
        return nullptr;
    }

    SceneConvention parseSceneConvention(const GltfModel& model) {
        SceneConvention out;
        const std::vector<glm::mat4> world = model.computeWorldTransforms();
        for (std::size_t i = 0; i < model.nodes.size() && i < world.size(); ++i) {
            const std::string& nodeName = model.nodes[i].name;
            const ConventionName n = parseConventionName(nodeName);
            if (n.prefix.empty()) continue;
            for (const auto& [key, value] : n.options)
                if (key[0] == '?')
                    out.warnings.push_back(nodeName + ": unknown option '" + key.substr(1) + "'");
            if (n.name.empty()) {
                out.warnings.push_back(nodeName + ": missing name after " + n.prefix);
                continue;
            }
            const int node = int(i);
            const Decomposed d = decompose(world[i]);
            auto& w = out.warnings;
            if (n.prefix == "CAM_") {
                if (out.camera(n.name))
                    w.push_back(nodeName + ": duplicate camera '" + n.name + "' (first one kept)");
                ConventionCamera c;
                c.shot = n.name;
                c.node = node;
                c.position = d.position;
                c.rotation = d.rotation;
                c.fovY = glm::radians(number(n, "fov", 45.0f, nodeName, w));
                if (!out.camera(n.name)) out.cameras.push_back(c);
            } else if (n.prefix == "ZONE_CAM_" || n.prefix == "ZONE_REVERB_") {
                const Aabb box = volumeOf(model, node, world[i]);
                ConventionVolume v;
                v.name = n.name;
                v.node = node;
                v.center = box.center();
                v.halfExtents = box.extents();
                v.priority = int(number(n, "p", 0.0f, nodeName, w));
                v.blendSeconds = number(n, "blend", 0.0f, nodeName, w);
                v.trackSubject = n.options.count("track") > 0;
                v.fade = number(n, "fade", 2.0f, nodeName, w);
                (n.prefix == "ZONE_CAM_" ? out.cameraZones : out.reverbZones).push_back(v);
            } else if (n.prefix == "HS_") {
                ConventionHotspot h;
                h.id = n.name;
                h.node = node;
                h.position = d.position;
                h.rotation = d.rotation;
                h.radius = number(n, "r", h.radius, nodeName, w);
                h.facingDegrees = number(n, "cone", h.facingDegrees, nodeName, w);
                h.priority = int(number(n, "p", 0.0f, nodeName, w));
                out.hotspots.push_back(h);
            } else if (n.prefix == "LIGHT_") {
                ConventionLight l;
                l.name = n.name;
                l.node = node;
                l.spot = n.options.count("spot") > 0;
                l.position = d.position;
                l.rotation = d.rotation;
                if (auto it = n.options.find("c"); it != n.options.end())
                    l.color = hexColor(it->second, l.color, nodeName, w);
                l.intensity = number(n, "i", l.intensity, nodeName, w);
                l.range = number(n, "range", l.range, nodeName, w);
                l.innerDegrees = number(n, "in", l.innerDegrees, nodeName, w);
                l.outerDegrees = number(n, "out", l.outerDegrees, nodeName, w);
                out.lights.push_back(l);
            } else if (n.prefix == "SPAWN_") {
                out.spawns.push_back({n.name, node, d.position, d.rotation});
            } else if (n.prefix == "MARK_") {
                const auto pose = n.options.find("pose");
                out.marks.push_back({n.name, node, d.position, d.rotation,
                                     pose == n.options.end() ? std::string() : pose->second});
            }
        }
        for (const ConventionVolume& z : out.cameraZones)
            if (!out.camera(z.name))
                out.warnings.push_back("ZONE_CAM_" + z.name + ": no CAM_" + z.name + " node (zone ignored)");
        return out;
    }

    void addConventionShots(const SceneConvention& convention, ShotManifest& manifest) {
        for (const ConventionCamera& c : convention.cameras) {
            ShotDef def;
            def.position = c.position;
            def.target = c.position + c.forward() * 10.0f;
            def.fovY = c.fovY;
            manifest.shots[c.shot] = def;
        }
    }

    void addConventionMarks(const SceneConvention& convention, StageSet& stage, const glm::mat4& root) {
        const glm::quat turn = decompose(root).rotation;
        for (const ConventionMark& mark : convention.marks)
            stage.marks[mark.name] = {glm::vec3(root * glm::vec4(mark.position, 1.0f)), turn * mark.rotation,
                                      mark.pose};
    }

    ConventionEntities instantiateSceneConvention(Registry& registry, const SceneConvention& convention,
                                                  const ConventionInstantiateOptions& options) {
        ConventionEntities out;
        const Decomposed root = decompose(options.root);
        auto place = [&](const glm::vec3& p) { return glm::vec3(options.root * glm::vec4(p, 1.0f)); };
        auto turn = [&](const glm::quat& q) { return root.rotation * q; };

        for (const ConventionVolume& z : convention.cameraZones) {
            const ConventionCamera* cam = convention.camera(z.name);
            if (!cam) continue;
            const Entity e = registry.create();
            Transform t;
            t.position = place(z.center);
            registry.add<Transform>(e, t);
            Collider collider = Collider::box(z.halfExtents * glm::abs(root.scale), true);
            collider.layer = options.zoneLayer;
            registry.add<Collider>(e, collider);
            CameraZone zone;
            zone.priority = z.priority;
            zone.position = place(cam->position);
            zone.target = zone.position + turn(cam->rotation) * glm::vec3(0.0f, 0.0f, -10.0f);
            zone.fovY = cam->fovY;
            zone.trackSubject = z.trackSubject;
            if (z.blendSeconds > 0.0f) {
                zone.transition = ShotTransition::Blend;
                zone.blendSeconds = z.blendSeconds;
            }
            registry.add<CameraZone>(e, zone);
            out.cameraZones.push_back(e);
        }
        for (const ConventionHotspot& h : convention.hotspots) {
            const Entity e = registry.create();
            Transform t;
            t.position = place(h.position);
            t.rotation = turn(h.rotation);
            registry.add<Transform>(e, t);
            Hotspot hotspot;
            hotspot.id = h.id;
            hotspot.interactRadius = h.radius;
            hotspot.facingDegrees = h.facingDegrees;
            hotspot.priority = h.priority;
            registry.add<Hotspot>(e, hotspot);
            out.hotspots.push_back(e);
            out.hotspotById.emplace(h.id, e);
        }
        for (const ConventionLight& l : convention.lights) {
            const Entity e = registry.create();
            Transform t;
            t.position = place(l.position);
            t.rotation = turn(l.rotation);
            registry.add<Transform>(e, t);
            if (l.spot) {
                SpotLight s;
                s.color = l.color;
                s.intensity = l.intensity;
                s.range = l.range;
                s.innerAngle = l.innerDegrees;
                s.outerAngle = l.outerDegrees;
                registry.add<SpotLight>(e, s);
            } else {
                PointLight p;
                p.color = l.color;
                p.intensity = l.intensity;
                p.range = l.range;
                registry.add<PointLight>(e, p);
            }
            out.lights.push_back(e);
        }
        return out;
    }

} // namespace mge::narrative
