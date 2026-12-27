#include <mge/narrative/DialogueCamera.h>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mge::narrative {

    namespace {
        bool same(const ShotFraming& a, const ShotFraming& b) {
            return a.size == b.size && a.of == b.of && a.with == b.with;
        }

        std::optional<ShotSize> sizeIn(const DialogueLine& line) {
            constexpr std::string_view kTag = "shot:";
            for (std::string_view tag : line.tags) {
                if (!tag.empty() && tag.front() == '#') tag.remove_prefix(1);
                if (tag.substr(0, kTag.size()) == kTag) return shotSizeByName(tag.substr(kTag.size()));
            }
            return std::nullopt;
        }
    } // namespace

    void DialogueCamera::reset() {
        m_wanted = m_framing = {};
        m_speaker.clear();
        m_other.clear();
        m_heard = 0;
        m_lines = 0;
        m_cuts = 0;
        m_seconds = 0.0f;
    }

    void DialogueCamera::listen(const DialogueRunner& runner, const ShotSubjects& subjects) {
        if (!runner.running() || runner.stepCount() == m_heard) return;
        m_heard = runner.stepCount();
        if (runner.step() == DialogueRunner::Step::Options) {
            if (player.empty() || !subjects(player)) return;
            const std::string& other = m_speaker == player ? m_other : m_speaker;
            m_wanted.of = player;
            m_wanted.with = other;
            m_wanted.size = ShotSize::Medium;
            return;
        }
        if (runner.step() != DialogueRunner::Step::Line) return;
        const DialogueLine& line = runner.line();
        if (line.speaker.empty() || !subjects(line.speaker)) return; // A narrator, a radio
        const bool first = m_speaker.empty();
        if (line.speaker != m_speaker) {
            m_other = m_speaker;
            m_speaker = line.speaker;
            m_lines = 0;
        }
        ++m_lines;
        if (m_other.empty() && player != m_speaker) m_other = player; // The one who is listening
        if (m_other.empty()) {
            for (std::string& name : runner.nodeSpeakers()) {
                if (name == m_speaker || !subjects(name)) continue;
                m_other = std::move(name);
                break;
            }
        }
        const bool alone = m_other.empty() || !subjects(m_other);

        m_wanted.of = m_speaker;
        m_wanted.with = alone ? std::string() : m_other;
        if (const std::optional<ShotSize> asked = sizeIn(line))
            m_wanted.size = *asked;
        else if (first && opening && !alone)
            m_wanted.size = ShotSize::Two;
        else if (closer > 0 && m_lines >= closer)
            m_wanted.size = ShotSize::Close;
        else
            m_wanted.size = alone ? ShotSize::Medium : ShotSize::Over;
    }

    void DialogueCamera::cut(const ShotSubjects& subjects, const glm::vec3& camera) {
        // The side of the line on which it is already, unless they are other two
        const bool pair = (m_wanted.of == m_framing.of && m_wanted.with == m_framing.with) ||
                          (m_wanted.of == m_framing.with && m_wanted.with == m_framing.of);
        m_wanted.left =
            pair && m_cuts > 0 ? m_framing.left : onTheLeft(m_wanted.of, m_wanted.with, camera, subjects);
        m_wanted.scale = scale;
        m_framing = m_wanted;
        ++m_cuts;
        m_seconds = 0.0f;

        m_shot = {};
        m_shot.framing = m_framing;
        m_shot.fovY = usualFov(m_framing.size);
        m_shot.handheld = CameraNoise::handheld(handheld, m_cuts);
        m_shot.move.seconds = 12.0f;
        m_shot.move.ease = ease::Ease::OutSine;
        m_shot.move.dolly = drift;
        const bool both = m_framing.size == ShotSize::Two || m_framing.size == ShotSize::Wide;
        if (blur > 0.0f && !both) {
            ShotFocus focus;
            focus.on = m_framing.of;
            focus.blur = blur;
            m_shot.focus = focus;
        }
    }

    bool DialogueCamera::update(const DialogueRunner& runner, const ShotSubjects& subjects,
                                const glm::vec3& camera, float dt) {
        if (!subjects) return false;
        m_seconds += std::max(dt, 0.0f);
        listen(runner, subjects);
        if (m_wanted.of.empty() || (m_cuts > 0 && (same(m_wanted, m_framing) || m_seconds < shortest)))
            return false;
        cut(subjects, camera);
        return true;
    }

    ShotState DialogueCamera::view(const ShotSubjects& subjects) const {
        return shotState(m_shot, "speaker", m_seconds, subjects);
    }

} // namespace mge::narrative
