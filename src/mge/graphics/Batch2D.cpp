#include <mge/graphics/Batch2D.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        glm::vec4 fade(const glm::vec4& color, float alpha) {
            return {color.r, color.g, color.b, color.a * alpha};
        }
    } // namespace

    Rect2D Rect2D::intersect(const Rect2D& other) const {
        const glm::vec2 lo = glm::max(pos, other.pos);
        const glm::vec2 hi = glm::min(max(), other.max());
        return {lo, glm::max(hi - lo, glm::vec2(0.0f))};
    }

    void Batch2D::clear() {
        m_vertices.clear();
        m_commands.clear();
        m_clipStack.clear();
        m_quads.clear();
        m_layer = 0;
        m_lit = true;
        m_layersSorted = true;
    }

    Draw2DCommand& Batch2D::commandFor(const Source* source, const std::optional<Rect2D>& clip) {
        const auto use = [source](Draw2DCommand& command) {
            command.texture = source->texture;
            command.normalMap = source->normalMap;
            command.nearest = source->nearest;
            command.text = source->text;
        };
        if (!m_commands.empty()) {
            Draw2DCommand& last = m_commands.back();
            if (last.clip == clip) {
                if (!source) return last; // White via UV: fits in any batch
                if (last.texture == source->texture && last.normalMap == source->normalMap &&
                    last.nearest == source->nearest && last.text == source->text)
                    return last;
                if (!last.texture) { // Only untextured quads so far: the batch adopts this texture
                    use(last);
                    return last;
                }
            }
        }
        Draw2DCommand command;
        if (source) use(command);
        command.clip = clip;
        command.firstVertex = static_cast<std::uint32_t>(m_vertices.size());
        m_commands.push_back(command);
        return m_commands.back();
    }

    Draw2DCommand* Batch2D::beginPrimitive(const Source* source) {
        // Fully clipped: do not emit vertices
        if (!m_clipStack.empty() && m_clipStack.back().empty()) return nullptr;
        const std::optional<Rect2D> clip =
            m_clipStack.empty() ? std::nullopt : std::optional<Rect2D>(m_clipStack.back());
        Draw2DCommand& command = commandFor(source, clip);
        if (!m_quads.empty() && m_layer < m_quads.back().layer) m_layersSorted = false;
        m_quads.push_back({m_layer, static_cast<std::uint32_t>(m_commands.size() - 1), source != nullptr});
        return &command;
    }

    void Batch2D::quadCorners(const Source* source, const glm::vec2 corners[4], const glm::vec2 uvs[4],
                              const glm::vec4& color) {
        const bool textured = source != nullptr;
        Draw2DCommand* command = beginPrimitive(source);
        if (!command) return;
        // For the lit shader: which way the texture's u goes on screen, and in z 0 = not lit, ±1 = lit, ±2
        // with a normal map; below 0 when the texture is mirrored
        glm::vec3 frame(1.0f, 0.0f, 0.0f);
        if (m_lit) {
            frame.z = 1.0f;
            if (source && source->normalMap) {
                const glm::vec2 right = (corners[1] - corners[0]) * (uvs[1].x < uvs[0].x ? -1.0f : 1.0f);
                const glm::vec2 up = (corners[0] - corners[3]) * (uvs[0].y < uvs[3].y ? -1.0f : 1.0f);
                const float length = glm::length(right);
                if (length > 0.0f) frame = glm::vec3(right / length, 1.0f);
                frame.z = right.y * up.x - right.x * up.y < 0.0f ? -2.0f : 2.0f;
            }
        }
        constexpr int kOrder[6] = {0, 1, 2, 0, 2, 3};
        for (int i : kOrder) {
            GpuVertex v{};
            v.position = glm::vec3(corners[i], 0.0f);
            v.normal = frame;
            v.color = color;
            v.uv = textured ? uvs[i] : glm::vec2(kNoTexture);
            m_vertices.push_back(v);
        }
        command->vertexCount += 6;
    }

    void Batch2D::triangles(const Texture2D* texture, const TrianglesDraw& draw) {
        const Source source{texture, draw.normalMap, draw.nearest};
        // Two at a time: every primitive of the batch has six vertices. The last one may be alone
        for (std::size_t first = 0; first + 2 < draw.indexCount; first += 6) {
            Draw2DCommand* command = beginPrimitive(&source);
            if (!command) return;
            for (std::size_t triangle = first; triangle < first + 6; triangle += 3) {
                const bool there = triangle + 2 < draw.indexCount;
                glm::vec2 points[3];
                glm::vec2 uvs[3];
                for (std::size_t i = 0; i < 3; ++i) {
                    const std::uint16_t index = draw.indices[there ? triangle + i : first];
                    points[i] = draw.points[index];
                    uvs[i] = draw.uvs[index];
                }
                // As in quadCorners, for each triangle: a mesh bends
                glm::vec3 frame(1.0f, 0.0f, m_lit ? 1.0f : 0.0f);
                if (m_lit && draw.normalMap) {
                    const glm::vec2 a = uvs[1] - uvs[0];
                    const glm::vec2 b = uvs[2] - uvs[0];
                    const float turned = a.x * b.y - b.x * a.y < 0.0f ? -1.0f : 1.0f;
                    const glm::vec2 right =
                        ((points[1] - points[0]) * b.y - (points[2] - points[0]) * a.y) * turned;
                    const glm::vec2 up =
                        ((points[2] - points[0]) * a.x - (points[1] - points[0]) * b.x) * turned;
                    const float length = glm::length(right);
                    if (length > 0.0f) frame = glm::vec3(right / length, 1.0f);
                    frame.z = right.y * up.x - right.x * up.y < 0.0f ? -2.0f : 2.0f;
                }
                for (int i = 0; i < 3; ++i) {
                    GpuVertex v{};
                    v.position = glm::vec3(points[i], 0.0f);
                    v.normal = frame;
                    v.color = draw.tint;
                    v.uv = uvs[i];
                    m_vertices.push_back(v);
                }
            }
            command->vertexCount += 6;
        }
    }

    void Batch2D::quad(const Source* source, const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& uv0,
                       const glm::vec2& uv1, const glm::vec4& color) {
        if (p1.x <= p0.x || p1.y <= p0.y) return;
        // Corners: top-left, top-right, bottom-right, bottom-left (uv0 = top-left)
        const glm::vec2 corners[4] = {p0, {p1.x, p0.y}, p1, {p0.x, p1.y}};
        const glm::vec2 uvs[4] = {uv0, {uv1.x, uv0.y}, uv1, {uv0.x, uv1.y}};
        quadCorners(source, corners, uvs, color);
    }

    void Batch2D::rect(const glm::vec2& pos, const glm::vec2& size, const glm::vec4& color) {
        quad(nullptr, pos, pos + size, {}, {}, color);
    }

    void Batch2D::rectOutline(const glm::vec2& pos, const glm::vec2& size, const glm::vec4& color,
                              float thickness) {
        const float t = std::min({thickness, size.x * 0.5f, size.y * 0.5f});
        if (t <= 0.0f) return;
        rect(pos, {size.x, t}, color);                                        // Top
        rect({pos.x, pos.y + size.y - t}, {size.x, t}, color);                // Bottom
        rect({pos.x, pos.y + t}, {t, size.y - 2.0f * t}, color);              // Left
        rect({pos.x + size.x - t, pos.y + t}, {t, size.y - 2.0f * t}, color); // Right
    }

    void Batch2D::line(const glm::vec2& a, const glm::vec2& b, const glm::vec4& color, float thickness) {
        const glm::vec2 d = b - a;
        const float length = glm::length(d);
        if (length <= 0.0f || thickness <= 0.0f) return;
        const glm::vec2 n = glm::vec2(-d.y, d.x) / length * (thickness * 0.5f);
        const glm::vec2 corners[4] = {a + n, b + n, b - n, a - n};
        const glm::vec2 uvs[4] = {};
        quadCorners(nullptr, corners, uvs, color);
    }

    void Batch2D::polygon(const glm::vec2* corners, std::size_t count, const glm::vec4& color) {
        // A fan of quads. The last one may be a triangle, with two corners in the same place.
        const glm::vec2 uvs[4] = {};
        for (std::size_t i = 1; i + 1 < count; i += 2) {
            const glm::vec2 fan[4] = {corners[0], corners[i], corners[i + 1],
                                      corners[std::min(i + 2, count - 1)]};
            quadCorners(nullptr, fan, uvs, color);
        }
    }

    void Batch2D::circle(const glm::vec2& center, float radius, const glm::vec4& color) {
        if (radius <= 0.0f) return;
        // Sides that stay within a quarter of a pixel of the circle
        constexpr std::size_t kMaxSides = 64;
        glm::vec2 corners[kMaxSides];
        const std::size_t sides =
            std::clamp(static_cast<std::size_t>(4.5f * std::sqrt(radius)) + 1, std::size_t{8}, kMaxSides);
        for (std::size_t i = 0; i < sides; ++i) {
            const float angle = 6.28318531f * static_cast<float>(i) / static_cast<float>(sides);
            corners[i] = center + radius * glm::vec2(std::cos(angle), std::sin(angle));
        }
        polygon(corners, sides, color);
    }

    void Batch2D::image(const Texture2D* texture, const glm::vec2& pos, const glm::vec2& size,
                        const glm::vec2& uvMin, const glm::vec2& uvMax, const glm::vec4& tint, bool nearest) {
        // Top-left on screen = (uMin, vMax) in Texture2D convention (v pointing up)
        const Source source{texture, nullptr, nearest};
        quad(&source, pos, pos + size, {uvMin.x, uvMax.y}, {uvMax.x, uvMin.y}, tint);
    }

    void Batch2D::sprite(const Texture2D* texture, const SpriteDraw& draw) {
        const glm::vec2 scaled = draw.size * draw.scale;
        if (scaled.x == 0.0f || scaled.y == 0.0f) return;
        // Corners relative to the pivot: top-left, top-right, bottom-right, bottom-left (as quad())
        const glm::vec2 origin = -draw.pivot * scaled;
        const glm::vec2 local[4] = {origin, origin + glm::vec2(scaled.x, 0.0f), origin + scaled,
                                    origin + glm::vec2(0.0f, scaled.y)};
        const float c = std::cos(draw.rotation);
        const float s = std::sin(draw.rotation);
        glm::vec2 corners[4];
        for (int i = 0; i < 4; ++i) {
            // With y down this rotation turns clockwise on screen
            corners[i] =
                draw.position + glm::vec2(local[i].x * c - local[i].y * s, local[i].x * s + local[i].y * c);
        }
        // Texture2D convention: screen top = v max. Flips swap the u or v ends.
        const float uLeft = draw.flipX ? draw.uvMax.x : draw.uvMin.x;
        const float uRight = draw.flipX ? draw.uvMin.x : draw.uvMax.x;
        const float vTop = draw.flipY ? draw.uvMin.y : draw.uvMax.y;
        const float vBottom = draw.flipY ? draw.uvMax.y : draw.uvMin.y;
        const glm::vec2 uvs[4] = {{uLeft, vTop}, {uRight, vTop}, {uRight, vBottom}, {uLeft, vBottom}};
        const Source source{texture, draw.normalMap, draw.nearest};
        quadCorners(&source, corners, uvs, draw.tint);
    }

    glm::vec2 Batch2D::text(const Font& font, const Texture2D* atlasTexture, const glm::vec2& pos,
                            std::string_view str, const glm::vec4& color, float scale,
                            const TextEffects& effects) {
        if (!font.valid() || str.empty() || !(scale > 0.0f)) return glm::vec2(0.0f);
        Source source{atlasTexture, nullptr, font.isPixelFont()};
        source.text.range = font.distanceRange();
        // What is behind goes first, for all letters: that of one is never on top of another
        if (source.text.range > 0.0f) {
            // The atlas knows no further than half of the range around a glyph
            const float furthest = std::max(source.text.range * 0.5f - 1.0f, 0.0f);
            Source layer = source;
            if (effects.hasOutline()) layer.text.grow = std::min(effects.outline / scale, furthest);
            if (effects.hasShadow()) {
                Source shadow = layer; // That of the outline, too
                shadow.text.soft = effects.shadowSoftness / scale;
                textLayer(font, shadow, pos + effects.shadow, str, fade(effects.shadowColor, color.a), scale);
            }
            if (effects.hasOutline())
                textLayer(font, layer, pos, str, fade(effects.outlineColor, color.a), scale);
        } else {
            // Other fonts: copies around it, without softness
            const auto around = [&](const glm::vec2& offset, float width, const glm::vec4& behind) {
                for (int y = -1; y <= 1; ++y)
                    for (int x = -1; x <= 1; ++x)
                        if (x != 0 || y != 0)
                            textLayer(font, source, pos + offset + glm::vec2(x, y) * width, str, behind,
                                      scale);
            };
            const float width =
                font.isPixelFont() ? std::max(std::round(effects.outline), 1.0f) : effects.outline;
            if (effects.hasShadow() && effects.shadow != glm::vec2(0.0f)) {
                if (effects.hasOutline())
                    around(effects.shadow, width, fade(effects.shadowColor, color.a));
                else
                    textLayer(font, source, pos + effects.shadow, str, fade(effects.shadowColor, color.a),
                              scale);
            }
            if (effects.hasOutline()) around({}, width, fade(effects.outlineColor, color.a));
        }
        return textLayer(font, source, pos, str, color, scale);
    }

    glm::vec2 Batch2D::textLayer(const Font& font, const Source& source, const glm::vec2& pos,
                                 std::string_view str, const glm::vec4& color, float scale) {
        const glm::vec2 atlasSize(float(font.atlas().width()), float(font.atlas().height()));
        const bool nearest = source.nearest;
        // Pixel font: snap pen to integer pixels so nearest sampling does not distort glyphs
        const glm::vec2 origin = nearest ? glm::round(pos) : pos;
        glm::vec2 pen = origin;
        float widest = 0.0f;
        int lines = 1;
        char32_t last = 0;
        for (std::size_t i = 0; i < str.size();) {
            const char32_t c = nextCodepoint(str, i);
            if (c == U'\n') {
                widest = std::max(widest, pen.x - origin.x);
                pen.x = origin.x;
                pen.y += font.lineHeight() * scale;
                lines++;
                last = 0;
                continue;
            }
            pen.x += font.kerning(last, c) * scale;
            last = c;
            const Glyph& g = font.glyph(c);
            if (g.size.x > 0 && g.size.y > 0) {
                glm::vec2 p0 = pen + g.offset * scale;
                if (nearest) p0 = glm::round(p0);
                const glm::vec2 p1 = p0 + glm::vec2(g.size) * scale;
                // Atlas has row 0 at top; Texture2D stores it flipped (v = 1 at top)
                const glm::vec2 a = glm::vec2(g.atlasPos) / atlasSize;
                const glm::vec2 b = glm::vec2(g.atlasPos + g.size) / atlasSize;
                quad(&source, p0, p1, {a.x, 1.0f - a.y}, {b.x, 1.0f - b.y}, color);
            }
            pen.x += g.advance * scale;
        }
        widest = std::max(widest, pen.x - origin.x);
        return {widest, float(lines) * font.lineHeight() * scale};
    }

    void Batch2D::sortLayers() {
        if (m_layersSorted) return;
        std::vector<std::uint32_t> order(m_quads.size());
        for (std::size_t i = 0; i < order.size(); ++i) order[i] = static_cast<std::uint32_t>(i);
        std::stable_sort(order.begin(), order.end(), [this](std::uint32_t a, std::uint32_t b) {
            return m_quads[a].layer < m_quads[b].layer;
        });

        std::vector<GpuVertex> vertices;
        vertices.reserve(m_vertices.size());
        std::vector<QuadInfo> quads;
        quads.reserve(m_quads.size());
        const std::vector<Draw2DCommand> oldCommands = std::move(m_commands);
        m_commands.clear();
        for (std::uint32_t index : order) {
            const QuadInfo& info = m_quads[index];
            const Draw2DCommand& old = oldCommands[info.command];
            const Source source{old.texture, old.normalMap, old.nearest, old.text};
            // The same merge rules as when the quads were added, now in layer order
            Draw2DCommand& command = commandFor(info.textured ? &source : nullptr, old.clip);
            if (command.vertexCount == 0) command.firstVertex = static_cast<std::uint32_t>(vertices.size());
            const auto first = m_vertices.begin() + std::ptrdiff_t(index) * 6;
            vertices.insert(vertices.end(), first, first + 6);
            command.vertexCount += 6;
            quads.push_back({info.layer, static_cast<std::uint32_t>(m_commands.size() - 1), info.textured});
        }
        m_vertices = std::move(vertices);
        m_quads = std::move(quads);
        m_layersSorted = true;
    }

    void Batch2D::pushClip(const Rect2D& rect) {
        m_clipStack.push_back(m_clipStack.empty() ? rect : m_clipStack.back().intersect(rect));
    }

    void Batch2D::popClip() {
        if (!m_clipStack.empty()) m_clipStack.pop_back();
    }
}
