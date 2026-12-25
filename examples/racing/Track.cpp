#include <examples/racing/Track.h>

#include <mge/procgen/Noise.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace racing {

    namespace {

        constexpr float kMaxBank = 0.12f; // Radians

        // The circuit: x, height, z
        constexpr std::array<glm::vec3, 14> kCorners = {{
            {105.0f, 2.0f, 30.0f},
            {105.0f, 2.0f, -30.0f},
            {95.0f, 4.0f, -85.0f},
            {50.0f, 8.0f, -110.0f},
            {10.0f, 10.0f, -80.0f},
            {-20.0f, 7.0f, -45.0f},
            {-60.0f, 5.0f, -70.0f},
            {-105.0f, 8.0f, -60.0f},
            {-115.0f, 12.0f, -10.0f},
            {-80.0f, 9.0f, 25.0f},
            {-85.0f, 4.0f, 75.0f},
            {-35.0f, 2.0f, 100.0f},
            {15.0f, 4.0f, 70.0f},
            {65.0f, 3.0f, 100.0f},
        }};

        glm::vec3 spline(std::size_t corner, float t) {
            const auto at = [&](std::size_t i) { return kCorners[(corner + i) % kCorners.size()]; };
            const glm::vec3 a = at(kCorners.size() - 1);
            const glm::vec3 b = at(0);
            const glm::vec3 c = at(1);
            const glm::vec3 d = at(2);
            return 0.5f * (2.0f * b + (c - a) * t + (2.0f * a - 5.0f * b + 4.0f * c - d) * t * t +
                           (3.0f * b - a - 3.0f * c + d) * t * t * t);
        }

        const mge::Noise& hills() {
            static const mge::Noise kNoise(511);
            return kNoise;
        }

    } // namespace

    Track::Track() {
        // Finely along the curve first, then at even distances
        std::vector<glm::vec3> fine;
        constexpr int kPieces = 200;
        for (std::size_t corner = 0; corner < kCorners.size(); ++corner) {
            for (int i = 0; i < kPieces; ++i) fine.push_back(spline(corner, float(i) / float(kPieces)));
        }
        fine.push_back(fine.front());
        for (std::size_t i = 1; i < fine.size(); ++i) m_length += glm::distance(fine[i - 1], fine[i]);

        const auto count = static_cast<std::size_t>(m_length / kStep);
        m_step = m_length / static_cast<float>(count);
        float passed = 0.0f;
        std::size_t next = 1;
        for (std::size_t i = 0; i < count; ++i) {
            const float wanted = m_step * static_cast<float>(i);
            float piece = glm::distance(fine[next - 1], fine[next]);
            while (passed + piece < wanted && next + 1 < fine.size()) {
                passed += piece;
                ++next;
                piece = glm::distance(fine[next - 1], fine[next]);
            }
            RoadPoint point;
            point.position = glm::mix(fine[next - 1], fine[next], (wanted - passed) / piece);
            m_points.push_back(point);
        }

        for (std::size_t i = 0; i < count; ++i) {
            const auto index = static_cast<long>(i);
            const glm::vec3 before = m_points[i].position - point(index - 1).position;
            const glm::vec3 after = point(index + 1).position - m_points[i].position;
            m_points[i].forward = glm::normalize(before + after);
            const float turn =
                std::atan2(before.x * after.z - before.z * after.x, before.x * after.x + before.z * after.z);
            m_points[i].curvature = turn / m_step;
        }
        for (std::size_t i = 0; i < count; ++i) {
            // The bank changes little by little
            float curvature = 0.0f;
            constexpr long kAround = 6;
            for (long k = -kAround; k <= kAround; ++k) {
                curvature += point(static_cast<long>(i) + k).curvature / float(2 * kAround + 1);
            }
            const float bank = std::clamp(curvature * 5.0f, -kMaxBank, kMaxBank);
            RoadPoint& road = m_points[i];
            const glm::vec3 level = glm::normalize(glm::cross(road.forward, glm::vec3(0.0f, 1.0f, 0.0f)));
            const glm::vec3 up = glm::cross(level, road.forward);
            road.right = std::cos(bank) * level - std::sin(bank) * up;
            road.up = glm::cross(road.right, road.forward);
        }
    }

    const RoadPoint& Track::point(long index) const {
        const auto count = static_cast<long>(m_points.size());
        return m_points[static_cast<std::size_t>(((index % count) + count) % count)];
    }

    float Track::wrap(float distance) const {
        const float wrapped = distance - m_length * std::floor(distance / m_length);
        return wrapped < m_length ? wrapped : 0.0f;
    }

    RoadPoint Track::at(float distance) const {
        const float steps = wrap(distance) / m_step;
        const auto index = static_cast<long>(steps);
        const float t = steps - static_cast<float>(index);
        const RoadPoint& a = point(index);
        const RoadPoint& b = point(index + 1);
        RoadPoint result;
        result.position = glm::mix(a.position, b.position, t);
        result.forward = glm::normalize(glm::mix(a.forward, b.forward, t));
        result.right = glm::normalize(glm::mix(a.right, b.right, t));
        result.up = glm::normalize(glm::mix(a.up, b.up, t));
        result.curvature = glm::mix(a.curvature, b.curvature, t);
        return result;
    }

    float Track::nearest(const glm::vec3& position) const {
        return nearest(position, 0.0f, m_length * 0.5f);
    }

    float Track::nearest(const glm::vec3& position, float around, float reach) const {
        const auto middle = static_cast<long>(std::lround(wrap(around) / m_step));
        const long most = std::min(static_cast<long>(std::ceil(reach / m_step)),
                                   static_cast<long>(m_points.size() / 2 + 1));
        long best = middle;
        float least = std::numeric_limits<float>::max();
        for (long i = middle - most; i <= middle + most; ++i) {
            const glm::vec3 away = position - point(i).position;
            const float distance = glm::dot(away, away);
            if (distance < least) {
                least = distance;
                best = i;
            }
        }
        const RoadPoint& road = point(best);
        const float along = glm::dot(position - road.position, road.forward);
        return wrap(m_step * static_cast<float>(best) + std::clamp(along, -m_step, m_step));
    }

    float Track::offset(const glm::vec3& position, float distance) const {
        const RoadPoint road = at(distance);
        return glm::dot(position - road.position, road.right);
    }

    float Track::groundHeight(float x, float z) const {
        // The nearest point as seen from above
        const RoadPoint* road = &m_points.front();
        float least = std::numeric_limits<float>::max();
        for (const RoadPoint& candidate : m_points) {
            const float dx = candidate.position.x - x;
            const float dz = candidate.position.z - z;
            if (dx * dx + dz * dz < least) {
                least = dx * dx + dz * dz;
                road = &candidate;
            }
        }
        const float away = std::sqrt(least);
        const glm::vec2 right = glm::normalize(glm::vec2(road->right.x, road->right.z));
        const float side = glm::dot(glm::vec2(x - road->position.x, z - road->position.z), right);
        // Under the road it goes along with it, 0.8 below; the shoulders of the road go down into it
        const float bank = road->right.y * std::clamp(side, -kHalfWidth - 4.0f, kHalfWidth + 4.0f);
        const float beside = road->position.y + bank - 0.8f;
        mge::FractalSettings fractal;
        fractal.octaves = 4;
        const float hill =
            6.0f + 11.0f * hills().fbm(mge::NoiseType::Simplex, x * 0.011f, z * 0.011f, fractal);
        return glm::mix(beside, hill, glm::smoothstep(kHalfWidth + 8.0f, kHalfWidth + 40.0f, away));
    }

    mge::MeshData Track::roadMesh() const {
        const glm::vec4 grass(0.36f, 0.52f, 0.25f, 1.0f);
        const glm::vec4 asphalt(0.27f, 0.28f, 0.31f, 1.0f);
        const glm::vec4 white(0.9f, 0.9f, 0.9f, 1.0f);
        const glm::vec4 red(0.8f, 0.18f, 0.15f, 1.0f);
        constexpr float kEdge = kHalfWidth + kCurb;
        struct Edge {
            float side;
            float height;
        };
        constexpr std::array<Edge, 10> kProfile = {{{-kEdge - 4.0f, -1.4f},
                                                    {-kEdge, 0.0f},
                                                    {-kHalfWidth, 0.0f},
                                                    {-kHalfWidth + 0.25f, 0.0f},
                                                    {-0.1f, 0.0f},
                                                    {0.1f, 0.0f},
                                                    {kHalfWidth - 0.25f, 0.0f},
                                                    {kHalfWidth, 0.0f},
                                                    {kEdge, 0.0f},
                                                    {kEdge + 4.0f, -1.4f}}};

        mge::MeshData mesh;
        const auto count = static_cast<long>(m_points.size());
        const auto strips = kProfile.size() - 1;
        mesh.reserve(m_points.size() * strips * 4, m_points.size() * strips * 2);
        for (long i = 0; i < count; ++i) {
            const RoadPoint& a = point(i);
            const RoadPoint& b = point(i + 1);
            for (std::size_t s = 0; s < strips; ++s) {
                glm::vec4 color = asphalt;
                if (s == 0 || s == strips - 1) color = grass;
                if (s == 1 || s == strips - 2) color = (i / 2) % 2 == 0 ? red : white;
                if (s == 2 || s == strips - 3) color = white;
                if (s == 4 && (i / 3) % 2 == 0) color = white;
                const auto corner = [&](const RoadPoint& road, const Edge& edge) {
                    return road.position + road.right * edge.side + road.up * edge.height;
                };
                const glm::vec3 nearLeft = corner(a, kProfile[s]);
                const glm::vec3 nearRight = corner(a, kProfile[s + 1]);
                const glm::vec3 farRight = corner(b, kProfile[s + 1]);
                const glm::vec3 farLeft = corner(b, kProfile[s]);
                const glm::vec3 normal = glm::normalize(glm::cross(nearRight - nearLeft, farLeft - nearLeft));
                const std::uint32_t first = mesh.addVertex(nearLeft, normal, color);
                mesh.addVertex(nearRight, normal, color);
                mesh.addVertex(farRight, normal, color);
                mesh.addVertex(farLeft, normal, color);
                mesh.addQuad(first, first + 1, first + 2, first + 3);
            }
        }
        return mesh;
    }

    mge::MeshData Track::groundMesh() const {
        constexpr int kCells = 85;
        constexpr float kCell = 2.0f * kExtent / float(kCells);
        mge::MeshData mesh;
        for (int z = 0; z <= kCells; ++z) {
            for (int x = 0; x <= kCells; ++x) {
                const float px = -kExtent + kCell * float(x);
                const float pz = -kExtent + kCell * float(z);
                const float shade =
                    0.5f + 0.5f * hills().fbm(mge::NoiseType::Simplex, px * 0.03f + 90.0f, pz * 0.03f);
                const glm::vec3 color =
                    glm::mix(glm::vec3(0.31f, 0.47f, 0.22f), glm::vec3(0.45f, 0.58f, 0.29f), shade);
                mesh.addVertex({px, groundHeight(px, pz), pz}, glm::vec3(0.0f), glm::vec4(color, 1.0f));
            }
        }
        const auto vertex = [](int x, int z) { return static_cast<std::uint32_t>(z * (kCells + 1) + x); };
        for (int z = 0; z < kCells; ++z) {
            for (int x = 0; x < kCells; ++x) {
                mesh.addQuad(vertex(x, z), vertex(x, z + 1), vertex(x + 1, z + 1), vertex(x + 1, z));
            }
        }
        for (std::size_t i = 0; i < mesh.indices.size(); i += 3) {
            const std::uint32_t a = mesh.indices[i];
            const std::uint32_t b = mesh.indices[i + 1];
            const std::uint32_t c = mesh.indices[i + 2];
            const glm::vec3 normal =
                glm::cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
            for (const std::uint32_t v : {a, b, c}) mesh.normals[v] += normal;
        }
        for (glm::vec3& normal : mesh.normals) normal = glm::normalize(normal);
        return mesh;
    }

} // namespace racing
