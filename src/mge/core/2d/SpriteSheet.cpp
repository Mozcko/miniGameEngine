#include <mge/core/2d/SpriteSheet.h>

#include <mge/core/Json.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <utility>

namespace mge {

    SpriteSheet SpriteSheet::grid(glm::ivec2 imageSize, glm::ivec2 cellSize, int count, glm::ivec2 margin,
                                  glm::ivec2 spacing) {
        SpriteSheet sheet(imageSize);
        if (cellSize.x <= 0 || cellSize.y <= 0) {
            return sheet;
        }
        const glm::ivec2 step = cellSize + spacing;
        const glm::ivec2 cells = (imageSize - 2 * margin + spacing) / step;
        const int total = std::max(cells.x, 0) * std::max(cells.y, 0);
        const int n = count < 0 ? total : std::min(count, total);
        for (int i = 0; i < n; ++i) {
            SpriteFrame frame;
            frame.position = margin + glm::ivec2(i % cells.x, i / cells.x) * step;
            frame.size = cellSize;
            sheet.addFrame(frame);
        }
        return sheet;
    }

    int SpriteSheet::addFrame(const SpriteFrame& frame, const std::string& name) {
        const int index = static_cast<int>(m_frames.size());
        m_frames.push_back(frame);
        if (!name.empty()) {
            m_frameNames[name] = index;
        }
        return index;
    }

    int SpriteSheet::frameIndex(std::string_view name) const {
        const auto it = m_frameNames.find(name);
        return it == m_frameNames.end() ? -1 : it->second;
    }

    UvRect SpriteSheet::uv(int index) const {
        const SpriteFrame& f = frame(index);
        const glm::vec2 image = glm::max(glm::vec2(m_imageSize), glm::vec2(1.0f));
        const glm::vec2 topLeft = glm::vec2(f.position) / image;
        const glm::vec2 bottomRight = glm::vec2(f.position + f.size) / image;
        // Pixel rows count down from the top; Texture2D v counts up from the bottom
        return {{topLeft.x, 1.0f - bottomRight.y}, {bottomRight.x, 1.0f - topLeft.y}};
    }

    void SpriteSheet::addAnimation(SpriteAnimation animation) {
        std::string name = animation.name;
        m_animations[std::move(name)] = std::move(animation);
    }

    const SpriteAnimation* SpriteSheet::animation(std::string_view name) const {
        const auto it = m_animations.find(name);
        return it == m_animations.end() ? nullptr : &it->second;
    }

    namespace {

        // "walk 2.ase" < "walk 10.ase": digit runs compare as numbers (Aseprite hash keys)
        bool naturalLess(const std::string& a, const std::string& b) {
            std::size_t i = 0;
            std::size_t j = 0;
            while (i < a.size() && j < b.size()) {
                const bool da = std::isdigit(static_cast<unsigned char>(a[i])) != 0;
                const bool db = std::isdigit(static_cast<unsigned char>(b[j])) != 0;
                if (da && db) {
                    std::size_t ei = i;
                    std::size_t ej = j;
                    while (ei < a.size() && std::isdigit(static_cast<unsigned char>(a[ei])) != 0) ++ei;
                    while (ej < b.size() && std::isdigit(static_cast<unsigned char>(b[ej])) != 0) ++ej;
                    const std::string na = a.substr(i, ei - i);
                    const std::string nb = b.substr(j, ej - j);
                    const std::size_t za = na.find_first_not_of('0');
                    const std::size_t zb = nb.find_first_not_of('0');
                    const std::string ta = za == std::string::npos ? "" : na.substr(za);
                    const std::string tb = zb == std::string::npos ? "" : nb.substr(zb);
                    if (ta.size() != tb.size()) return ta.size() < tb.size();
                    if (ta != tb) return ta < tb;
                    i = ei;
                    j = ej;
                    continue;
                }
                if (a[i] != b[j]) return a[i] < b[j];
                ++i;
                ++j;
            }
            return a.size() - i < b.size() - j;
        }

        SpriteFrame readFrame(const json::Value& entry) {
            const json::Value& rect = entry["frame"];
            SpriteFrame frame;
            frame.position = {rect.integer("x"), rect.integer("y")};
            frame.size = {rect.integer("w"), rect.integer("h")};
            frame.duration = static_cast<float>(entry.number("duration", 100.0)) / 1000.0f;
            const json::Value& pivot = entry["pivot"]; // Optional (some exporters)
            if (pivot.isObject() && frame.size.x > 0 && frame.size.y > 0) {
                frame.pivot = {static_cast<float>(pivot.number("x")) / static_cast<float>(frame.size.x),
                               static_cast<float>(pivot.number("y")) / static_cast<float>(frame.size.y)};
            }
            return frame;
        }

    } // namespace

