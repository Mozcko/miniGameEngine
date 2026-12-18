#include <mge/core/anim/Animator.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/World.h>

#include <algorithm>
#include <cmath>

namespace mge {

    namespace {
        // Absolute times (seconds since the state started) in [from, to) where a marker at `mark` (clip
        // seconds) is crossed. One-shot states also include the end of the clip when they reach it.
        template <typename Fn>
        void forEachCrossing(const AnimatorState& state, float mark, float from, float to, Fn&& fn) {
            const float d = state.duration;
            if (d <= 0.0f || to <= from) return;
            if (!state.loop) {
                if (mark >= from && (mark < to || (to >= d && mark <= d))) fn(mark);
                return;
            }
            if (mark < 0.0f || mark >= d) return;
            for (float k = std::floor(from / d); k * d + mark < to; k += 1.0f) {
                const float t = k * d + mark;
                if (t >= from) fn(t);
            }
        }
    } // namespace

    int AnimatorLayer::addState(AnimatorState state) {
        states.push_back(std::move(state));
        return static_cast<int>(states.size()) - 1;
    }

    AnimatorTransition& AnimatorLayer::addTransition(int from, int to, float duration) {
        AnimatorTransition t;
        t.from = from;
        t.to = to;
        t.duration = duration;
        transitions.push_back(std::move(t));
        return transitions.back();
    }

    int AnimatorLayer::findState(std::string_view stateName) const {
        for (std::size_t i = 0; i < states.size(); ++i)
            if (states[i].name == stateName) return static_cast<int>(i);
        return -1;
    }

    void AnimatorController::addParameter(std::string name, AnimatorParameterType type) {
        parameters.push_back({std::move(name), type});
    }

    int AnimatorController::addLayer(std::string name) {
        AnimatorLayer layer;
        layer.name = std::move(name);
        layers.push_back(std::move(layer));
        return static_cast<int>(layers.size()) - 1;
    }

    int blendSpaceSamples(const BlendSpace1D& space, float value, BlendSpaceSample out[2]) {
        if (space.points.empty()) return 0;
        // Nearest point at or below the value and nearest above it (independent of the points' order)
        const std::pair<float, int>* below = nullptr;
        const std::pair<float, int>* above = nullptr;
        const std::pair<float, int>* lowest = &space.points.front();
        const std::pair<float, int>* highest = &space.points.front();
        for (const auto& point : space.points) {
            if (point.first < lowest->first) lowest = &point;
            if (point.first > highest->first) highest = &point;
            if (point.first <= value && (!below || point.first > below->first)) below = &point;
            if (point.first > value && (!above || point.first < above->first)) above = &point;
        }
        if (!below) below = lowest; // Under the range: clamp
        if (!above || below->first == value || below == highest) {
            out[0] = {below->second, 1.0f}; // Exact point or above the range
            return 1;
        }
        if (value <= below->first) { // Under the range
            out[0] = {lowest->second, 1.0f};
            return 1;
        }
        const float t = (value - below->first) / (above->first - below->first);
        out[0] = {below->second, 1.0f - t};
        out[1] = {above->second, t};
        return 2;
    }

    float animatorNormalizedTime(const AnimatorState& state, float time) {
        if (state.duration <= 0.0f) return 1.0f;
        const float n = time / state.duration;
        return state.loop ? n - std::floor(n) : std::min(n, 1.0f);
    }

    Animator::Animator(std::shared_ptr<const AnimatorController> controller)
        : m_controller(std::move(controller)) {
        if (!m_controller) return;
        m_values.assign(m_controller->parameters.size(), 0.0f);
        m_layers.resize(m_controller->layers.size());
        for (std::size_t i = 0; i < m_layers.size(); ++i) {
            const AnimatorLayer& layer = m_controller->layers[i];
            if (layer.states.empty()) continue;
            m_layers[i].state = std::clamp(layer.defaultState, 0, static_cast<int>(layer.states.size()) - 1);
        }
    }

    int Animator::parameterIndex(std::string_view name) const {
        if (!m_controller) return -1;
        for (std::size_t i = 0; i < m_controller->parameters.size(); ++i)
            if (m_controller->parameters[i].name == name) return static_cast<int>(i);
        return -1;
    }

    void Animator::setFloat(std::string_view name, float value) {
        const int i = parameterIndex(name);
        if (i < 0) {
            MGE_LOG_WARN("Animation", "Animator: unknown parameter '", name, "'");
            return;
        }
        m_values[std::size_t(i)] = value;
    }

    void Animator::setBool(std::string_view name, bool value) {
        setFloat(name, value ? 1.0f : 0.0f);
    }
    void Animator::setTrigger(std::string_view name) {
        setFloat(name, 1.0f);
    }
    void Animator::resetTrigger(std::string_view name) {
        setFloat(name, 0.0f);
    }

    float Animator::getFloat(std::string_view name) const {
        const int i = parameterIndex(name);
        return i < 0 ? 0.0f : m_values[std::size_t(i)];
    }

    bool Animator::getBool(std::string_view name) const {
        return getFloat(name) != 0.0f;
    }

    bool Animator::fired(std::string_view name) const {
        return std::any_of(m_events.begin(), m_events.end(),
                           [&](const AnimationEvent& e) { return e.name == name; });
    }

