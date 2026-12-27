#pragma once

#include <vector>

#include <glm/glm.hpp>

namespace mge {

    // A smooth way through points, for cameras, trains or patrols (#547). It goes through all of them,
    // without loops or corners between close ones (centripetal Catmull-Rom), and is measured in metres, so
    // whatever goes along it has the speed that it wants:
    //
    //     const Spline rail({{0, 2, 0}, {4, 2, -1}, {8, 3, -6}});
    //     position = rail.at(speed * seconds);
    //     forward = rail.direction(speed * seconds);
    class Spline {
    public:
        Spline() = default;
        // Points that are at the same place as the one before don't count. closed: back to the first one
        explicit Spline(const std::vector<glm::vec3>& points, bool closed = false);

        bool empty() const { return m_points.empty(); }
        bool closed() const { return m_closed; }
        float length() const { return m_samples.empty() ? 0.0f : m_samples.back(); }
        const std::vector<glm::vec3>& points() const { return m_points; }

        // `distance` from the start: beyond the ends, the ends; if it's closed, round and round
        glm::vec3 at(float distance) const;
        glm::vec3 direction(float distance) const;   // Of length 1; {0, 0, 0} if it has fewer than two points
        float nearest(const glm::vec3& point) const; // The distance of its place closest to a point

    private:
        struct Place {
            std::size_t segment = 0;
            float t = 0.0f;
        };
        std::size_t segments() const;
        Place place(float distance) const;
        void corners(std::size_t segment, glm::vec3 (&p)[4]) const;
        glm::vec3 pointAt(const Place& place) const;

        std::vector<glm::vec3> m_points;
        std::vector<float> m_samples; // How far each step of each segment is
        bool m_closed = false;
    };

} // namespace mge