    std::optional<SpriteSheet> parseAsepriteJson(std::string_view text, std::string* error) {
        auto failWith = [&](const std::string& message) -> std::optional<SpriteSheet> {
            if (error) *error = message;
            return std::nullopt;
        };
        const json::ParseResult parsed = json::parse(text);
        if (!parsed) {
            return failWith("invalid JSON: " + parsed.error);
        }
        const json::Value& root = *parsed.value;
        const json::Value& meta = root["meta"];
        const json::Value& frames = root["frames"];
        if (!frames.isArray() && !frames.isObject()) {
            return failWith("no \"frames\"");
        }
        SpriteSheet sheet({meta["size"].integer("w"), meta["size"].integer("h")});
        if (frames.isArray()) {
            for (const json::Value& entry : frames.asArray()) {
                sheet.addFrame(readFrame(entry), entry.string("filename"));
            }
        } else {
            std::vector<std::string> keys;
            for (const auto& member : frames.asObject()) keys.push_back(member.first);
            std::sort(keys.begin(), keys.end(), naturalLess);
            for (const std::string& key : keys) sheet.addFrame(readFrame(frames[key]), key);
        }
        if (sheet.frameCount() == 0) {
            return failWith("no frames");
        }

        for (const json::Value& tag : meta["frameTags"].asArray()) {
            SpriteAnimation animation;
            animation.name = tag.string("name");
            const int from = std::clamp(tag.integer("from"), 0, sheet.frameCount() - 1);
            const int to = std::clamp(tag.integer("to", from), from, sheet.frameCount() - 1);
            for (int i = from; i <= to; ++i) animation.frames.push_back(i);
            const std::string direction = tag.string("direction", "forward");
            if (direction == "reverse" || direction == "pingpong_reverse") {
                std::reverse(animation.frames.begin(), animation.frames.end());
            }
            if (direction == "pingpong" || direction == "pingpong_reverse") {
                animation.mode = AnimationMode::PingPong;
            }
            // "repeat": play N times then stop
            const std::string repeat = tag.string("repeat");
            const int times = repeat.empty() ? 0 : std::atoi(repeat.c_str());
            if (times > 0) {
                const std::vector<int> once = animation.frames;
                for (int r = 1; r < times; ++r) {
                    animation.frames.insert(animation.frames.end(), once.begin(), once.end());
                }
                animation.mode = AnimationMode::Once;
            }
            for (int f : animation.frames) animation.durations.push_back(sheet.frame(f).duration);
            if (!animation.name.empty() && !animation.frames.empty()) {
                sheet.addAnimation(std::move(animation));
            }
        }
        return sheet;
    }

    void SpriteAnimator::play(const SpriteAnimation* animation, bool restart) {
        if (animation == m_animation && !restart) {
            return;
        }
        m_animation = animation;
        m_step = 0;
        m_time = 0.0f;
        m_direction = 1;
        m_finished = false;
    }

    float SpriteAnimator::stepDuration(int step) const {
        const auto index = static_cast<std::size_t>(step);
        if (index < m_animation->durations.size()) {
            return m_animation->durations[index];
        }
        const int frameIndex = m_animation->frames[index];
        if (sheet && frameIndex >= 0 && frameIndex < sheet->frameCount()) {
            return sheet->frame(frameIndex).duration;
        }
        return 0.1f;
    }

    void SpriteAnimator::update(float dt) {
        if (!m_animation || m_animation->frames.empty() || m_finished) {
            return;
        }
        const int n = static_cast<int>(m_animation->frames.size());
        m_time += dt * speed;
        for (int guard = 0; guard < 10000; ++guard) {
            const float duration = std::max(stepDuration(m_step), 1e-4f);
            if (m_time < duration) {
                break;
            }
            m_time -= duration;
            switch (m_animation->mode) {
            case AnimationMode::Loop: m_step = (m_step + 1) % n; break;
            case AnimationMode::Once:
                if (m_step + 1 < n) {
                    ++m_step;
                } else {
                    m_finished = true;
                    m_time = 0.0f;
                    return;
                }
                break;
            case AnimationMode::PingPong:
                if (n > 1) {
                    if (m_step + m_direction < 0 || m_step + m_direction >= n) {
                        m_direction = -m_direction;
                    }
                    m_step += m_direction;
                }
                break;
            }
        }
    }

    int SpriteAnimator::frame() const {
        if (!m_animation || m_animation->frames.empty()) {
            return -1;
        }
        return m_animation->frames[static_cast<std::size_t>(m_step)];
    }

} // namespace mge
