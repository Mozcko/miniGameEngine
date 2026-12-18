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
        if (!state.blendSpace2D.empty() && state.blendSpace2D.triangles.empty())
            state.blendSpace2D.triangulate();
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

    namespace {
        struct P2 {
            double x, y;
        };

        double cross(const P2& o, const P2& a, const P2& b) {
            return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
        }

        // Is d strictly inside the circumcircle of the counter-clockwise triangle (a, b, c)?
        bool inCircumcircle(const P2& a, const P2& b, const P2& c, const P2& d) {
            const double ax = a.x - d.x, ay = a.y - d.y;
            const double bx = b.x - d.x, by = b.y - d.y;
            const double cx = c.x - d.x, cy = c.y - d.y;
            const double det = (ax * ax + ay * ay) * (bx * cy - cx * by) -
                               (bx * bx + by * by) * (ax * cy - cx * ay) +
                               (cx * cx + cy * cy) * (ax * by - bx * ay);
            return det > 1e-12;
        }
    } // namespace

    void BlendSpace2D::triangulate() {
        triangles.clear();
        const int n = static_cast<int>(points.size());
        if (n < 3) return;
        std::vector<P2> p;
        p.reserve(static_cast<std::size_t>(n) + 3);
        double minX = points[0].x, maxX = minX, minY = points[0].y, maxY = minY;
        for (const Point& point : points) {
            p.push_back({point.x, point.y});
            minX = std::min(minX, double(point.x));
            maxX = std::max(maxX, double(point.x));
            minY = std::min(minY, double(point.y));
            maxY = std::max(maxY, double(point.y));
        }
        const double extent = std::max({maxX - minX, maxY - minY, 1e-6});
        // Collinear (or coincident) points: no triangles, the sampler falls back to 1D
        bool collinear = true;
        for (int i = 2; i < n && collinear; ++i)
            for (int j = 1; j < i && collinear; ++j)
                if (std::abs(cross(p[0], p[std::size_t(j)], p[std::size_t(i)])) > 1e-9 * extent * extent)
                    collinear = false;
        if (collinear) return;

        // Bowyer-Watson from a super triangle enclosing every point
        const double cx = (minX + maxX) / 2.0, cy = (minY + maxY) / 2.0, r = extent * 20.0;
        p.push_back({cx - r, cy - r});
        p.push_back({cx + r, cy - r});
        p.push_back({cx, cy + r});
        std::vector<std::array<int, 3>> mesh = {{n, n + 1, n + 2}};
        for (int i = 0; i < n; ++i) {
            std::vector<std::array<int, 3>> bad, keep;
            for (const auto& t : mesh)
                (inCircumcircle(p[std::size_t(t[0])], p[std::size_t(t[1])], p[std::size_t(t[2])],
                                p[std::size_t(i)])
                     ? bad
                     : keep)
                    .push_back(t);
            // Boundary of the cavity: edges of bad triangles not shared with another bad triangle
            std::vector<std::array<int, 2>> boundary;
            for (std::size_t a = 0; a < bad.size(); ++a)
                for (int e = 0; e < 3; ++e) {
                    const int u = bad[a][std::size_t(e)], v = bad[a][std::size_t((e + 1) % 3)];
                    bool shared = false;
                    for (std::size_t b = 0; b < bad.size() && !shared; ++b) {
                        if (a == b) continue;
                        for (int f = 0; f < 3; ++f) {
                            const int x = bad[b][std::size_t(f)], y = bad[b][std::size_t((f + 1) % 3)];
                            if ((x == u && y == v) || (x == v && y == u)) shared = true;
                        }
                    }
                    if (!shared) boundary.push_back({u, v});
                }
            for (const auto& edge : boundary) {
                std::array<int, 3> t = {edge[0], edge[1], i};
                if (cross(p[std::size_t(t[0])], p[std::size_t(t[1])], p[std::size_t(t[2])]) < 0.0)
                    std::swap(t[0], t[1]);
                keep.push_back(t);
            }
            mesh = std::move(keep);
        }
        for (const auto& t : mesh)
            if (t[0] < n && t[1] < n && t[2] < n &&
                std::abs(cross(p[std::size_t(t[0])], p[std::size_t(t[1])], p[std::size_t(t[2])])) > 1e-12)
                triangles.push_back(t);
    }

    int blendSpaceSamples(const BlendSpace2D& space, float x, float y, BlendSpaceSample out[3]) {
        const std::size_t n = space.points.size();
        if (n == 0) return 0;
        if (n == 1) {
            out[0] = {space.points[0].clip, 1.0f};
            return 1;
        }
        auto pt = [&space](int i) {
            return P2{space.points[std::size_t(i)].x, space.points[std::size_t(i)].y};
        };
        const P2 q{x, y};
        if (space.triangles.empty()) {
            // Collinear: 1D blend along the line through the two farthest-apart points
            int a = 0, b = 1;
            double best = -1.0;
            for (int i = 0; i < int(n); ++i)
                for (int j = i + 1; j < int(n); ++j) {
                    const double dx = pt(j).x - pt(i).x, dy = pt(j).y - pt(i).y;
                    if (dx * dx + dy * dy > best) {
                        best = dx * dx + dy * dy;
                        a = i;
                        b = j;
                    }
                }
            const double dx = pt(b).x - pt(a).x, dy = pt(b).y - pt(a).y;
            const double length2 = std::max(dx * dx + dy * dy, 1e-12);
            BlendSpace1D line;
            for (int i = 0; i < int(n); ++i)
                line.points.emplace_back(
                    float(((pt(i).x - pt(a).x) * dx + (pt(i).y - pt(a).y) * dy) / length2),
                    space.points[std::size_t(i)].clip);
            return blendSpaceSamples(line, float(((q.x - pt(a).x) * dx + (q.y - pt(a).y) * dy) / length2),
                                     out);
        }

        // Inside a triangle: barycentric weights
        for (const auto& t : space.triangles) {
            const P2 a = pt(t[0]), b = pt(t[1]), c = pt(t[2]);
            const double area = cross(a, b, c);
            if (std::abs(area) < 1e-12) continue;
            const double wa = cross(q, b, c) / area, wb = cross(a, q, c) / area, wc = 1.0 - wa - wb;
            const double eps = -1e-6;
            if (wa >= eps && wb >= eps && wc >= eps) {
                int count = 0;
                const double weights[3] = {wa, wb, wc};
                double total = 0.0;
                for (int k = 0; k < 3; ++k) total += std::max(weights[k], 0.0);
                for (int k = 0; k < 3; ++k) {
                    const float w = float(std::max(weights[k], 0.0) / total);
                    if (w > 0.0f) out[count++] = {space.points[std::size_t(t[std::size_t(k)])].clip, w};
                }
                return count;
            }
        }

        // Outside the hull: the nearest point on any triangle edge (the nearest is on the hull)
        double bestDistance = 1e300, bestT = 0.0;
        int bestA = 0, bestB = 0;
        for (const auto& t : space.triangles)
            for (int e = 0; e < 3; ++e) {
                const int ia = t[std::size_t(e)], ib = t[std::size_t((e + 1) % 3)];
                const P2 a = pt(ia), b = pt(ib);
                const double dx = b.x - a.x, dy = b.y - a.y;
                const double length2 = dx * dx + dy * dy;
                const double s = length2 > 0.0
                                     ? std::clamp(((q.x - a.x) * dx + (q.y - a.y) * dy) / length2, 0.0, 1.0)
                                     : 0.0;
                const double px = a.x + s * dx - q.x, py = a.y + s * dy - q.y;
                const double distance = px * px + py * py;
                if (distance < bestDistance) {
                    bestDistance = distance;
                    bestT = s;
                    bestA = ia;
                    bestB = ib;
                }
            }
        if (bestT <= 0.0 || bestT >= 1.0) {
            out[0] = {space.points[std::size_t(bestT <= 0.0 ? bestA : bestB)].clip, 1.0f};
            return 1;
        }
        out[0] = {space.points[std::size_t(bestA)].clip, float(1.0 - bestT)};
        out[1] = {space.points[std::size_t(bestB)].clip, float(bestT)};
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
