#include <mge/narrative/CutscenePlayer.h>

#include <mge/core/Log.h>
#include <mge/core/ScratchVector.h>
#include <mge/core/anim/BodyGesture.h>
#include <mge/core/anim/LipSync.h>
#include <mge/core/ecs/Camera.h>
#include <mge/core/ecs/Registry.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace mge::narrative {

    namespace {
        constexpr float kTailSeconds = 0.3f; // For a clip that nothing follows in the next section
        constexpr float kFaceSeconds = 0.5f; // To go back to what the game made them feel
        constexpr int kMaxSections = 256;    // In one step: they are going round in circles

        float fade(float t) {
            t = std::clamp(t, 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        bool same(const Transform& a, const Transform& b) {
            return a.position == b.position && a.rotation == b.rotation;
        }

        // The section doesn't go past it until it's over
        bool stops(const CutsceneCue& cue) {
            return cue.type == CutsceneCue::Type::Qte ||
                   (cue.type == CutsceneCue::Type::Dialogue && cue.hold);
        }

        CutsceneEvent eventOf(const CutsceneCue& cue, bool skipped) {
            CutsceneEvent event;
            switch (cue.type) {
            case CutsceneCue::Type::Sound: event.type = CutsceneEvent::Type::Sound; break;
            case CutsceneCue::Type::Line: event.type = CutsceneEvent::Type::Line; break;
            case CutsceneCue::Type::Dialogue: event.type = CutsceneEvent::Type::Dialogue; break;
            case CutsceneCue::Type::Qte: event.type = CutsceneEvent::Type::Qte; break;
            case CutsceneCue::Type::Event: event.type = CutsceneEvent::Type::Event; break;
            }
            event.id = cue.id;
            event.speaker = cue.speaker;
            event.text = cue.text;
            event.voice = cue.voice;
            event.duration = cue.duration;
            event.args = cue.args;
            event.skipped = skipped;
            return event;
        }

        Transform transformAt(const std::vector<CutsceneTransformKey>& keys, const Transform& initial,
                              float time) {
            Transform from = initial;
            float start = 0.0f;
            for (const CutsceneTransformKey& key : keys) {
                Transform to = from;
                if (key.position) to.position = *key.position;
                if (key.rotation) to.rotation = *key.rotation;
                if (key.scale) to.scale = *key.scale;
                if (time < key.time) {
                    const float t = ease::apply(key.ease, (time - start) / (key.time - start));
                    from.position = glm::mix(from.position, to.position, t);
                    from.rotation = glm::normalize(glm::slerp(from.rotation, to.rotation, t));
                    from.scale = glm::mix(from.scale, to.scale, t);
                    return from;
                }
                from = to;
                start = key.time;
            }
            return from;
        }
    } // namespace

    CutscenePlayer::CutscenePlayer(std::shared_ptr<const Cutscene> cutscene)
        : m_cutscene(std::move(cutscene)) {}

    CutscenePlayer::CutscenePlayer(Handle<Cutscene> cutscene) : m_asset(std::move(cutscene)) {}

    void CutscenePlayer::setCutscene(std::shared_ptr<const Cutscene> cutscene) {
        m_cutscene = std::move(cutscene);
        m_asset = {};
        m_playing = m_waiting = m_wantsPlay = false;
        m_qte.reset();
    }

    const Cutscene* CutscenePlayer::cutscene() const {
        return m_cutscene.get();
    }

    Entity CutscenePlayer::actor(std::string_view name) const {
        const auto found = m_actors.find(name);
        return found == m_actors.end() ? kNullEntity : found->second;
    }

    const CutsceneSection* CutscenePlayer::current() const {
        return m_cutscene ? m_cutscene->find(m_section) : nullptr;
    }

    float CutscenePlayer::duration() const {
        const CutsceneSection* section = current();
        return section ? section->duration : 0.0f;
    }

    // ---- Control ----

    bool CutscenePlayer::play(std::string_view section) {
        m_section = section;
        m_wantsPlay = false;
        if (!m_cutscene && m_asset.ready()) {
            m_cutscene = std::make_shared<Cutscene>(*m_asset);
            m_version = m_asset.version();
        }
        if (!m_cutscene) {
            m_wantsPlay = m_asset.valid() && !m_asset.failed();
            return false;
        }
        if (m_section.empty()) m_section = m_cutscene->start;
        if (!current()) {
            MGE_LOG_WARN("Narrative", "unknown section \"", m_section, "\" of a cutscene");
            m_playing = false;
            return false;
        }
        m_playing = true;
        m_paused = m_waiting = m_answered = m_entered = false;
        m_qte.reset();
        giveQtes();
        m_time = 0.0f;
        m_branch.clear();
        m_tails.clear();
        m_from.reset();
        return true;
    }

    void CutscenePlayer::stop(Registry& registry) {
        m_wantsPlay = false;
        if (!m_playing) return;
        leave(registry);
        CutsceneEvent event;
        event.type = CutsceneEvent::Type::Jumped;
        m_events.push_back(std::move(event));
    }

    void CutscenePlayer::finish(Registry& registry) {
        leave(registry);
        CutsceneEvent event;
        event.type = CutsceneEvent::Type::Finished;
        m_events.push_back(std::move(event));
    }

    void CutscenePlayer::leave(Registry& registry) {
        m_playing = m_waiting = m_entered = false;
        if (ownsQte()) m_quick->cancel();
        m_qte.reset();
        m_tails.clear();
        clearOverlays(registry);
        closeMouths(registry);
        for (const Feeling& feeling : m_feelings)
            if (Face* face = registry.valid(feeling.entity) ? registry.tryGet<Face>(feeling.entity) : nullptr)
                face->release(kFaceSeconds);
        m_feelings.clear();
        for (const Looking& looking : m_looks)
            if (Attention* attention =
                    registry.valid(looking.entity) ? registry.tryGet<Attention>(looking.entity) : nullptr)
                attention->release();
        m_looks.clear();
        leaveStagings(registry);
        if (m_wrote && registry.valid(m_camera)) {
            Transform* place = registry.tryGet<Transform>(m_camera);
            if (place && same(*place, m_written)) {
                place->position = gameplay.position;
                place->rotation = gameplay.rotation;
            }
            Camera* camera = registry.tryGet<Camera>(m_camera);
            if (camera && camera->fovY == m_writtenFov) camera->fovY = gameplay.fovY;
        }
        m_wrote = false;
    }

    bool CutscenePlayer::branch(std::string_view section) {
        if (!m_cutscene || !m_cutscene->find(section)) {
            MGE_LOG_WARN("Narrative", "unknown section \"", section, "\" of a cutscene");
            return false;
        }
        m_branch = section;
        return true;
    }

    bool CutscenePlayer::handleCommand(const DialogueCommand& command) {
        if (command.name != "section") return false;
        branch(command.args.empty() ? std::string_view() : std::string_view(command.args[0]));
        return true;
    }

    void CutscenePlayer::resume() {
        if (!m_waiting) return;
        m_waiting = false;
        m_answered = !m_branch.empty();
    }

    std::vector<CutsceneEvent> CutscenePlayer::takeEvents() {
        std::vector<CutsceneEvent> out;
        out.swap(m_events);
        return out;
    }

    // ---- Time ----

    void CutscenePlayer::refresh(Registry& registry) {
        if (!m_asset.ready() || (m_cutscene && m_asset.version() == m_version)) return;
        m_version = m_asset.version();
        m_cutscene = std::make_shared<Cutscene>(*m_asset);
        if (m_wantsPlay) play(std::string(m_section));
        if (!m_playing) return;
        giveQtes();
        const CutsceneSection* section = current(); // Edited while it plays
        if (!section) {
            finish(registry);
            return;
        }
        m_time = std::min(m_time, section->duration);
        const auto after = [](float t, const auto& item) { return t < item.time; };
        m_nextCue = std::size_t(std::upper_bound(section->cues.begin(), section->cues.end(), m_time, after) -
                                section->cues.begin());
        m_nextShot =
            std::size_t(std::upper_bound(section->camera.begin(), section->camera.end(), m_time, after) -
                        section->camera.begin());
        if (!m_entered) return;
        for (const CutsceneSection::TransformTrack& track : section->transforms) remember(registry, track);
        meetActors(registry);
        for (Acting& acting : m_acting) acting.planned = false;
    }

    void CutscenePlayer::remember(Registry& registry, const CutsceneSection::TransformTrack& track) {
        const Entity entity = actor(track.actor);
        if (!registry.valid(entity)) return;
        const Transform* place = registry.tryGet<Transform>(entity);
        const bool known = std::any_of(m_initial.begin(), m_initial.end(),
                                       [&](const Initial& initial) { return initial.entity == entity; });
        if (place && !known) m_initial.push_back({entity, *place});
    }

    void CutscenePlayer::enter(Registry& registry) {
        const CutsceneSection* section = current();
        m_entered = true;
        m_held = 0.0;
        m_waits.clear();
        checkNames(registry);
        closeMouths(registry);
        m_nextCue = m_nextShot = 0;
        dialogueCamera.reset();
        m_initial.clear();
        for (Feeling& feeling : m_feelings) { // Each section goes on from the one before
            if (Face* face = registry.valid(feeling.entity) ? registry.tryGet<Face>(feeling.entity) : nullptr)
                feeling.start = face->mix();
            feeling.from = feeling.last = -1.0f;
        }
        for (const CutsceneSection::TransformTrack& track : section->transforms) remember(registry, track);
        leaveStagings(registry);
        for (const CutsceneSection::TransformTrack& track : section->transforms) {
            const Entity entity = actor(track.actor);
            if (Staging* staging = registry.valid(entity) ? registry.tryGet<Staging>(entity) : nullptr)
                staging->letGo();
        }
        meetActors(registry);
    }

    void CutscenePlayer::goOn(Registry& registry) {
        const CutsceneSection* section = current();
        const std::string next = m_branch.empty() ? section->next : m_branch;
        letGesturesGoOn(registry);
        if (next.empty()) {
            evaluate(registry);
            finish(registry);
            return;
        }
        m_branch = next; // So that the camera doesn't go back to the game
        evaluate(registry);
        m_from = m_view;
        m_branch.clear();
        m_answered = false;
        looksGoOn(registry);

        // What was playing stays below until something else has taken its place
        ScratchVector<std::pair<Entity, ClipPlay>> clips;
        playedClips(*section, m_time, *clips);
        m_tails.clear();
        m_section = next;
        const CutsceneSection* following = current();
        for (auto& [entity, clip] : *clips) {
            Tail tail{entity, std::move(clip), kTailSeconds, true};
            for (const CutsceneSection::AnimationTrack& track : following->animations)
                if (actor(track.actor) == tail.entity && !track.clips.empty() &&
                    track.clips.front().time <= 0.0f) {
                    tail.until = track.clips.front().fadeIn;
                    tail.fades = false;
                }
            m_tails.push_back(std::move(tail));
        }
        m_time = 0.0f;
        m_entered = false;
    }

    void CutscenePlayer::fireShot(const CutsceneCameraKey& key, bool skipped) {
        const auto shot = m_cutscene->shots.shots.find(key.shot);
        if (shot == m_cutscene->shots.shots.end()) return;
        for (const LightCue& light : shot->second.lights) {
            CutsceneEvent event;
            event.type = CutsceneEvent::Type::Light;
            event.id = light.name;
            event.light = light;
            event.skipped = skipped;
            m_events.push_back(std::move(event));
        }
    }

    bool CutscenePlayer::fireUntil(const CutsceneSection& section, float time, Firing how) {
        const auto due = [&](float at) { return how == Firing::Seek ? at < time : at <= time; };
        while (true) {
            const bool shot = m_nextShot < section.camera.size() && due(section.camera[m_nextShot].time);
            const bool cue = m_nextCue < section.cues.size() && due(section.cues[m_nextCue].time);
            if (!shot && !cue) return false;
            if (shot && (!cue || section.camera[m_nextShot].time <= section.cues[m_nextCue].time)) {
                fireShot(section.camera[m_nextShot++], how != Firing::Play);
                continue;
            }
            const CutsceneCue& next = section.cues[m_nextCue];
            if (how == Firing::Play && m_qte && stops(next)) return false; // One thing at a time
            ++m_nextCue;
            if (next.type == CutsceneCue::Type::Dialogue) {
                if (how == Firing::Seek || (how == Firing::Skip && !next.hold)) continue;
                startDialogue(next);
                if (m_waiting) {
                    m_time = next.time;
                    return true;
                }
            } else if (next.type == CutsceneCue::Type::Qte) {
                if (how == Firing::Seek) continue;
                const bool decides = !next.success.empty() || !next.fail.empty();
                if (how == Firing::Skip && !decides) continue;
                m_time = next.time;
                startQte(next);
                return true;
            } else if (how == Firing::Play || next.type == CutsceneCue::Type::Event) {
                m_events.push_back(eventOf(next, how != Firing::Play));
            }
        }
    }

    void CutscenePlayer::startDialogue(const CutsceneCue& cue) {
        if (m_runner) {
            if (!m_runner->start(cue.id)) {
                MGE_LOG_WARN("Narrative", "a cutscene wants the dialogue \"", cue.id,
                             "\", which isn't there");
                return;
            }
            m_runner->advance();
        }
        m_events.push_back(eventOf(cue, false));
        m_waiting = cue.hold;
    }

    // Up to a choice: false
    bool CutscenePlayer::skipDialogue() {
        if (!m_runner) return false;
        while (m_runner->running()) {
            if (m_runner->step() == DialogueRunner::Step::Options) return false;
            if (m_quick && m_runner->step() == DialogueRunner::Step::Command &&
                m_runner->command().name == "qte") {
                if (!m_quick->settings.automatic) return false;
                answerQteCommand(*m_runner, true);
                m_runner->advance();
                continue;
            }
            if (m_runner->step() == DialogueRunner::Step::Command && !handleCommand(m_runner->command())) {
                CutsceneEvent event;
                event.id = m_runner->command().name;
                event.args = m_runner->command().args;
                event.skipped = true;
                m_events.push_back(std::move(event));
            }
            m_runner->advance();
        }
        resume();
        return true;
    }

    void CutscenePlayer::giveQtes() {
        if (!m_quick || !m_cutscene) return;
        for (const auto& [name, qte] : m_cutscene->qtes) m_quick->add(name, qte);
    }

    void CutscenePlayer::startQte(const CutsceneCue& cue) {
        m_events.push_back(eventOf(cue, false));
        m_qte = Qte{cue, 0};
        if (m_quick && m_quick->start(cue.id)) {
            m_qte->started = m_quick->started();
            return;
        }
        if (!m_quick)
            MGE_LOG_WARN("Narrative", "a cutscene has the qte \"", cue.id,
                         "\", and nobody to play it: setQuickTime()");
        endQte(true);
    }

    bool CutscenePlayer::ownsQte() const {
        return m_qte && m_quick && m_quick->started() == m_qte->started;
    }

    void CutscenePlayer::endQte(bool won) {
        const Qte qte = std::move(*m_qte);
        m_qte.reset();
        CutsceneEvent event = eventOf(qte.cue, false);
        event.type = CutsceneEvent::Type::QteOver;
        event.won = won;
        m_events.push_back(std::move(event));
        const std::string& to = won ? qte.cue.success : qte.cue.fail;
        if (to.empty()) return;
        m_branch = to;
        m_answered = true;
    }

    // Up to one that decides something: false
    bool CutscenePlayer::skipQte() {
        const bool decides = !m_qte->cue.success.empty() || !m_qte->cue.fail.empty();
        const bool own = ownsQte();
        if (own && m_quick->over()) {
            endQte(m_quick->won());
            return true;
        }
        if (own && decides && !m_quick->settings.automatic) return false;
        if (own) m_quick->cancel();
        endQte(true);
        return true;
    }

    void CutscenePlayer::hold(float seconds) {
        m_held += double(seconds);
        if (m_waits.empty() || m_waits.back().time != m_time) m_waits.push_back({m_time, 0.0f});
        m_waits.back().seconds += seconds;
    }

    void CutscenePlayer::advance(Registry& registry, float dt) {
        float left = std::max(dt, 0.0f);
        for (int turn = 0; turn < kMaxSections; ++turn) {
            const CutsceneSection* section = current();
            if (!m_entered) enter(registry);
            if (m_waiting) {
                if (m_runner && !m_runner->running()) resume();
                if (m_waiting) {
                    hold(left);
                    return;
                }
            }
            if (m_qte && !(ownsQte() && m_quick->active())) endQte(ownsQte() && m_quick->won());
            if (m_answered) { // By the dialogue or the QTE that has just ended
                goOn(registry);
                if (!m_playing) return;
                continue;
            }
            float stop = section->duration;
            for (std::size_t i = m_nextCue; i < section->cues.size() && section->cues[i].time < stop; ++i)
                if (stops(section->cues[i])) stop = section->cues[i].time;
            const float rate = m_qte ? m_qte->cue.rate : 1.0f;
            if (rate <= 0.0f) {
                fireUntil(*section, m_time, Firing::Play);
                hold(left);
                return;
            }
            const float step = std::max(stop - m_time, 0.0f);
            const bool arrives = left * rate >= step;
            m_time = arrives ? std::max(stop, m_time) : m_time + left * rate;
            left = arrives ? left - step / rate : 0.0f;
            if (fireUntil(*section, m_time, Firing::Play)) continue;
            if (m_qte) { // It has to end before anything else
                if (arrives) hold(left);
                return;
            }
            if (m_time < section->duration) {
                if (left > 0.0f) continue; // A dialogue that isn't there
                return;
            }
            goOn(registry);
            if (!m_playing) return;
        }
        MGE_LOG_WARN("Narrative", "the sections of a cutscene go round in circles at \"", m_section, "\"");
    }

    void CutscenePlayer::update(Registry& registry, float dt) {
        refresh(registry);
        if (!m_playing) return;
        if (!m_paused) advance(registry, dt * speed);
        if (m_playing && !m_paused) followDialogue(registry, dt * speed);
        if (m_playing) evaluate(registry);
    }

    void CutscenePlayer::seek(Registry& registry, float time) {
        refresh(registry);
        if (!m_playing) return;
        const CutsceneSection* section = current();
        if (!m_entered) enter(registry);
        CutsceneEvent event;
        event.type = CutsceneEvent::Type::Jumped;
        m_events.push_back(std::move(event));
        m_waiting = m_answered = false;
        if (ownsQte()) m_quick->cancel();
        m_qte.reset();
        m_branch.clear();
        m_tails.clear();
        dialogueCamera.reset();
        m_held = 0.0;
        m_waits.clear();
        time = std::clamp(time, 0.0f, section->duration);
        if (time > m_time) fireUntil(*section, time, Firing::Seek);
        const auto before = [](const auto& item, float t) { return item.time < t; };
        m_nextCue = std::size_t(std::lower_bound(section->cues.begin(), section->cues.end(), time, before) -
                                section->cues.begin());
        m_nextShot =
            std::size_t(std::lower_bound(section->camera.begin(), section->camera.end(), time, before) -
                        section->camera.begin());
        m_time = time;
        evaluate(registry);
    }

    void CutscenePlayer::skip(Registry& registry) {
        refresh(registry);
        if (!m_playing) return;
        CutsceneEvent event;
        event.type = CutsceneEvent::Type::Jumped;
        m_events.push_back(std::move(event));
        for (int turn = 0; turn < kMaxSections; ++turn) {
            const CutsceneSection* section = current();
            if (!m_entered) enter(registry);
            if ((m_waiting && !skipDialogue()) || (m_qte && !skipQte())) {
                evaluate(registry);
                return;
            }
            if (!m_answered) {
                if (fireUntil(*section, section->duration, Firing::Skip)) continue;
                m_time = section->duration;
            }
            goOn(registry);
            if (!m_playing) return;
        }
        MGE_LOG_WARN("Narrative", "a cutscene that never ends can't be skipped: \"", m_section, "\"");
        evaluate(registry);
    }

    // ---- What there is at m_time ----

    float CutscenePlayer::value(std::string_view name, float fallback) const {
        const CutsceneSection* section = m_playing ? current() : nullptr;
        if (!section) return fallback;
        const auto curve = section->values.find(name);
        return curve == section->values.end() || curve->second.empty() ? fallback
                                                                       : sampleCurve(curve->second, m_time);
    }

    std::vector<const CutsceneCue*> CutscenePlayer::lines() const {
        std::vector<const CutsceneCue*> out;
        const CutsceneSection* section = m_playing ? current() : nullptr;
        if (!section) return out;
        for (const CutsceneCue& cue : section->cues)
            if (cue.type == CutsceneCue::Type::Line && cue.time <= m_time && m_time < cue.time + cue.duration)
                out.push_back(&cue);
        return out;
    }

    void CutscenePlayer::evaluate(Registry& registry) {
        poseActors(registry);
        moveStagings(registry);
        evaluateView(registry); // Shots can follow them
        moveMouths(registry);
        moveFaces(registry);
        moveLooks(registry);
    }

    ShotSubjects CutscenePlayer::subjects(Registry& registry) const {
        return [this, &registry](std::string_view name) { return subjectOf(registry, actor(name)); };
    }

    bool CutscenePlayer::showsSpeaker(const CutsceneCameraKey& key) const {
        return key.shot == "speaker" && !m_cutscene->shots.shots.count(key.shot);
    }

    void CutscenePlayer::followDialogue(Registry& registry, float dt) {
        const std::vector<CutsceneCameraKey>& keys = current()->camera;
        const auto next =
            std::upper_bound(keys.begin(), keys.end(), m_time,
                             [](float t, const CutsceneCameraKey& key) { return t < key.time; });
        if (m_runner && next != keys.begin() && showsSpeaker(*(next - 1)))
            dialogueCamera.update(*m_runner, subjects(registry), m_view.position, dt);
    }

    void CutscenePlayer::evaluateView(Registry& registry) {
        const CutsceneSection& section = *current();
        Transform* place = registry.valid(m_camera) ? registry.tryGet<Transform>(m_camera) : nullptr;
        Camera* camera = registry.valid(m_camera) ? registry.tryGet<Camera>(m_camera) : nullptr;
        if (place && (!m_wrote || !same(*place, m_written))) { // The game has moved it
            gameplay.position = place->position;
            gameplay.rotation = place->rotation;
        }
        if (camera && (!m_wrote || camera->fovY != m_writtenFov)) gameplay.fovY = camera->fovY;

        const ShotSubjects who = subjects(registry);
        ShotState view = m_from ? *m_from : gameplay;
        for (const CutsceneCameraKey& key : section.camera) {
            if (key.time > m_time) break;
            ShotState to;
            if (showsSpeaker(key)) {
                if (!dialogueCamera.shot()) continue; // As it was, until somebody says something
                to = dialogueCamera.view(who);
                to.grade = view.grade;
                to.letterbox = view.letterbox;
            } else {
                const auto shot = m_cutscene->shots.shots.find(key.shot);
                if (shot == m_cutscene->shots.shots.end()) continue;
                to = shotState(shot->second, key.shot, elapsed(key.time), who);
                const auto grade = m_cutscene->shots.grades.find(shot->second.grade);
                to.grade = grade == m_cutscene->shots.grades.end() ? view.grade : grade->second;
            }
            const float t = key.blend > 0.0f ? std::min((m_time - key.time) / key.blend, 1.0f) : 1.0f;
            view = mixShots(view, to, t < 1.0f ? ease::apply(key.ease, t) : 1.0f);
        }
        const ShotLens ofShots = view.lens;
        for (const CutsceneFocus& key : section.focus) {
            if (key.time > m_time) break;
            const float t = key.fadeIn > 0.0f ? std::min((m_time - key.time) / key.fadeIn, 1.0f) : 1.0f;
            const ShotLens to =
                key.focus.on == "shot" ? ofShots : lensOf(key.focus, view.position, view.rotation, 0.0f, who);
            view.lens = mixLenses(view.lens, to, t < 1.0f ? ease::apply(key.ease, t) : 1.0f);
        }
        for (const CutsceneShake& cue : section.shakes)
            if (cue.time <= m_time)
                sway(view, cameraShake(cue.strength, elapsed(cue.time), cue.seconds,
                                       std::uint32_t(cue.time * 1000.0f)));
        const float back = m_cutscene->blendOut;
        if (back > 0.0f && section.next.empty() && m_branch.empty())
            view = mixShots(view, gameplay, fade((m_time - (section.duration - back)) / back));
        m_view = view;

        if (place) {
            place->position = view.position;
            place->rotation = view.rotation;
            m_written = *place;
        }
        if (camera) camera->fovY = m_writtenFov = view.fovY;
        m_wrote = true;
    }

    void CutscenePlayer::playedClips(const CutsceneSection& section, float time,
                                     std::vector<std::pair<Entity, ClipPlay>>& out) const {
        for (const CutsceneSection::AnimationTrack& track : section.animations) {
            const Entity entity = actor(track.actor);
            for (std::size_t i = 0; i < track.clips.size(); ++i) {
                const CutsceneClip& clip = track.clips[i];
                if (clip.time > time) break;
                const CutsceneClip* next = i + 1 < track.clips.size() ? &track.clips[i + 1] : nullptr;
                float end =
                    clip.duration > 0.0f ? clip.time + clip.duration : std::numeric_limits<float>::infinity();
                // Another one takes its place, once it's all there
                const bool followed = next && (clip.duration <= 0.0f || next->time <= end);
                if (followed) end = next->time + next->fadeIn;
                if (time >= end) continue;
                float weight = clip.weight;
                if (clip.fadeIn > 0.0f) weight *= fade((time - clip.time) / clip.fadeIn);
                if (!followed && clip.fadeOut > 0.0f)
                    weight *= fade((std::min(end, section.duration) - time) / clip.fadeOut);
                const float held = clip.loop ? static_cast<float>(m_held) : 0.0f;
                out.emplace_back(entity,
                                 ClipPlay{clip.clip, clip.offset + (time - clip.time + held) * clip.speed,
                                          clip.loop, weight, clip.joint, OverlaySource::Cutscene});
            }
        }
    }

    void CutscenePlayer::clearOverlays(Registry& registry) {
        for (const auto& bound : m_actors)
            if (registry.valid(bound.second))
                if (AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(bound.second))
                    overlay->clear(OverlaySource::Cutscene);
    }

    void CutscenePlayer::poseActors(Registry& registry) {
        const CutsceneSection& section = *current();
        for (const CutsceneSection::TransformTrack& track : section.transforms) {
            const Entity entity = actor(track.actor);
            for (const Initial& initial : m_initial)
                if (initial.entity == entity && registry.valid(entity))
                    if (Transform* place = registry.tryGet<Transform>(entity))
                        *place = transformAt(track.keys, initial.place, m_time);
        }

        clearOverlays(registry);
        const auto overlayOf = [&](Entity entity) -> AnimationOverlay* {
            if (!registry.valid(entity)) return nullptr;
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(entity);
            return overlay ? overlay : &registry.add<AnimationOverlay>(entity);
        };
        for (const Tail& tail : m_tails) {
            if (m_time >= tail.until) continue;
            ClipPlay clip = tail.clip;
            clip.time += m_time;
            if (tail.fades) clip.weight *= 1.0f - fade(m_time / tail.until);
            if (AnimationOverlay* overlay = overlayOf(tail.entity)) overlay->play(std::move(clip));
        }
        ScratchVector<std::pair<Entity, ClipPlay>> clips;
        playedClips(section, m_time, *clips);
        for (auto& [entity, clip] : *clips)
            if (AnimationOverlay* overlay = overlayOf(entity)) overlay->play(std::move(clip));
        for (const CutsceneSection::MorphTrack& track : section.morphs)
            if (AnimationOverlay* overlay = overlayOf(actor(track.actor)))
                overlay->set({track.target, sampleCurve(track.keys, m_time), 1.0f, OverlaySource::Cutscene});
        for (const CutsceneSection::GestureTrack& track : section.gestures) {
            const Entity entity = actor(track.actor);
            const BodyGestures* known =
                registry.valid(entity) ? registry.tryGet<BodyGestures>(entity) : nullptr;
            if (!known) continue;
            for (const CutsceneGesture& cue : track.cues) {
                const BodyGesture* gesture = cue.time <= m_time ? known->library.find(cue.name) : nullptr;
                if (AnimationOverlay* overlay = gesture ? overlayOf(entity) : nullptr)
                    applyGesture(*gesture, elapsed(cue.time), cue.weight, *overlay, OverlaySource::Cutscene);
            }
        }
    }

    float CutscenePlayer::elapsed(float since) const {
        float out = m_time - since;
        for (const Wait& wait : m_waits)
            if (wait.time >= since) out += wait.seconds;
        return out;
    }

    void CutscenePlayer::letGesturesGoOn(Registry& registry) {
        for (const CutsceneSection::GestureTrack& track : current()->gestures) {
            const Entity entity = actor(track.actor);
            BodyGestures* known = registry.valid(entity) ? registry.tryGet<BodyGestures>(entity) : nullptr;
            if (!known) continue;
            for (const CutsceneGesture& cue : track.cues) {
                const BodyGesture* gesture = cue.time <= m_time ? known->library.find(cue.name) : nullptr;
                if (gesture && elapsed(cue.time) < gesture->duration())
                    known->play(cue.name, cue.weight, elapsed(cue.time));
            }
        }
    }

    // Of what only the actor knows if it is there
    void CutscenePlayer::checkNames(Registry& registry) const {
        const auto unknown = [&](const char* what, const std::string& name, const std::string& who) {
            MGE_LOG_WARN("Narrative", "in the section \"", m_section, "\" of a cutscene, ", who, " has no ",
                         what, " \"", name, "\"");
        };
        for (const CutsceneSection::GestureTrack& track : current()->gestures) {
            const Entity entity = actor(track.actor);
            const BodyGestures* known =
                registry.valid(entity) ? registry.tryGet<BodyGestures>(entity) : nullptr;
            for (const CutsceneGesture& cue : track.cues)
                if (known && !known->library.find(cue.name)) unknown("gesture", cue.name, track.actor);
        }
        for (const CutsceneSection::EmotionTrack& track : current()->emotions) {
            const Entity entity = actor(track.actor);
            const Face* face = registry.valid(entity) ? registry.tryGet<Face>(entity) : nullptr;
            for (const CutsceneEmotion& key : track.keys)
                if (face && !face->knows(key.emotion)) unknown("emotion", key.emotion, track.actor);
        }
        for (const CutsceneSection::StagingTrack& track : current()->stagings) {
            const Entity entity = actor(track.actor);
            if (registry.valid(entity) && !registry.tryGet<Staging>(entity))
                MGE_LOG_WARN("Narrative", "in the section \"", m_section, "\" of a cutscene, ", track.actor,
                             " goes somewhere without a Staging");
        }
        for (const CutsceneSection::LookTrack& track : current()->looks)
            for (const CutsceneLook& key : track.keys)
                if (!key.target.empty() && key.target != "none" && key.target != "camera" &&
                    !registry.valid(actor(key.target)))
                    MGE_LOG_WARN("Narrative", "in the section \"", m_section, "\" of a cutscene, ",
                                 track.actor, " looks at \"", key.target, "\", which isn't there");
    }

    void CutscenePlayer::moveMouths(Registry& registry) {
        for (const CutsceneSection::SpeechTrack& speech : current()->visemes) {
            const Entity entity = actor(speech.actor);
            LipSync* lips = registry.valid(entity) ? registry.tryGet<LipSync>(entity) : nullptr;
            if (!lips) continue;
            const CutsceneSection::VisemeCue* cue = nullptr;
            for (const CutsceneSection::VisemeCue& next : speech.cues)
                if (next.time <= m_time) cue = &next;
            const float now = cue ? elapsed(cue->time) : 0.0f; // Words end while it waits
            if (cue && now > cue->track->duration + lips->smoothing) cue = nullptr;
            const auto known = std::find_if(m_said.begin(), m_said.end(),
                                            [&](const auto& said) { return said.first == entity; });
            const std::shared_ptr<const VisemeTrack> before = known == m_said.end() ? nullptr : known->second;
            if (!cue) {
                if (known == m_said.end()) continue;
                if (lips->track() == before) lips->stop();
                m_said.erase(known);
                continue;
            }
            if (cue->track != before) {
                lips->speak(cue->track);
                if (known == m_said.end())
                    m_said.emplace_back(entity, cue->track);
                else
                    known->second = cue->track;
            }
            if (lips->track() == cue->track) lips->follow(now); // Or the game took it
        }
    }

    void CutscenePlayer::closeMouths(Registry& registry) {
        for (const auto& [entity, track] : m_said)
            if (LipSync* lips = registry.valid(entity) ? registry.tryGet<LipSync>(entity) : nullptr)
                if (lips->track() == track) lips->stop();
        m_said.clear();
    }

    void CutscenePlayer::moveFaces(Registry& registry) {
        for (const CutsceneSection::EmotionTrack& track : current()->emotions) {
            const Entity entity = actor(track.actor);
            Face* face = registry.valid(entity) ? registry.tryGet<Face>(entity) : nullptr;
            if (!face) continue;
            auto feeling = std::find_if(m_feelings.begin(), m_feelings.end(),
                                        [&](const Feeling& known) { return known.entity == entity; });
            if (feeling == m_feelings.end())
                feeling = m_feelings.insert(feeling, Feeling{entity, face->mix()});
            if (m_time < feeling->from) feeling->from = -1.0f; // It went back
            if (feeling->held && !face->held()) { // The game says something else, which lasts until a key
                feeling->start = face->mix();
                feeling->from = feeling->last;
            }
            feeling->last = m_time;
            feeling->held = face->held();
            const auto after = [&](const CutsceneEmotion& key) {
                return key.time > feeling->from && key.time <= m_time;
            };
            if (!face->held() && std::none_of(track.keys.begin(), track.keys.end(), after)) {
                feeling->start = face->mix();
                continue;
            }
            EmotionMix mix = feeling->start;
            for (std::size_t i = 0; i < track.keys.size(); ++i) {
                const CutsceneEmotion& key = track.keys[i];
                if (!after(key)) continue;
                const float end =
                    i + 1 < track.keys.size() ? std::min(track.keys[i + 1].time, m_time) : m_time;
                mix = blendEmotions(mix, key.emotion, key.intensity,
                                    key.fadeIn > 0.0f ? fade((end - key.time) / key.fadeIn) : 1.0f);
            }
            face->hold(std::move(mix));
            feeling->held = true;
        }
    }

    // ---- Stagings ----

    const std::vector<CutsceneStaging>* CutscenePlayer::stagingsOf(const std::string& name) const {
        for (const CutsceneSection::StagingTrack& track : current()->stagings)
            if (track.actor == name) return &track.keys;
        return nullptr;
    }

    void CutscenePlayer::meetActors(Registry& registry) {
        for (const CutsceneSection::StagingTrack& track : current()->stagings) {
            const auto same = [&](const Acting& acting) { return acting.actor == track.actor; };
            if (std::any_of(m_acting.begin(), m_acting.end(), same)) continue;
            Acting acting;
            acting.actor = track.actor;
            acting.entity = actor(track.actor);
            const bool there = registry.valid(acting.entity);
            const Staging* staging = there ? registry.tryGet<Staging>(acting.entity) : nullptr;
            const Transform* place = there ? registry.tryGet<Transform>(acting.entity) : nullptr;
            if (!staging || !place) continue;
            acting.start = {0.0f, *staging, *place};
            acting.base = acting.start;
            m_acting.push_back(std::move(acting));
        }
    }

    void CutscenePlayer::leaveStagings(Registry& registry) {
        for (const Acting& acting : m_acting)
            if (Staging* staging =
                    registry.valid(acting.entity) ? registry.tryGet<Staging>(acting.entity) : nullptr)
                staging->release();
        m_acting.clear();
    }

    std::optional<Transform> CutscenePlayer::placeAt(Registry& registry, const std::string& name,
                                                     float time) const {
        for (const Acting& acting : m_acting) {
            if (acting.actor != name || (!acting.planned && acting.from >= 0.0f)) continue;
            const Acting::State* state = &acting.base;
            for (const Acting::State& next : acting.done)
                if (next.time <= time) state = &next;
            Staging then = state->staging;
            then.hold(then.sinceOrder() + time - state->time);
            return then.transformAt(state->rest);
        }
        const Entity entity = actor(name);
        for (const CutsceneSection::TransformTrack& track : current()->transforms)
            for (const Initial& initial : m_initial)
                if (track.actor == name && initial.entity == entity)
                    return transformAt(track.keys, initial.place, time);
        const Transform* place = registry.valid(entity) ? registry.tryGet<Transform>(entity) : nullptr;
        return place ? std::optional<Transform>(*place) : std::nullopt;
    }

    bool CutscenePlayer::tell(Registry& registry, const CutsceneStaging& key, Staging& staging,
                              const Transform& at) const {
        using Act = CutsceneStaging::Act;
        static const StageSet kEmpty;
        const StageSet& stage = m_stage ? *m_stage : kEmpty;
        const StageMark* mark = key.to.empty() ? nullptr : stage.find(key.to);
        const std::optional<Transform> somebody =
            mark || key.to.empty() ? std::nullopt : placeAt(registry, key.to, key.time);
        if (!key.to.empty() && !mark && !somebody) {
            MGE_LOG_WARN("Narrative", "in the section \"", m_section, "\" of a cutscene, \"", key.to,
                         "\" isn't a mark or an actor");
            return false;
        }
        Staging::Walk how;
        how.gait = key.gait;
        how.seconds = key.seconds;
        const glm::vec3 point = key.position ? *key.position
                                : somebody   ? somebody->position
                                             : glm::vec3(0.0f);
        switch (key.act) {
        case Act::Walk:
            if (mark) return staging.walk(stage, at, key.to, how);
            if (somebody) how.shortOf = key.distance;
            return staging.walk(stage, at, point, key.facing, how);
        case Act::Turn:
            if (key.facing)
                staging.turn(at, *key.facing, key.seconds);
            else
                staging.turn(at, mark ? mark->position : point, key.seconds);
            return true;
        case Act::Stand: staging.stand(at); return true;
        case Act::Place: {
            StageMark here = mark ? *mark : StageMark{point, at.rotation, {}};
            if (key.facing) here.rotation = facing(*key.facing);
            staging.place(here);
            return true;
        }
        }
        return false;
    }

    // What each one does with each key, in the order of time: one can go to where another one is then
    void CutscenePlayer::planStagings(Registry& registry) {
        struct Due {
            Acting* acting;
            const CutsceneStaging* key;
        };
        std::vector<Due> due;
        for (Acting& acting : m_acting) {
            if (acting.planned) continue;
            acting.planned = true;
            acting.done.clear();
            acting.shown = -2;
            if (const std::vector<CutsceneStaging>* keys = stagingsOf(acting.actor))
                for (const CutsceneStaging& key : *keys)
                    if (key.time > acting.from) due.push_back({&acting, &key});
        }
        std::stable_sort(due.begin(), due.end(),
                         [](const Due& a, const Due& b) { return a.key->time < b.key->time; });
        for (const auto& [acting, key] : due) {
            const Acting::State& before = acting->done.empty() ? acting->base : acting->done.back();
            Acting::State state = before;
            state.staging.hold(state.staging.sinceOrder() + key->time - state.time);
            state.rest = state.staging.transformAt(before.rest);
            state.time = key->time;
            if (tell(registry, *key, state.staging, state.rest)) acting->done.push_back(std::move(state));
        }
    }

    void CutscenePlayer::moveStagings(Registry& registry) {
        for (Acting& acting : m_acting) {
            const bool there = registry.valid(acting.entity);
            Staging* staging = there ? registry.tryGet<Staging>(acting.entity) : nullptr;
            const Transform* place = there ? registry.tryGet<Transform>(acting.entity) : nullptr;
            if (!staging || !place) continue;
            if (m_time < acting.from) { // It went back
                acting.base = acting.start;
                acting.from = -1.0f;
                acting.planned = acting.held = false;
            }
            if (acting.held && !staging->held()) { // Somebody has told it to do something else
                acting.from = acting.last;
                acting.held = acting.planned = false;
            }
            const std::vector<CutsceneStaging>* keys = stagingsOf(acting.actor);
            const bool any = keys && std::any_of(keys->begin(), keys->end(), [&](const CutsceneStaging& key) {
                                 return key.time > acting.from && key.time <= m_time;
                             });
            if (acting.from >= 0.0f && !acting.held) {
                if (any) acting.base = {acting.last, *staging, *place};
                acting.held = any;
            } else {
                acting.held = true;
            }
        }
        planStagings(registry);
        for (Acting& acting : m_acting) {
            acting.last = m_time;
            const bool there = registry.valid(acting.entity);
            Staging* staging = there ? registry.tryGet<Staging>(acting.entity) : nullptr;
            Transform* place = there ? registry.tryGet<Transform>(acting.entity) : nullptr;
            if (!staging || !place) continue;
            if (!acting.held) {
                acting.planned = false; // From where it is by then
                continue;
            }
            int which = -1;
            for (std::size_t i = 0; i < acting.done.size() && acting.done[i].time <= m_time; ++i)
                which = int(i);
            const Acting::State& state = which < 0 ? acting.base : acting.done[std::size_t(which)];
            if (acting.shown != which) *staging = state.staging;
            acting.shown = which;
            staging->hold(state.staging.sinceOrder() + m_time - state.time);
            *place = staging->transformAt(state.rest);
            AnimationOverlay* overlay = registry.tryGet<AnimationOverlay>(acting.entity);
            staging->write(overlay ? *overlay : registry.add<AnimationOverlay>(acting.entity));
            if (!m_waiting) continue;
            staging->release(); // It goes on by itself, or the dialogue moves it
            acting.from = m_time;
            acting.held = acting.planned = false;
        }
    }

    // ---- Looks ----

    const std::vector<CutsceneLook>* CutscenePlayer::looksOf(const std::string& name) const {
        for (const CutsceneSection::LookTrack& track : current()->looks)
            if (track.actor == name) return &track.keys;
        return nullptr;
    }

    float CutscenePlayer::lastDialogue() const {
        const std::vector<CutsceneCue>& cues = current()->cues;
        for (std::size_t i = std::min(m_nextCue, cues.size()); i > 0; --i)
            if (cues[i - 1].type == CutsceneCue::Type::Dialogue && cues[i - 1].hold) return cues[i - 1].time;
        return -1.0f;
    }

    Gaze CutscenePlayer::gazeOf(Registry& registry, Entity entity, const CutsceneLook& look) const {
        if (look.none()) return {};
        AttentionTarget target;
        target.weight = look.weight;
        target.point = look.position;
        if (!look.target.empty() && look.target != "none") {
            target.entity = actor(look.target);
            if (target.entity.isNull()) {
                if (look.target != "camera") return {};
                target.point = m_view.position + m_view.rotation * look.position.value_or(glm::vec3(0.0f));
            }
        }
        Gaze gaze = gazeAt(registry, entity, target);
        const Attention& attention = registry.get<Attention>(entity);
        gaze.degrees = glm::clamp(gaze.degrees, -attention.reach, attention.reach); // As far as it goes
        return gaze;
    }

    void CutscenePlayer::moveLooks(Registry& registry) {
        for (const CutsceneSection::LookTrack& track : current()->looks) {
            const auto same = [&](const Looking& looking) { return looking.actor == track.actor; };
            if (std::none_of(m_looks.begin(), m_looks.end(), same)) {
                m_looks.emplace_back();
                m_looks.back().actor = track.actor;
            }
        }
        const float since = lastDialogue(); // It has moved the looks itself
        for (Looking& looking : m_looks) {
            looking.entity = actor(looking.actor);
            Attention* attention =
                registry.valid(looking.entity) ? registry.tryGet<Attention>(looking.entity) : nullptr;
            if (!attention) continue;
            const std::vector<CutsceneLook>* keys = looksOf(looking.actor);
            const auto counts = [&](const CutsceneLook& key) {
                return key.time > since && key.time <= m_time;
            };
            const bool any = keys && std::any_of(keys->begin(), keys->end(), counts);
            if (!any && since >= 0.0f) {
                if (looking.held) attention->release();
                looking.held = false;
                looking.known.reset();
            }
            if (!any && !looking.held) {
                looking.head = attention->headGaze();
                looking.eyes = attention->eyesGaze();
                continue;
            }
            Gaze head = looking.head, eyes = looking.eyes;
            if (looking.known) head = eyes = gazeOf(registry, looking.entity, *looking.known);
            const float sooner =
                std::clamp(attention->eyesSeconds / std::max(attention->headSeconds, 1e-3f), 0.0f, 1.0f);
            for (std::size_t i = 0; any && i < keys->size(); ++i) {
                const CutsceneLook& key = (*keys)[i];
                if (!counts(key)) continue;
                const float end = i + 1 < keys->size() ? std::min((*keys)[i + 1].time, m_time) : m_time;
                const Gaze to = gazeOf(registry, looking.entity, key);
                const auto way = [&](float seconds) {
                    return seconds > 0.0f ? fade((end - key.time) / seconds) : 1.0f;
                };
                head = mixGaze(head, to, way(key.fadeIn));
                eyes = mixGaze(eyes, to, way(key.fadeIn * sooner));
            }
            attention->hold(head, eyes);
            looking.held = true;
        }
    }

    void CutscenePlayer::looksGoOn(Registry& registry) {
        const float since = lastDialogue();
        for (Looking& looking : m_looks) {
            const Attention* attention =
                registry.valid(looking.entity) ? registry.tryGet<Attention>(looking.entity) : nullptr;
            if (!attention || !looking.held) continue;
            looking.head = attention->headGaze();
            looking.eyes = attention->eyesGaze();
            const CutsceneLook* last = nullptr;
            if (const std::vector<CutsceneLook>* keys = looksOf(looking.actor))
                for (const CutsceneLook& key : *keys)
                    if (key.time > since && key.time <= m_time) last = &key;
            if (!last) continue; // What there was goes on
            if (m_time >= last->time + last->fadeIn)
                looking.known = *last; // It follows what moves
            else
                looking.known.reset();
        }
    }

    void addCutsceneSystem(World& world) {
        world.addSystem(SystemPhase::Update, "cutscenes", [](World& w, float dt) {
            w.registry().each<CutscenePlayer>(
                [&](Entity, CutscenePlayer& player) { player.update(w.registry(), dt); });
        });
    }

} // namespace mge::narrative
