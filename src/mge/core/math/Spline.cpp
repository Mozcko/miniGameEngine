#include <mge/core/math/Spline.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace mge {

    namespace {
        constexpr std::size_t kSteps = 32; // Of each segment, to measure it

        // Barry and Goldman's way to a Catmull-Rom curve between p[1] and p[2], with the square root of the
        // distance between points for its knots
        glm::vec3 curve(const glm::vec3 (&p)[4], float t) {
            float knots[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            for (int i = 1; i < 4; ++i)
                knots[i] = knots[i - 1] + std::max(std::sqrt(glm::distance(p[i], p[i - 1])), 1e-4f);
            const float at = knots[1] + (knots[2] - knots[1]) * t;
            const auto way = [&](const glm::vec3& a, const glm::vec3& b, int from, int to) {
                return a + (b - a) * ((at - knots[from]) / (knots[to] - knots[from]));
            };
            const glm::vec3 a = way(p[0], p[1], 0, 1);
            const glm::vec3 b = way(p[1], p[2], 1, 2);
            const glm::vec3 c = way(p[2], p[3], 2, 3);
            return way(way(a, b, 0, 2), way(b, c, 1, 3), 1, 2);
        }
    } // namespace

    Spline::Spline(const std::vector<glm::vec3>& points, bool closed) : m_closed(closed) {
        for (const glm::vec3& point : points)
            if (m_points.empty() || glm::distance(point, m_points.back()) > 1e-5f) m_points.push_back(point);
        if (m_closed && m_points.size() > 1 && glm::distance(m_points.front(), m_points.back()) <= 1e-5f)
            m_points.pop_back();
        if (m_points.size() < 3) m_closed = false;
        if (m_points.size() < 2) return;
        m_samples.reserve(segments() * kSteps + 1);
        m_samples.push_back(0.0f);
        glm::vec3 before = m_points.front();
        for (std::size_t segment = 0; segment < segments(); ++segment) {
            for (std::size_t step = 1; step <= kSteps; ++step) {
                const glm::vec3 now = pointAt({segment, float(step) / float(kSteps)});
                m_samples.push_back(m_samples.back() + glm::distance(before, now));
                before = now;
            }
        }
    }

    std::size_t Spline::segments() const {
        if (m_points.size() < 2) return 0;
        return m_closed ? m_points.size() : m_points.size() - 1;
    }

    void Spline::corners(std::size_t segment, glm::vec3 (&p)[4]) const {
        const std::size_t count = m_points.size();
        const std::size_t next = (segment + 1) % count;
        p[1] = m_points[segment];
        p[2] = m_points[next];
        // At the ends, as if it went straight on
        p[0] = m_closed || segment > 0 ? m_points[(segment + count - 1) % count] : 2.0f * p[1] - p[2];
        p[3] = m_closed || next + 1 < count ? m_points[(next + 1) % count] : 2.0f * p[2] - p[1];
    }

    glm::vec3 Spline::pointAt(const Place& place) const {
        glm::vec3 p[4];
        corners(place.segment, p);
        return curve(p, place.t);
    }

    Spline::Place Spline::place(float distance) const {
        const float whole = length();
        if (m_closed) {
            distance = std::fmod(distance, whole);
            if (distance < 0.0f) distance += whole;
        }
        distance = std::clamp(distance, 0.0f, whole);
        const auto after = std::upper_bound(m_samples.begin(), m_samples.end(), distance);
        const std::size_t sample =
            std::clamp<std::size_t>(std::size_t(after - m_samples.begin()), 1, m_samples.size() - 1) - 1;
        const float step = m_samples[sample + 1] - m_samples[sample];
        const float part = step > 0.0f ? (distance - m_samples[sample]) / step : 0.0f;
        return {sample / kSteps, (float(sample % kSteps) + part) / float(kSteps)};
    }

    glm::vec3 Spline::at(float distance) const {
        if (m_points.size() < 2) return m_points.empty() ? glm::vec3(0.0f) : m_points.front();
        return pointAt(place(distance));
    }

    glm::vec3 Spline::direction(float distance) const {
        if (m_points.size() < 2) return glm::vec3(0.0f);
        const float step = length() * 1e-3f;
        if (!m_closed) distance = std::clamp(distance, step, length() - step);
        const glm::vec3 way = at(distance + step) - at(distance - step);
        const float size = glm::length(way);
        return size > 0.0f ? way / size : glm::vec3(0.0f);
    }

    float Spline::nearest(const glm::vec3& point) const {
        float best = 0.0f;
        if (m_samples.empty()) return best;
        const auto gap = [&](float distance) { return glm::distance(at(distance), point); };
        float least = gap(0.0f);
        for (const float distance : m_samples)
            if (const float now = gap(distance); now < least) {
                least = now;
                best = distance;
            }
        // Between the samples beside it
        for (float step = length() / float(m_samples.size()); step > length() * 1e-5f; step *= 0.5f)
            for (const float distance : {best - step, best + step})
                if (const float now = gap(distance); now < least) {
                    least = now;
                    best = distance;
                }
        if (!m_closed) return std::clamp(best, 0.0f, length());
        best = std::fmod(best, length());
        return best < 0.0f ? best + length() : best;
    }

} // namespace mge