    const AnimatorState& Animator::currentStateDesc(int layer) const {
        const AnimatorLayer& l = m_controller->layers[std::size_t(layer)];
        return l.states[std::size_t(m_layers[std::size_t(layer)].state)];
    }

    float Animator::normalizedTime(int layer) const {
        const AnimatorLayerState& s = m_layers[std::size_t(layer)];
        if (s.state < 0) return 0.0f;
        return animatorNormalizedTime(currentStateDesc(layer), s.time);
    }

    bool Animator::finished(int layer) const {
        const AnimatorLayerState& s = m_layers[std::size_t(layer)];
        if (s.state < 0) return false;
        const AnimatorState& state = currentStateDesc(layer);
        return !state.loop && s.time >= state.duration;
    }

    void Animator::play(int layer, int state) {
        if (!m_controller || layer < 0 || layer >= layerCount()) return;
        const AnimatorLayer& l = m_controller->layers[std::size_t(layer)];
        if (state < 0 || state >= static_cast<int>(l.states.size())) return;
        m_layers[std::size_t(layer)] = AnimatorLayerState{};
        m_layers[std::size_t(layer)].state = state;
    }

    bool Animator::conditionsHold(const AnimatorTransition& t) const {
        for (const AnimatorCondition& c : t.conditions) {
            const int i = parameterIndex(c.parameter);
            const float v = i < 0 ? 0.0f : m_values[std::size_t(i)];
            switch (c.op) {
            case AnimatorConditionOp::Greater:
                if (!(v > c.threshold)) return false;
                break;
            case AnimatorConditionOp::Less:
                if (!(v < c.threshold)) return false;
                break;
            case AnimatorConditionOp::IsTrue:
                if (v == 0.0f) return false;
                break;
            case AnimatorConditionOp::IsFalse:
                if (v != 0.0f) return false;
                break;
            }
        }
        return true;
    }

    void Animator::consumeTriggers(const AnimatorTransition& t) {
        for (const AnimatorCondition& c : t.conditions) {
            const int i = parameterIndex(c.parameter);
            if (i >= 0 && m_controller->parameters[std::size_t(i)].type == AnimatorParameterType::Trigger)
                m_values[std::size_t(i)] = 0.0f;
        }
    }

    void Animator::advance(int layer, int state, float& time, float dt) {
        const AnimatorState& desc = m_controller->layers[std::size_t(layer)].states[std::size_t(state)];
        const float from = time;
        float to = from + dt * std::max(desc.speed, 0.0f);
        if (!desc.loop) to = std::min(to, desc.duration);
        // Markers in time order (stable for equal times: declaration order)
        std::vector<std::pair<float, std::size_t>> crossed;
        for (std::size_t m = 0; m < desc.events.size(); ++m)
            forEachCrossing(desc, desc.events[m].time, from, to,
                            [&](float t) { crossed.emplace_back(t, m); });
        std::stable_sort(crossed.begin(), crossed.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [t, m] : crossed) m_events.push_back({layer, state, desc.events[m].name});
        time = to;
    }

    void Animator::update(float dt) {
        m_events.clear();
        if (!m_controller || dt < 0.0f) return;
        for (int li = 0; li < layerCount(); ++li) {
            AnimatorLayerState& s = m_layers[std::size_t(li)];
            const AnimatorLayer& layer = m_controller->layers[std::size_t(li)];
            if (s.state < 0) continue;

            // 1. Play: the fading-out state keeps running (its events still count) until the fade ends
            if (s.inTransition()) {
                advance(li, s.previousState, s.previousTime, dt);
                s.fade += dt;
            }
            const float before = s.time;
            advance(li, s.state, s.time, dt);
            if (s.inTransition() && s.fade >= s.fadeDuration) {
                s.previousState = -1;
                s.previousTime = 0.0f;
                s.fade = s.fadeDuration = 0.0f;
            }
            if (s.inTransition()) continue; // No new transition while crossfading

            // 2. Transitions (at most one per step)
            const AnimatorState& current = layer.states[std::size_t(s.state)];
            for (const AnimatorTransition& t : layer.transitions) {
                if (t.to < 0 || t.to >= static_cast<int>(layer.states.size())) continue;
                if (t.from >= 0 ? t.from != s.state : t.to == s.state) continue;
                if (t.exitTime >= 0.0f) {
                    bool reached = false;
                    if (current.loop) {
                        forEachCrossing(current, t.exitTime * current.duration, before, s.time,
                                        [&](float) { reached = true; });
                    } else {
                        reached = s.time >= t.exitTime * current.duration;
                    }
                    if (!reached) continue;
                }
                if (!conditionsHold(t)) continue;
                consumeTriggers(t);
                if (t.duration > 0.0f) {
                    s.previousState = s.state;
                    s.previousTime = s.time;
                    s.fadeDuration = t.duration;
                } else {
                    s.previousState = -1;
                    s.previousTime = 0.0f;
                    s.fadeDuration = 0.0f;
                }
                s.fade = 0.0f;
                s.state = t.to;
                s.time = 0.0f;
                break;
            }
        }
    }

    void addAnimatorSystem(World& world) {
        world.addSystem(SystemPhase::Fixed, "AnimatorSystem", [](World& w, float dt) {
            w.registry().each<Animator>([dt](Entity /*e*/, Animator& animator) { animator.update(dt); });
        });
    }

} // namespace mge
