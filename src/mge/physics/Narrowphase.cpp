#include <mge/physics/Narrowphase.h>

#include <mge/physics/MeshCollider.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mge {

    namespace {

        constexpr float kTiny = 1e-6f;
        constexpr float kLowest = std::numeric_limits<float>::lowest();
        // An edge–edge axis has to beat the best face by this much (m): faces give up to 4 points, edges 1
        // Overlaps smaller than this can be an edge that a body trips over (m), if it moves faster than kSlow
        constexpr float kSameSurface = 0.995f; // Between normals
        constexpr float kDeeper = 0.002f;      // (m)
        constexpr float kGrazing = 0.005f;
        constexpr float kSlow = 0.01f;
        constexpr float kFast = 1.0f; // (m/s)
        constexpr float kFaceBias = 0.005f;
        // The faces of B have to beat those of A by this much, so that the choice doesn't alternate
        constexpr float kSecondFaceBias = 0.0005f;
        // Components of a normal smaller than this don't count as pointing somewhere
        constexpr float kSlightTilt = 0.02f;
        // Capsules whose axes are closer than this to parallel touch in two points (sine of the angle)
        constexpr float kParallelSine = 0.08f;

        // Bits of a box's faces: +x, -x, +y, -y, +z, -z
        constexpr std::uint8_t kAllFaces = 0x3F;

        std::uint8_t faceBit(int axis, bool positive) {
            return static_cast<std::uint8_t>(1u << (axis * 2 + (positive ? 0 : 1)));
        }

        // Whether shapes that move at `velocity` towards each other along `normal` would only trip over an
        // edge: they overlap by next to nothing along `other`, where they hardly approach. What slides on
        // the ground and gets to the far side of a hole does.
        bool onlyGrazes(const glm::vec3& velocity, const glm::vec3& normal, const glm::vec3& other,
                        float separation) {
            const float approach = -glm::dot(velocity, normal);
            return std::abs(separation) < kGrazing && approach > kSlow &&
                   -glm::dot(velocity, other) < 0.5f * approach;
        }

        // Whether shapes that are still apart both along `normal`, by `gap`, and along `other`, by
        // `separation`, come together along `other` last or never. Then they touch along it, if they do:
        // something fast that flies low over the ground doesn't hit the next bump as if it was a wall.
        bool touchesLater(const glm::vec3& velocity, const glm::vec3& normal, float gap,
                          const glm::vec3& other, float separation) {
            const float approach = -glm::dot(velocity, normal);
            return gap > 0.0f && separation > 0.0f && approach > kFast &&
                   separation * approach > gap * -glm::dot(velocity, other);
        }

        struct OrientedBox {
            glm::vec3 center{0.0f};
            glm::vec3 half{0.5f};
            glm::mat3 axes{1.0f};
            // Faces that something can touch. The rest are inside the ground, against another block.
            std::uint8_t faces = kAllFaces;

            // Whether something outside can be pushed towards `normal`: not through a hidden face
            bool pushes(const glm::vec3& normal) const {
                if (faces == kAllFaces) {
                    return true;
                }
                for (int k = 0; k < 3; ++k) {
                    const float component = glm::dot(normal, axes[k]);
                    if (std::abs(component) > kSlightTilt && !(faces & faceBit(k, component > 0.0f))) {
                        return false;
                    }
                }
                return true;
            }

            float reach(const glm::vec3& direction) const {
                return std::abs(glm::dot(direction, axes[0])) * half.x +
                       std::abs(glm::dot(direction, axes[1])) * half.y +
                       std::abs(glm::dot(direction, axes[2])) * half.z;
            }
        };

        // A convex polygon that is being cut. A quad against the 4 sides of another one ends in 8 corners.
        struct Polygon {
            std::array<glm::vec3, 12> corners;
            int count = 0;

            void add(const glm::vec3& corner) {
                if (count < static_cast<int>(corners.size())) {
                    corners[static_cast<std::size_t>(count++)] = corner;
                }
            }
            const glm::vec3& operator[](int i) const { return corners[static_cast<std::size_t>(i)]; }

            // Leaves the part with dot(normal, p) <= offset
            void cut(const glm::vec3& normal, float offset) {
                Polygon kept;
                for (int i = 0; i < count; ++i) {
                    const glm::vec3& from = (*this)[i];
                    const glm::vec3& to = (*this)[i + 1 < count ? i + 1 : 0];
                    const float fromOutside = glm::dot(normal, from) - offset;
                    const float toOutside = glm::dot(normal, to) - offset;
                    if (fromOutside <= 0.0f) {
                        kept.add(from);
                    }
                    if ((fromOutside < 0.0f && toOutside > 0.0f) ||
                        (fromOutside > 0.0f && toOutside < 0.0f)) {
                        kept.add(from + (to - from) * (fromOutside / (fromOutside - toOutside)));
                    }
                }
                *this = kept;
            }
        };

        // Adds the corners of `polygon` that are at most `margin` above the plane dot(up, p) = offset. Of
        // more than 4, the ones that cover most: the deepest, the farthest from it, and one at each side.
        void addFaceContacts(const Polygon& polygon, const glm::vec3& up, float offset, bool planeIsA,
                             float margin, std::vector<ContactPoint>& out) {
            std::array<glm::vec3, 12> points;
            std::array<float, 12> separations{};
            std::size_t count = 0;
            for (int i = 0; i < polygon.count; ++i) {
                const float separation = glm::dot(up, polygon[i]) - offset;
                if (separation <= margin) {
                    points[count] = polygon[i];
                    separations[count++] = separation;
                }
            }

            const auto add = [&](std::size_t i) {
                out.push_back(
                    {points[i] - up * (0.5f * separations[i]), planeIsA ? up : -up, separations[i]});
            };
            if (count <= 4) {
                for (std::size_t i = 0; i < count; ++i) {
                    add(i);
                }
                return;
            }

            std::size_t deepest = 0;
            for (std::size_t i = 1; i < count; ++i) {
                if (separations[i] < separations[deepest]) {
                    deepest = i;
                }
            }
            std::size_t farthest = deepest;
            float farthestSq = -1.0f;
            for (std::size_t i = 0; i < count; ++i) {
                const glm::vec3 d = points[i] - points[deepest];
                const float distanceSq = glm::dot(d, d);
                if (distanceSq > farthestSq) {
                    farthestSq = distanceSq;
                    farthest = i;
                }
            }
            std::size_t left = deepest;
            std::size_t right = deepest;
            float leftArea = 1e-8f;
            float rightArea = -1e-8f;
            for (std::size_t i = 0; i < count; ++i) {
                const float area =
                    glm::dot(up, glm::cross(points[farthest] - points[deepest], points[i] - points[deepest]));
                if (area > leftArea) {
                    leftArea = area;
                    left = i;
                } else if (area < rightArea) {
                    rightArea = area;
                    right = i;
                }
            }
            add(deepest);
            if (farthest != deepest) {
                add(farthest);
            }
            if (left != deepest) {
                add(left);
            }
            if (right != deepest) {
                add(right);
            }
        }

        // The face of `box` that looks most against `direction`
        Polygon faceAgainst(const OrientedBox& box, const glm::vec3& direction) {
            int axis = 0;
            float best = -1.0f;
            bool positive = true;
            for (int k = 0; k < 3; ++k) {
                const float along = glm::dot(box.axes[k], direction);
                if (std::abs(along) > best) {
                    best = std::abs(along);
                    axis = k;
                    positive = along < 0.0f;
                }
            }
            const int u = (axis + 1) % 3;
            const int v = (axis + 2) % 3;
            const glm::vec3 middle =
                box.center + box.axes[axis] * (positive ? box.half[axis] : -box.half[axis]);
            const glm::vec3 side = box.axes[u] * box.half[u];
            const glm::vec3 other = box.axes[v] * box.half[v];
            Polygon face;
            face.add(middle + side + other);
            face.add(middle - side + other);
            face.add(middle - side - other);
            face.add(middle + side - other);
            return face;
        }

        void cutToFace(Polygon& polygon, const OrientedBox& box, int axis) {
            for (int step = 1; step < 3; ++step) {
                const int k = (axis + step) % 3;
                const float middle = glm::dot(box.axes[k], box.center);
                polygon.cut(box.axes[k], middle + box.half[k]);
                polygon.cut(-box.axes[k], box.half[k] - middle);
            }
        }

        struct SegmentPair {
            glm::vec3 onA{0.0f};
            glm::vec3 onB{0.0f};
        };

        // Closest points of the segments a0–a1 and b0–b1, which may be single points
        SegmentPair closestOnSegments(const glm::vec3& a0, const glm::vec3& a1, const glm::vec3& b0,
                                      const glm::vec3& b1) {
            const glm::vec3 da = a1 - a0;
            const glm::vec3 db = b1 - b0;
            const glm::vec3 r = a0 - b0;
            const float aa = glm::dot(da, da);
            const float bb = glm::dot(db, db);
            const float br = glm::dot(db, r);
            float s = 0.0f;
            float t = 0.0f;
            if (aa <= kTiny * kTiny) {
                t = bb <= kTiny * kTiny ? 0.0f : std::clamp(br / bb, 0.0f, 1.0f);
            } else {
                const float ar = glm::dot(da, r);
                if (bb <= kTiny * kTiny) {
                    s = std::clamp(-ar / aa, 0.0f, 1.0f);
                } else {
                    const float ab = glm::dot(da, db);
                    const float denominator = aa * bb - ab * ab;
                    if (denominator > kTiny * aa * bb) {
                        s = std::clamp((ab * br - ar * bb) / denominator, 0.0f, 1.0f);
                    }
                    t = (ab * s + br) / bb;
                    if (t < 0.0f) {
                        t = 0.0f;
                        s = std::clamp(-ar / aa, 0.0f, 1.0f);
                    } else if (t > 1.0f) {
                        t = 1.0f;
                        s = std::clamp((ab - ar) / aa, 0.0f, 1.0f);
                    }
                }
            }
            return {a0 + da * s, b0 + db * t};
        }

        // The edge of `box` along axes[axis] that reaches furthest towards `direction`
        void edgeTowards(const OrientedBox& box, int axis, const glm::vec3& direction, glm::vec3& from,
                         glm::vec3& to) {
            glm::vec3 middle = box.center;
            for (int step = 1; step < 3; ++step) {
                const int k = (axis + step) % 3;
                const glm::vec3 half = box.axes[k] * box.half[k];
                middle += glm::dot(half, direction) >= 0.0f ? half : -half;
            }
            const glm::vec3 half = box.axes[axis] * box.half[axis];
            from = middle - half;
            to = middle + half;
        }

        // Contacts of a face of one box, which looks along axes[axis], with the other box
        void addBoxFaceContacts(const OrientedBox& a, const OrientedBox& b, bool faceOfA, int axis,
                                const glm::vec3& normal, float margin, std::vector<ContactPoint>& out) {
            const OrientedBox& owner = faceOfA ? a : b;
            const glm::vec3 up = faceOfA ? normal : -normal;
            Polygon polygon = faceAgainst(faceOfA ? b : a, up);
            cutToFace(polygon, owner, axis);
            addFaceContacts(polygon, up, glm::dot(up, owner.center) + owner.half[axis], faceOfA, margin, out);
        }

        // Separating axes: 3 faces of A, 3 of B and 9 pairs of edges. The one that separates them most, or
        // overlaps least, gives the normal.
        void collideBoxes(const OrientedBox& a, const OrientedBox& b, const glm::vec3& velocity, float margin,
                          std::vector<ContactPoint>& out) {
            const glm::vec3 between = b.center - a.center;
            struct FaceAxis {
                float separation = kLowest;
                glm::vec3 normal{0.0f};
            };
            std::array<FaceAxis, 6> faceAxes; // Of A and of B, without the hidden ones

            float faceSeparation = kLowest;
            int faceAxis = -1;
            bool faceOfA = true;
            glm::vec3 faceNormal(0.0f); // From A towards B
            for (int side = 0; side < 2; ++side) {
                const OrientedBox& owner = side == 0 ? a : b;
                const OrientedBox& other = side == 0 ? b : a;
                for (int k = 0; k < 3; ++k) {
                    const float along = glm::dot(between, owner.axes[k]);
                    const float separation = std::abs(along) - owner.half[k] - other.reach(owner.axes[k]);
                    if (separation > margin) {
                        return;
                    }
                    const glm::vec3 normal = along >= 0.0f ? owner.axes[k] : -owner.axes[k];
                    if (!a.pushes(normal)) {
                        continue;
                    }
                    faceAxes[static_cast<std::size_t>(side * 3 + k)] = {separation, normal};
                    const float bias = side == 1 && faceOfA ? kSecondFaceBias : 0.0f;
                    if (separation > faceSeparation + bias) {
                        faceSeparation = separation;
                        faceAxis = k;
                        faceOfA = side == 0;
                        faceNormal = normal;
                    }
                }
            }

            float edgeSeparation = kLowest;
            int edgeA = 0;
            int edgeB = 0;
            glm::vec3 edgeNormal(0.0f);
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    glm::vec3 axis = glm::cross(a.axes[i], b.axes[j]);
                    const float lengthSq = glm::dot(axis, axis);
                    if (lengthSq < 1e-4f) {
                        continue; // Parallel edges: a face axis covers them
                    }
                    axis /= std::sqrt(lengthSq);
                    if (glm::dot(axis, between) < 0.0f) {
                        axis = -axis;
                    }
                    const float separation = glm::dot(axis, between) - a.reach(axis) - b.reach(axis);
                    if (separation > margin) {
                        return;
                    }
                    if (separation > edgeSeparation && a.pushes(axis)) {
                        edgeSeparation = separation;
                        edgeA = i;
                        edgeB = j;
                        edgeNormal = axis;
                    }
                }
            }

            const bool byEdges = edgeSeparation > faceSeparation + kFaceBias;
            const glm::vec3 normal = byEdges ? edgeNormal : faceNormal;
            for (int k = 0; k < 6; ++k) {
                const FaceAxis& face = faceAxes[static_cast<std::size_t>(k)];
                if (onlyGrazes(velocity, normal, face.normal, face.separation)) {
                    addBoxFaceContacts(a, b, k < 3, k % 3, face.normal, margin, out);
                    return;
                }
            }
            glm::vec3 last = normal;
            float lastGap = byEdges ? edgeSeparation : faceSeparation;
            int lastFace = -1;
            for (int k = 0; k < 6; ++k) {
                const FaceAxis& face = faceAxes[static_cast<std::size_t>(k)];
                if (touchesLater(velocity, last, lastGap, face.normal, face.separation)) {
                    last = face.normal;
                    lastGap = face.separation;
                    lastFace = k;
                }
            }
            if (lastFace >= 0) {
                addBoxFaceContacts(a, b, lastFace < 3, lastFace % 3, last, margin, out);
                return;
            }

            if (byEdges) {
                glm::vec3 a0, a1, b0, b1;
                edgeTowards(a, edgeA, edgeNormal, a0, a1);
                edgeTowards(b, edgeB, -edgeNormal, b0, b1);
                const SegmentPair closest = closestOnSegments(a0, a1, b0, b1);
                // Apart, the closest points can be ends of the edges, not what the axis measures
                const float separation = glm::dot(closest.onB - closest.onA, edgeNormal);
                if (separation <= margin) {
                    out.push_back({(closest.onA + closest.onB) * 0.5f, edgeNormal, separation});
                }
                return;
            }
            if (faceAxis < 0) {
                return; // Everything that could push is hidden
            }

            addBoxFaceContacts(a, b, faceOfA, faceAxis, faceNormal, margin, out);
        }

        // Where the segment p0–p1 comes closest to the box [-half, half]³, from 0 to 1. The distance squared
        // is convex along the segment and its derivative is a straight line between the points where the
        // segment crosses the planes of the box, so the zero is exact.
        float closestToBox(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& half) {
            const glm::vec3 d = p1 - p0;
            const auto slope = [&](float t) {
                const glm::vec3 p = p0 + d * t;
                return glm::dot(d, p - glm::clamp(p, -half, half));
            };
            std::array<float, 8> stops{};
            stops.fill(1.0f); // What isn't used stays at the end once sorted
            std::size_t count = 0;
            stops[count++] = 0.0f;
            for (int k = 0; k < 3; ++k) {
                if (std::abs(d[k]) > kTiny) {
                    for (const float plane : {-half[k], half[k]}) {
                        const float t = (plane - p0[k]) / d[k];
                        if (t > 0.0f && t < 1.0f) {
                            stops[count++] = t;
                        }
                    }
                }
            }
            stops[count++] = 1.0f;
            std::sort(stops.begin(), stops.end());

            float previous = slope(0.0f);
            if (previous >= 0.0f) {
                return 0.0f;
            }
            for (std::size_t i = 1; i < count; ++i) {
                const float here = slope(stops[i]);
                if (here >= 0.0f) {
                    return stops[i - 1] + (stops[i] - stops[i - 1]) * (-previous / (here - previous));
                }
                previous = here;
            }
            return 1.0f;
        }

        // A sphere (p0 = p1) or a capsule against a box
        void collideBoxRound(const OrientedBox& box, const glm::vec3& worldP0, const glm::vec3& worldP1,
                             float radius, float margin, std::vector<ContactPoint>& out) {
            const glm::vec3 p0 = (worldP0 - box.center) * box.axes; // In the box's space
            const glm::vec3 p1 = (worldP1 - box.center) * box.axes;
            const glm::vec3 d = p1 - p0;
            const bool isSphere = glm::dot(d, d) <= kTiny * kTiny;

            const float t = isSphere ? 0.0f : closestToBox(p0, p1, box.half);
            const glm::vec3 p = p0 + d * t;
            const glm::vec3 onBox = glm::clamp(p, -box.half, box.half);
            const glm::vec3 away = p - onBox;
            const float distanceSq = glm::dot(away, away);
            if (distanceSq > (radius + margin) * (radius + margin)) {
                return;
            }

            int axis = -1; // The face it touches, if it is a face
            float sign = 1.0f;
            if (distanceSq > kTiny * kTiny) {
                const float distance = std::sqrt(distanceSq);
                const glm::vec3 normal = away / distance;
                if (!box.pushes(box.axes * normal)) {
                    return; // The block on the other side of that hidden face takes care of it
                }
                for (int k = 0; k < 3; ++k) {
                    if (std::abs(normal[k]) > 0.9999f) {
                        axis = k;
                        sign = normal[k] > 0.0f ? 1.0f : -1.0f;
                    }
                }
                if (axis < 0 || isSphere) {
                    const glm::vec3 up = box.axes * normal;
                    const glm::vec3 surface = box.center + box.axes * onBox;
                    const float separation = distance - radius;
                    out.push_back({surface + up * (0.5f * separation), up, separation});
                    return;
                }
            } else {
                // The middle line goes through the box: out through the face that takes the least
                float best = kLowest;
                for (int k = 0; k < 3; ++k) {
                    for (const float direction : {1.0f, -1.0f}) {
                        const float separation = std::min(direction * p0[k], direction * p1[k]) - box.half[k];
                        if (separation > best && (box.faces & faceBit(k, direction > 0.0f))) {
                            best = separation;
                            axis = k;
                            sign = direction;
                        }
                    }
                }
                if (axis < 0) {
                    return;
                }
            }

            // Along a face: the ends of the part of the segment that is over it
            float from = 0.0f;
            float to = 1.0f;
            for (int step = 1; step < 3; ++step) {
                const int k = (axis + step) % 3;
                if (std::abs(d[k]) <= kTiny) {
                    continue;
                }
                const float t0 = (-box.half[k] - p0[k]) / d[k];
                const float t1 = (box.half[k] - p0[k]) / d[k];
                from = std::max(from, std::min(t0, t1));
                to = std::min(to, std::max(t0, t1));
            }
            if (from > to) {
                from = to = t;
            }
            const glm::vec3 up = box.axes[axis] * sign;
            const auto add = [&](float at) {
                const glm::vec3 q = p0 + d * at;
                const float separation = sign * q[axis] - box.half[axis] - radius;
                if (separation <= margin) {
                    out.push_back(
                        {box.center + box.axes * q - up * (radius + 0.5f * separation), up, separation});
                }
            };
            add(from);
            if ((to - from) * std::sqrt(glm::dot(d, d)) > 1e-3f) {
                add(to);
            }
        }

        // Spheres and capsules against each other
        void collideRounds(const glm::vec3& a0, const glm::vec3& a1, float radiusA, const glm::vec3& b0,
                           const glm::vec3& b1, float radiusB, float margin, std::vector<ContactPoint>& out) {
            const float reach = radiusA + radiusB;
            const auto add = [&](const glm::vec3& onA, const glm::vec3& onB) {
                const glm::vec3 d = onB - onA;
                const float distanceSq = glm::dot(d, d);
                if (distanceSq > (reach + margin) * (reach + margin)) {
                    return;
                }
                const float distance = std::sqrt(distanceSq);
                const glm::vec3 normal = distance > kTiny ? d / distance : glm::vec3(0.0f, 1.0f, 0.0f);
                const float separation = distance - reach;
                out.push_back({onA + normal * (radiusA + 0.5f * separation), normal, separation});
            };

            const glm::vec3 da = a1 - a0;
            const glm::vec3 db = b1 - b0;
            const float aa = glm::dot(da, da);
            const float bb = glm::dot(db, db);
            if (aa > kTiny && bb > kTiny) {
                const glm::vec3 cross = glm::cross(da, db);
                if (glm::dot(cross, cross) < kParallelSine * kParallelSine * aa * bb) {
                    // Side by side: the ends of the part where they overlap
                    float s0 = glm::dot(b0 - a0, da) / aa;
                    float s1 = glm::dot(b1 - a0, da) / aa;
                    if (s0 > s1) {
                        std::swap(s0, s1);
                    }
                    s0 = std::max(s0, 0.0f);
                    s1 = std::min(s1, 1.0f);
                    if (s1 - s0 > 1e-3f) {
                        for (const float s : {s0, s1}) {
                            const glm::vec3 onA = a0 + da * s;
                            const float t = std::clamp(glm::dot(onA - b0, db) / bb, 0.0f, 1.0f);
                            add(onA, b0 + db * t);
                        }
                        return;
                    }
                }
            }
            const SegmentPair closest = closestOnSegments(a0, a1, b0, b1);
            add(closest.onA, closest.onB);
        }

        // A triangle that the shape sees from the side where its center is
        struct FacingTriangle {
            std::array<glm::vec3, 3> corners;
            std::array<glm::vec3, 3> outwards; // In the plane, away from the edge from corner i to i + 1
            std::array<bool, 3> sharp{};       // Whether the shape can rest on that edge
            std::array<glm::vec3, 3> beyond{}; // Normal of the triangle past it; zero on a border
            glm::vec3 normal{0.0f, 1.0f, 0.0f};

            // Edges between triangles that go on flat, or up, don't push: the face next to them does. A
            // ridge pushes between the normals of its two sides, not sideways as the end of a wall.
            bool pushes(const glm::vec3& direction) const {
                if (glm::dot(direction, normal) > MeshCollider::kFlatEdgeCosine) {
                    return true;
                }
                std::size_t nearest = 0;
                float most = kLowest;
                for (std::size_t i = 0; i < 3; ++i) {
                    const float along = glm::dot(direction, outwards[i]);
                    if (along > most) {
                        most = along;
                        nearest = i;
                    }
                }
                if (!sharp[nearest] || beyond[nearest] == glm::vec3(0.0f)) {
                    return sharp[nearest];
                }
                const float over = glm::dot(direction, normal);
                return over > (glm::dot(normal, beyond[nearest]) - kSlightTilt) * std::hypot(over, most);
            }
        };

        FacingTriangle facing(const MeshCollider& mesh, std::uint32_t index, const glm::mat3& rotation,
                              const glm::vec3& offset, const glm::vec3& viewer) {
            const CollisionTriangle& source = mesh.triangle(index);
            FacingTriangle triangle;
            triangle.corners = {rotation * source.a + offset, rotation * source.b + offset,
                                rotation * source.c + offset};
            triangle.normal = rotation * source.normal;
            const bool front = glm::dot(viewer - triangle.corners[0], triangle.normal) >= 0.0f;
            for (std::size_t i = 0; i < 3; ++i) {
                const glm::vec3 edge = triangle.corners[(i + 1) % 3] - triangle.corners[i];
                triangle.outwards[i] = glm::normalize(glm::cross(edge, triangle.normal));
                triangle.sharp[i] = mesh.isSharpEdge(index, static_cast<int>(i), front);
                const std::uint32_t next = mesh.neighbor(index, static_cast<int>(i));
                if (next != MeshCollider::kNoTriangle) {
                    triangle.beyond[i] = rotation * mesh.triangle(next).normal * (front ? 1.0f : -1.0f);
                }
            }
            if (!front) {
                triangle.normal = -triangle.normal;
            }
            return triangle;
        }

        glm::vec3 closestOnTriangle(const glm::vec3& p, const std::array<glm::vec3, 3>& corners) {
            const glm::vec3& a = corners[0];
            const glm::vec3& b = corners[1];
            const glm::vec3& c = corners[2];
            const glm::vec3 ab = b - a;
            const glm::vec3 ac = c - a;
            const glm::vec3 ap = p - a;
            const float d1 = glm::dot(ab, ap);
            const float d2 = glm::dot(ac, ap);
            if (d1 <= 0.0f && d2 <= 0.0f) {
                return a;
            }
            const glm::vec3 bp = p - b;
            const float d3 = glm::dot(ab, bp);
            const float d4 = glm::dot(ac, bp);
            if (d3 >= 0.0f && d4 <= d3) {
                return b;
            }
            const float vc = d1 * d4 - d3 * d2;
            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
                return a + ab * (d1 / (d1 - d3));
            }
            const glm::vec3 cp = p - c;
            const float d5 = glm::dot(ab, cp);
            const float d6 = glm::dot(ac, cp);
            if (d6 >= 0.0f && d5 <= d6) {
                return c;
            }
            const float vb = d5 * d2 - d1 * d6;
            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
                return a + ac * (d2 / (d2 - d6));
            }
            const float va = d3 * d6 - d5 * d4;
            if (va <= 0.0f && d4 - d3 >= 0.0f && d5 - d6 >= 0.0f) {
                return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
            }
            const float whole = va + vb + vc;
            return a + ab * (vb / whole) + ac * (vc / whole);
        }

        void collideTriangleRound(const FacingTriangle& triangle, const glm::vec3& p0, const glm::vec3& p1,
                                  float radius, float margin, std::vector<ContactPoint>& out) {
            const glm::vec3 d = p1 - p0;
            const glm::vec3& up = triangle.normal;
            const float length = std::sqrt(glm::dot(d, d));

            // Over the face: the ends of the part of the segment that is over the triangle
            float from = 0.0f;
            float to = 1.0f;
            for (std::size_t i = 0; i < 3 && from <= to; ++i) {
                const float start = glm::dot(p0 - triangle.corners[i], triangle.outwards[i]);
                const float change = glm::dot(d, triangle.outwards[i]);
                if (std::abs(change) <= kTiny) {
                    if (start > 0.0f) {
                        from = 2.0f;
                    }
                } else if (change > 0.0f) {
                    to = std::min(to, -start / change);
                } else {
                    from = std::max(from, -start / change);
                }
            }
            if (from <= to) {
                const auto heightAt = [&](float t) { return glm::dot(p0 + d * t - triangle.corners[0], up); };
                const auto add = [&](float t) {
                    const float separation = heightAt(t) - radius;
                    if (separation <= margin) {
                        out.push_back({p0 + d * t - up * (radius + 0.5f * separation), up, separation});
                    }
                };
                add(from);
                if ((to - from) * length > 1e-3f) {
                    add(to);
                }
                return;
            }

            // Beside it: the closest point is on an edge or a corner
            glm::vec3 onTriangle = closestOnTriangle(p0, triangle.corners);
            glm::vec3 onShape = p0;
            const auto closer = [&](const glm::vec3& a, const glm::vec3& b) {
                if (glm::dot(b - a, b - a) < glm::dot(onShape - onTriangle, onShape - onTriangle)) {
                    onTriangle = a;
                    onShape = b;
                }
            };
            if (length > kTiny) {
                closer(closestOnTriangle(p1, triangle.corners), p1);
                for (std::size_t i = 0; i < 3; ++i) {
                    const SegmentPair pair =
                        closestOnSegments(triangle.corners[i], triangle.corners[(i + 1) % 3], p0, p1);
                    closer(pair.onA, pair.onB);
                }
            }
            const glm::vec3 away = onShape - onTriangle;
            const float distance = std::sqrt(glm::dot(away, away));
            if (distance <= kTiny || distance > radius + margin) {
                return;
            }
            const glm::vec3 normal = away / distance;
            const float aboveFace = glm::dot(normal, up);
            if (aboveFace > MeshCollider::kFlatEdgeCosine) {
                // Just past the edge: as if the face went on, or a seam would tilt the normal a little
                const float separation = distance * aboveFace - radius;
                out.push_back({onShape - up * (radius + 0.5f * separation), up, separation});
            } else if (triangle.pushes(normal)) {
                const float separation = distance - radius;
                out.push_back({onTriangle + normal * (0.5f * separation), normal, separation});
            }
        }

        void collideTriangleBox(const FacingTriangle& triangle, const OrientedBox& box,
                                const glm::vec3& velocity, float margin, std::vector<ContactPoint>& out) {
            // Gap along `axis`, with the box on its positive side
            const auto gap = [&](const glm::vec3& axis) {
                const float top =
                    std::max({glm::dot(axis, triangle.corners[0]), glm::dot(axis, triangle.corners[1]),
                              glm::dot(axis, triangle.corners[2])});
                return glm::dot(axis, box.center) - box.reach(axis) - top;
            };

            const float overFace = gap(triangle.normal);
            if (overFace > margin) {
                return;
            }

            float boxSeparation = kLowest;
            int boxAxis = -1;
            glm::vec3 boxNormal(0.0f);
            for (int k = 0; k < 3; ++k) {
                for (const float sign : {1.0f, -1.0f}) {
                    const glm::vec3 axis = box.axes[k] * sign;
                    const float separation = gap(axis);
                    if (separation > margin) {
                        return;
                    }
                    if (separation > boxSeparation && triangle.pushes(axis)) {
                        boxSeparation = separation;
                        boxAxis = k;
                        boxNormal = axis;
                    }
                }
            }

            float edgeSeparation = kLowest;
            int edgeBox = 0;
            std::size_t edgeTriangle = 0;
            glm::vec3 edgeNormal(0.0f);
            for (int k = 0; k < 3; ++k) {
                for (std::size_t j = 0; j < 3; ++j) {
                    glm::vec3 axis =
                        glm::cross(box.axes[k], triangle.corners[(j + 1) % 3] - triangle.corners[j]);
                    const float lengthSq = glm::dot(axis, axis);
                    if (lengthSq < 1e-8f) {
                        continue;
                    }
                    axis /= std::sqrt(lengthSq);
                    for (const float sign : {1.0f, -1.0f}) {
                        const float separation = gap(axis * sign);
                        if (separation > margin) {
                            return;
                        }
                        if (separation > edgeSeparation && triangle.pushes(axis * sign)) {
                            edgeSeparation = separation;
                            edgeBox = k;
                            edgeTriangle = j;
                            edgeNormal = axis * sign;
                        }
                    }
                }
            }

            const bool byEdges = edgeSeparation > std::max(overFace, boxSeparation) + kFaceBias;
            const bool byBox = !byEdges && boxAxis >= 0 && boxSeparation > overFace + kFaceBias;
            const glm::vec3& normal = byEdges ? edgeNormal : boxNormal;
            const bool grazes = (byEdges || byBox) &&
                                (onlyGrazes(velocity, normal, triangle.normal, overFace) ||
                                 touchesLater(velocity, normal, byEdges ? edgeSeparation : boxSeparation,
                                              triangle.normal, overFace));
            if (byEdges && !grazes) {
                glm::vec3 b0, b1;
                edgeTowards(box, edgeBox, -edgeNormal, b0, b1);
                const SegmentPair closest = closestOnSegments(
                    triangle.corners[edgeTriangle], triangle.corners[(edgeTriangle + 1) % 3], b0, b1);
                const float separation = glm::dot(closest.onB - closest.onA, edgeNormal);
                if (separation <= margin) {
                    out.push_back({(closest.onA + closest.onB) * 0.5f, edgeNormal, separation});
                }
                return;
            }

            if (byBox && !grazes) {
                Polygon polygon;
                for (const glm::vec3& corner : triangle.corners) {
                    polygon.add(corner);
                }
                cutToFace(polygon, box, boxAxis);
                const glm::vec3 up = -boxNormal; // Out of the box
                addFaceContacts(polygon, up, glm::dot(up, box.center) + box.half[boxAxis], false, margin,
                                out);
                return;
            }

            Polygon polygon = faceAgainst(box, triangle.normal);
            for (std::size_t i = 0; i < 3; ++i) {
                polygon.cut(triangle.outwards[i], glm::dot(triangle.outwards[i], triangle.corners[i]));
            }
            addFaceContacts(polygon, triangle.normal, glm::dot(triangle.normal, triangle.corners[0]), true,
                            margin, out);
        }

        OrientedBox orientedBox(const PlacedShape& shape) {
            return {shape.position, shape.halfExtents, shape.rotation, kAllFaces};
        }

        void capsuleEnds(const PlacedShape& shape, glm::vec3& p0, glm::vec3& p1) {
            const glm::vec3 half = shape.rotation[1] * shape.halfLength;
            p0 = shape.position - half;
            p1 = shape.position + half;
        }

        Aabb boundsOf(const PlacedShape& shape) {
            glm::vec3 half(shape.radius);
            if (shape.type == ShapeType::Box) {
                half = glm::abs(shape.rotation[0]) * shape.halfExtents.x +
                       glm::abs(shape.rotation[1]) * shape.halfExtents.y +
                       glm::abs(shape.rotation[2]) * shape.halfExtents.z;
            } else if (shape.type == ShapeType::Capsule) {
                half += glm::abs(shape.rotation[1]) * shape.halfLength;
            }
            return Aabb(shape.position - half, shape.position + half);
        }

        // A surface made of many pieces gives points at every edge that crosses the shape. The outermost four
        // of those with the same normal hold it just as well, and evenly, plus the deepest if it is another
        // one.
        void keepOutermost(std::vector<ContactPoint>& points, std::size_t first,
                           std::vector<ContactPoint>& rest) {
            if (points.size() - first <= 4) {
                return;
            }
            rest.assign(points.begin() + static_cast<std::ptrdiff_t>(first), points.end());
            points.resize(first);
            while (!rest.empty()) {
                const glm::vec3 normal = rest.front().normal;
                const auto end = std::partition(rest.begin(), rest.end(), [&](const ContactPoint& point) {
                    return glm::dot(point.normal, normal) > kSameSurface;
                });
                // The one that is worth the most, if it is worth something
                const auto best = [&](const auto& worth) {
                    auto found = end;
                    float most = 1e-6f;
                    for (auto it = rest.begin(); it != end; ++it) {
                        const float value = worth(*it);
                        if (value > most) {
                            most = value;
                            found = it;
                        }
                    }
                    return found;
                };
                if (end - rest.begin() <= 4) {
                    points.insert(points.end(), rest.begin(), end);
                } else {
                    const glm::vec3 from = rest.front().position;
                    const auto distanceTo = [](const glm::vec3& place) {
                        return [place](const ContactPoint& point) {
                            const glm::vec3 between = point.position - place;
                            return glm::dot(between, between);
                        };
                    };
                    const auto one = best(distanceTo(from)); // The farthest from any point is a corner
                    const auto deepest =
                        std::min_element(rest.begin(), end, [](const ContactPoint& x, const ContactPoint& y) {
                            return x.separation < y.separation;
                        });
                    if (one == end) { // All at the same place
                        points.push_back(*deepest);
                    } else {
                        const glm::vec3 corner = one->position;
                        const auto two = best(distanceTo(corner));
                        const glm::vec3 side = glm::cross(normal, two->position - corner);
                        const auto three = best([&](const ContactPoint& point) {
                            return glm::dot(side, point.position - corner);
                        });
                        const auto four = best([&](const ContactPoint& point) {
                            return -glm::dot(side, point.position - corner);
                        });
                        float least = std::min(one->separation, two->separation);
                        for (const auto kept : {one, two, three, four}) {
                            if (kept != end) {
                                points.push_back(*kept);
                                least = std::min(least, kept->separation);
                            }
                        }
                        if (deepest->separation < least - kDeeper) {
                            points.push_back(*deepest);
                        }
                    }
                }
                rest.erase(rest.begin(), end);
            }
        }

        void collideMesh(const PlacedShape& mesh, const PlacedShape& shape, const glm::vec3& velocity,
                         float margin, std::vector<ContactPoint>& out, NarrowphaseScratch& scratch) {
            if (!mesh.mesh || shape.type == ShapeType::Mesh) {
                return;
            }
            // The box around the shape, as seen from the mesh
            const Aabb world = boundsOf(shape);
            const glm::mat3 toMesh = glm::transpose(mesh.rotation);
            const glm::vec3 center = toMesh * (world.center() - mesh.position);
            const glm::vec3 half = world.extents() + glm::vec3(margin);
            const glm::vec3 reach =
                glm::abs(toMesh[0]) * half.x + glm::abs(toMesh[1]) * half.y + glm::abs(toMesh[2]) * half.z;
            mesh.mesh->queryAabb(Aabb(center - reach, center + reach), scratch.triangles);
            std::sort(scratch.triangles.begin(), scratch.triangles.end());

            glm::vec3 p0(0.0f), p1(0.0f);
            capsuleEnds(shape, p0, p1);
            const OrientedBox box = orientedBox(shape);
            for (const std::uint32_t index : scratch.triangles) {
                const FacingTriangle triangle =
                    facing(*mesh.mesh, index, mesh.rotation, mesh.position, shape.position);
                if (shape.type == ShapeType::Box) {
                    collideTriangleBox(triangle, box, velocity, margin, out);
                } else {
                    collideTriangleRound(triangle, p0, p1, shape.radius, margin, out);
                }
            }
        }

    } // namespace

    PlacedShape PlacedShape::of(const RigidBody& body, const glm::vec3& position, const glm::quat& rotation) {
        PlacedShape shape;
        shape.type = body.shape;
        shape.halfExtents = body.halfExtents;
        shape.position = position;
        if (body.oriented()) {
            shape.rotation = glm::mat3_cast(rotation);
        }
        if (body.shape == ShapeType::Sphere || body.shape == ShapeType::Capsule) {
            shape.radius = body.radius;
        }
        if (body.shape == ShapeType::Capsule) {
            shape.halfLength = std::max(body.height * 0.5f - body.radius, 0.0f);
        }
        shape.mesh = body.mesh.get();
        return shape;
    }

    void collideShapes(const PlacedShape& a, const PlacedShape& b, const glm::vec3& velocity, float margin,
                       std::vector<ContactPoint>& out, NarrowphaseScratch& scratch) {
        if (a.type == ShapeType::Mesh) {
            const std::size_t first = out.size();
            collideMesh(a, b, velocity, margin, out, scratch);
            keepOutermost(out, first, scratch.points);
            return;
        }
        if (a.type == ShapeType::Box && b.type == ShapeType::Box) {
            collideBoxes(orientedBox(a), orientedBox(b), velocity, margin, out);
            return;
        }
        glm::vec3 a0, a1, b0, b1;
        capsuleEnds(a, a0, a1);
        capsuleEnds(b, b0, b1);
        if (a.type == ShapeType::Box) {
            collideBoxRound(orientedBox(a), b0, b1, b.radius, margin, out);
        } else if (b.type == ShapeType::Box) {
            const std::size_t first = out.size();
            collideBoxRound(orientedBox(b), a0, a1, a.radius, margin, out);
            for (std::size_t i = first; i < out.size(); ++i) {
                out[i].normal = -out[i].normal;
            }
        } else {
            collideRounds(a0, a1, a.radius, b0, b1, b.radius, margin, out);
        }
    }

    bool collideBlocks(const SolidQuery& isSolid, const Aabb& region, const PlacedShape& shape,
                       const glm::vec3& velocity, float margin, std::vector<ContactPoint>& out,
                       NarrowphaseScratch& scratch) {
        // One block more at each side tells which faces are hidden
        const glm::ivec3 low = glm::ivec3(glm::floor(region.min)) - 1;
        const glm::ivec3 size = glm::ivec3(glm::floor(region.max)) + 2 - low;
        const auto at = [&](int x, int y, int z) {
            return static_cast<std::size_t>((y * size.z + z) * size.x + x);
        };
        scratch.solid.assign(at(0, size.y, 0), 0);
        bool any = false;
        for (int y = 0; y < size.y; ++y) {
            for (int z = 0; z < size.z; ++z) {
                for (int x = 0; x < size.x; ++x) {
                    if (isSolid(low + glm::ivec3(x, y, z))) {
                        scratch.solid[at(x, y, z)] = 1;
                        any = any ||
                              (x > 0 && y > 0 && z > 0 && x < size.x - 1 && y < size.y - 1 && z < size.z - 1);
                    }
                }
            }
        }
        if (!any) {
            return false;
        }

        const std::size_t first = out.size();
        glm::vec3 p0, p1;
        capsuleEnds(shape, p0, p1);
        const OrientedBox body = orientedBox(shape);

        // Joins the blocks into boxes as large as possible: along x, then z, then y
        scratch.taken.assign(scratch.solid.size(), 0);
        const auto isFree = [&](int x, int y, int z) {
            return scratch.solid[at(x, y, z)] && !scratch.taken[at(x, y, z)];
        };
        for (int y = 1; y < size.y - 1; ++y) {
            for (int z = 1; z < size.z - 1; ++z) {
                for (int x = 1; x < size.x - 1; ++x) {
                    if (!isFree(x, y, z)) {
                        continue;
                    }
                    int endX = x + 1;
                    while (endX < size.x - 1 && isFree(endX, y, z)) {
                        ++endX;
                    }
                    const auto rowIsFree = [&](int row, int layer) {
                        for (int i = x; i < endX; ++i) {
                            if (!isFree(i, layer, row)) {
                                return false;
                            }
                        }
                        return true;
                    };
                    int endZ = z + 1;
                    while (endZ < size.z - 1 && rowIsFree(endZ, y)) {
                        ++endZ;
                    }
                    const auto layerIsFree = [&](int layer) {
                        for (int row = z; row < endZ; ++row) {
                            if (!rowIsFree(row, layer)) {
                                return false;
                            }
                        }
                        return true;
                    };
                    int endY = y + 1;
                    while (endY < size.y - 1 && layerIsFree(endY)) {
                        ++endY;
                    }

                    // A face is hidden when there is a block against all of it
                    std::uint8_t faces = 0;
                    for (int j = y; j < endY; ++j) {
                        for (int k = z; k < endZ; ++k) {
                            for (int i = x; i < endX; ++i) {
                                scratch.taken[at(i, j, k)] = 1;
                            }
                            faces |= scratch.solid[at(endX, j, k)] ? 0 : faceBit(0, true);
                            faces |= scratch.solid[at(x - 1, j, k)] ? 0 : faceBit(0, false);
                        }
                        for (int i = x; i < endX; ++i) {
                            faces |= scratch.solid[at(i, j, endZ)] ? 0 : faceBit(2, true);
                            faces |= scratch.solid[at(i, j, z - 1)] ? 0 : faceBit(2, false);
                        }
                    }
                    for (int k = z; k < endZ; ++k) {
                        for (int i = x; i < endX; ++i) {
                            faces |= scratch.solid[at(i, endY, k)] ? 0 : faceBit(1, true);
                            faces |= scratch.solid[at(i, y - 1, k)] ? 0 : faceBit(1, false);
                        }
                    }

                    OrientedBox block;
                    const glm::vec3 blockMin(low + glm::ivec3(x, y, z));
                    const glm::vec3 blockMax(low + glm::ivec3(endX, endY, endZ));
                    block.center = (blockMin + blockMax) * 0.5f;
                    block.half = (blockMax - blockMin) * 0.5f;
                    block.faces = faces;
                    if (shape.type == ShapeType::Box) {
                        collideBoxes(block, body, velocity, margin, out);
                    } else {
                        collideBoxRound(block, p0, p1, shape.radius, margin, out);
                    }
                }
            }
        }
        keepOutermost(out, first, scratch.points);
        return true;
    }

} // namespace mge
