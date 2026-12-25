#include <mge/physics/Narrowphase2D.h>

#include <mge/core/ScratchVector.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace mge {

    namespace {

        constexpr float kTiny = 1e-6f;
        constexpr float kInfinity = std::numeric_limits<float>::infinity();
        // Normals closer than this are the same (cosine)
        constexpr float kSameDirection = 0.9999f;

        float cross(const glm::vec2& a, const glm::vec2& b) {
            return a.x * b.y - a.y * b.x;
        }

        glm::vec2 outward(const glm::vec2& along) {
            return {along.y, -along.x};
        }

        // The edge of `hull` that is farthest from `other`, and how far
        float farthestEdge(const Hull2D& hull, const Hull2D& other, std::uint32_t& edge) {
            float best = -kInfinity;
            for (std::uint32_t i = 0; i < hull.count; ++i) {
                const glm::vec2 normal = hull.normal(i);
                float nearest = kInfinity;
                for (std::uint32_t j = 0; j < other.count; ++j) {
                    nearest = std::min(nearest, glm::dot(other.points[j] - hull.points[i], normal));
                }
                if (nearest > best) {
                    best = nearest;
                    edge = i;
                }
            }
            return best;
        }

        // The edge of `hull` that faces a direction the most
        std::uint32_t facingEdge(const Hull2D& hull, const glm::vec2& direction) {
            std::uint32_t edge = 0;
            float best = -kInfinity;
            for (std::uint32_t i = 0; i < hull.count; ++i) {
                const float facing = glm::dot(hull.normal(i), direction);
                if (facing > best) {
                    best = facing;
                    edge = i;
                }
            }
            return edge;
        }

        struct Segment {
            glm::vec2 from{0.0f};
            glm::vec2 to{0.0f};
        };

        glm::vec2 closestOn(const Segment& s, const glm::vec2& p, float& part) {
            const glm::vec2 d = s.to - s.from;
            const float lengthSq = glm::dot(d, d);
            part = lengthSq > 0.0f ? std::clamp(glm::dot(p - s.from, d) / lengthSq, 0.0f, 1.0f) : 0.0f;
            return s.from + d * part;
        }

        struct Corners {
            glm::vec2 a{0.0f};
            glm::vec2 b{0.0f};
            bool found = false;
        };

        // The nearest ends of two segments that don't cross, if they are nearer than anything else
        Corners nearestCorners(const Segment& a, const Segment& b) {
            Corners corners;
            float nearest = kInfinity;
            const auto consider = [&](const glm::vec2& onA, const glm::vec2& onB, bool ends) {
                const glm::vec2 d = onB - onA;
                const float distance = glm::dot(d, d);
                if (distance < nearest) {
                    nearest = distance;
                    corners = {onA, onB, ends};
                }
            };
            float part = 0.0f;
            const auto atEnd = [&] { return part <= 0.0f || part >= 1.0f; };
            for (const glm::vec2& p : {a.from, a.to}) {
                const glm::vec2 q = closestOn(b, p, part);
                consider(p, q, atEnd());
            }
            for (const glm::vec2& p : {b.from, b.to}) {
                const glm::vec2 q = closestOn(a, p, part);
                consider(q, p, atEnd());
            }
            return corners;
        }

        Manifold2D onePoint(const glm::vec2& a, float radiusA, const glm::vec2& b, float radiusB,
                            const glm::vec2& normal, float distance, float margin) {
            Manifold2D manifold;
            const float separation = distance - radiusA - radiusB;
            if (separation <= margin) {
                manifold.normal = normal;
                manifold.points[0] = {(a + normal * radiusA + b - normal * radiusB) * 0.5f, separation};
                manifold.count = 1;
            }
            return manifold;
        }

        // Where `incident` is in front of `reference`
        Manifold2D clip(const Segment& reference, const glm::vec2& normal, float radius,
                        const Segment& incident, float incidentRadius, float margin, float slop) {
            Manifold2D manifold;
            manifold.normal = normal;
            const glm::vec2 d = reference.to - reference.from;
            const float length = glm::length(d);
            const glm::vec2 along = d / std::max(length, kTiny);
            const float t0 = glm::dot(incident.from - reference.from, along);
            const float t1 = glm::dot(incident.to - reference.from, along);
            const float low = std::max(std::min(t0, t1), 0.0f);
            const float high = std::min(std::max(t0, t1), length);
            const float span = std::abs(t1 - t0);
            // Hardly beside each other. The corner of a box that rests on the floor is a bit lower than it,
            // and would hit the side of the next piece of the floor.
            if (high - low < std::min(slop, 0.25f * std::min(span, length)) || high < low) {
                return manifold;
            }
            const auto add = [&](float t) {
                const float part = span > kTiny ? (t - t0) / (t1 - t0) : 0.0f;
                const glm::vec2 p = incident.from + (incident.to - incident.from) * part;
                const float distance = glm::dot(p - reference.from, normal);
                const float separation = distance - radius - incidentRadius;
                if (separation <= margin) {
                    const glm::vec2 place = p - normal * ((distance - radius + incidentRadius) * 0.5f);
                    manifold.points[manifold.count++] = {place, separation};
                }
            };
            add(low);
            if (high - low > kTiny) {
                add(high);
            }
            return manifold;
        }

        Manifold2D flipped(Manifold2D manifold) {
            manifold.normal = -manifold.normal;
            return manifold;
        }

        // A point with a radius against an edge or a corner. The normal goes from the hull to the point.
        Manifold2D collidePoint(const Hull2D& hull, const glm::vec2& p, float radius, float margin) {
            if (hull.count == 1) {
                const glm::vec2 d = p - hull.points[0];
                const float distance = glm::length(d);
                const glm::vec2 normal = distance > kTiny ? d / distance : glm::vec2(0.0f, -1.0f);
                return onePoint(hull.points[0], hull.radius, p, radius, normal, distance, margin);
            }
            Hull2D point;
            point.points[0] = p;
            point.count = 1;
            std::uint32_t edge = 0;
            const float distance = farthestEdge(hull, point, edge);
            float part = 0.0f;
            const glm::vec2 onEdge = closestOn({hull.points[edge], hull.next(edge)}, p, part);
            const glm::vec2 d = p - onEdge;
            const float length = glm::length(d);
            if (length > kTiny && (part <= 0.0f || part >= 1.0f) && (distance > 0.0f || hull.count == 2)) {
                return onePoint(onEdge, hull.radius, p, radius, d / length, length, margin);
            }
            const glm::vec2 normal = hull.normal(edge);
            return onePoint(p - normal * distance, hull.radius, p, radius, normal, distance, margin);
        }

    } // namespace

    // --- Hulls ---

    glm::vec2 Hull2D::normal(std::uint32_t edge) const {
        const glm::vec2 along = next(edge) - points[edge];
        const float length = glm::length(along);
        return length > kTiny ? outward(along / length) : glm::vec2(0.0f);
    }

    Rect2 Hull2D::bounds() const {
        Rect2 box{points[0], points[0]};
        for (std::uint32_t i = 1; i < count; ++i) {
            box.min = glm::min(box.min, points[i]);
            box.max = glm::max(box.max, points[i]);
        }
        box.min -= radius;
        box.max += radius;
        return box;
    }

    Hull2D Hull2D::of(const Shape2D& shape) {
        Hull2D hull;
        const float c = std::cos(shape.angle);
        const float s = std::sin(shape.angle);
        const auto placed = [&](const glm::vec2& p) {
            return shape.center + glm::vec2(c * p.x - s * p.y, s * p.x + c * p.y);
        };
        hull.center = shape.center;
        switch (shape.type) {
        case Shape2DType::Box: {
            const glm::vec2 h = shape.halfExtents;
            hull.points = {placed({-h.x, -h.y}), placed({h.x, -h.y}), placed(h), placed({-h.x, h.y})};
            hull.count = 4;
            break;
        }
        case Shape2DType::Circle:
            hull.points[0] = shape.center;
            hull.count = 1;
            hull.radius = shape.radius;
            break;
        case Shape2DType::Capsule:
            hull.points[0] = placed({0.0f, -shape.halfSegment});
            hull.points[1] = placed({0.0f, shape.halfSegment});
            hull.count = shape.halfSegment > kTiny ? 2 : 1;
            hull.radius = shape.radius;
            break;
        case Shape2DType::Polygon: {
            hull.count = std::max(shape.corners.count, 1u);
            glm::vec2 weighted(0.0f);
            float area = 0.0f;
            for (std::uint32_t i = 0; i < shape.corners.count; ++i) {
                const glm::vec2& p = shape.corners.points[i];
                const glm::vec2& q = shape.corners.points[i + 1 < shape.corners.count ? i + 1 : 0];
                hull.points[i] = placed(p);
                area += cross(p, q);
                weighted += (p + q) * cross(p, q);
            }
            if (area > 0.0f) {
                hull.center = placed(weighted / (3.0f * area));
            } else {
                hull.points[0] = shape.center;
            }
            break;
        }
        }
        return hull;
    }

    float unitInertia(const Hull2D& hull) {
        const float r = hull.radius;
        if (hull.count == 1) {
            return 0.5f * r * r;
        }
        if (hull.count == 2) {
            // A box between two half circles
            const float length = glm::length(hull.points[1] - hull.points[0]);
            const float box = 2.0f * r * length;
            const float circle = 3.14159265f * r * r;
            const float half = length * 0.5f;
            const float centroid = 4.0f * r / (3.0f * 3.14159265f); // Of a half circle, from its flat side
            const float ends = 0.5f * r * r + half * half + 2.0f * half * centroid;
            return (box * (length * length + 4.0f * r * r) / 12.0f + circle * ends) / (box + circle);
        }
        float area = 0.0f;
        float inertia = 0.0f;
        for (std::uint32_t i = 0; i < hull.count; ++i) {
            const glm::vec2 p = hull.points[i] - hull.center;
            const glm::vec2 q = hull.next(i) - hull.center;
            const float part = cross(p, q);
            area += part;
            inertia += part * (glm::dot(p, p) + glm::dot(p, q) + glm::dot(q, q));
        }
        return area > 0.0f ? inertia / (6.0f * area) : 0.0f;
    }

    Manifold2D collideHulls(const Hull2D& a, const Hull2D& b, float margin, float slop) {
        if (b.count == 1) {
            return collidePoint(a, b.points[0], b.radius, margin);
        }
        if (a.count == 1) {
            return flipped(collidePoint(b, a.points[0], a.radius, margin));
        }
        std::uint32_t edgeA = 0;
        std::uint32_t edgeB = 0;
        const float separationA = farthestEdge(a, b, edgeA);
        const float separationB = farthestEdge(b, a, edgeB);
        const float separation = std::max(separationA, separationB);
        if (separation - a.radius - b.radius > margin) {
            return {};
        }
        const bool flip = separationB > separationA + 0.1f * slop; // Of two that are alike, always the same
        const Hull2D& first = flip ? b : a;
        const Hull2D& second = flip ? a : b;
        const std::uint32_t edge = flip ? edgeB : edgeA;
        const glm::vec2 normal = first.normal(edge);
        const std::uint32_t other = facingEdge(second, -normal);
        const Segment reference{first.points[edge], first.next(edge)};
        const Segment incident{second.points[other], second.next(other)};

        // Corner against corner
        if (separation > 0.1f * slop || (a.count == 2 && b.count == 2)) {
            const Corners corners = nearestCorners(reference, incident);
            const glm::vec2 d = corners.b - corners.a;
            const float distance = glm::length(d);
            if (corners.found && distance > kTiny && glm::dot(d, normal) < kSameDirection * distance) {
                const Manifold2D manifold = onePoint(corners.a, first.radius, corners.b, second.radius,
                                                     d / distance, distance, margin);
                return flip ? flipped(manifold) : manifold;
            }
        }
        const Manifold2D manifold =
            clip(reference, normal, first.radius, incident, second.radius, margin, slop);
        return flip ? flipped(manifold) : manifold;
    }

    // --- Ground ---

    GroundEdge GroundEdge::alone(const glm::vec2& from, const glm::vec2& to, bool oneWay) {
        GroundEdge edge;
        const glm::vec2 along = (to - from) / std::max(glm::length(to - from), kTiny);
        edge.from = from;
        edge.to = to;
        edge.normal = outward(along);
        edge.normalBefore = -along;
        edge.normalAfter = along;
        edge.oneWay = oneWay;
        return edge;
    }

    float heightOver(const GroundEdge& ground, const Hull2D& body) {
        float nearest = kInfinity;
        for (std::uint32_t i = 0; i < body.count; ++i) {
            nearest = std::min(nearest, glm::dot(body.points[i] - ground.from, ground.normal));
        }
        return nearest - body.radius;
    }

    Manifold2D collideGround(const GroundEdge& ground, const Hull2D& body, float margin, float slop) {
        if (glm::dot(body.center - ground.from, ground.normal) < 0.0f) {
            return {};
        }
        const float height = heightOver(ground, body) + body.radius;
        if (height - body.radius > margin) {
            return {};
        }
        const glm::vec2 along = ground.to - ground.from;
        // A push at a corner belongs to the piece that faces it the most
        const auto isOurs = [&](const glm::vec2& normal, bool atEnd) {
            const float facing = glm::dot(normal, ground.normal);
            return atEnd ? facing >= glm::dot(normal, ground.normalAfter)
                         : facing > glm::dot(normal, ground.normalBefore);
        };
        const Segment piece{ground.from, ground.to};

        if (body.count == 1) {
            const glm::vec2 p = body.points[0];
            float part = 0.0f;
            const glm::vec2 q = closestOn(piece, p, part);
            if (part > 0.0f && part < 1.0f) {
                return onePoint(q, 0.0f, p, body.radius, ground.normal, height, margin);
            }
            const bool atEnd = part >= 1.0f;
            const glm::vec2 d = p - q;
            const float distance = glm::length(d);
            if (!(atEnd ? ground.cornerAfter : ground.cornerBefore) || distance <= kTiny ||
                !isOurs(d / distance, atEnd)) {
                return {};
            }
            return onePoint(q, 0.0f, p, body.radius, d / distance, distance, margin);
        }

        // Is it a side of the body that touches, rather than one of its corners?
        std::uint32_t side = 0;
        float farthest = -kInfinity;
        for (std::uint32_t i = 0; i < body.count; ++i) {
            const glm::vec2 normal = body.normal(i);
            const float nearest = std::min(glm::dot(ground.from - body.points[i], normal),
                                           glm::dot(ground.to - body.points[i], normal));
            if (nearest > farthest) {
                farthest = nearest;
                side = i;
            }
        }
        if (farthest - body.radius > margin) {
            return {};
        }
        const std::uint32_t facing = facingEdge(body, -ground.normal);
        if (farthest > height + 0.1f * slop) {
            const glm::vec2 normal = -body.normal(side);
            const bool atEnd = glm::dot(normal, along) > 0.0f;
            if (atEnd ? ground.cornerAfter : ground.cornerBefore) {
                if (!isOurs(normal, atEnd)) {
                    return {};
                }
                const Segment reference{body.points[side], body.next(side)};
                if (farthest > 0.1f * slop) {
                    const Corners corners = nearestCorners(piece, reference);
                    const glm::vec2 d = corners.b - corners.a;
                    const float distance = glm::length(d);
                    if (corners.found && distance > kTiny &&
                        glm::dot(d, normal) < kSameDirection * distance) {
                        return isOurs(d / distance, glm::dot(d, along) > 0.0f)
                                   ? onePoint(corners.a, 0.0f, corners.b, body.radius, d / distance, distance,
                                              margin)
                                   : Manifold2D{};
                    }
                }
                return flipped(clip(reference, -normal, body.radius, piece, 0.0f, margin, slop));
            }
        }
        const Segment incident{body.points[facing], body.next(facing)};
        if (height > 0.1f * slop) {
            const Corners corners = nearestCorners(piece, incident);
            const glm::vec2 d = corners.b - corners.a;
            const float distance = glm::length(d);
            if (corners.found && distance > kTiny && glm::dot(d, ground.normal) < kSameDirection * distance) {
                const bool atEnd = glm::dot(d, along) > 0.0f;
                if (!(atEnd ? ground.cornerAfter : ground.cornerBefore) || !isOurs(d / distance, atEnd)) {
                    return {};
                }
                return onePoint(corners.a, 0.0f, corners.b, body.radius, d / distance, distance, margin);
            }
        }
        return clip(piece, ground.normal, 0.0f, incident, body.radius, margin, slop);
    }

    void findGround(const TileCollisionMap& tiles, const Rect2& area, std::vector<GroundEdge>& edges) {
        edges.clear();
        if (!tiles.shape) {
            return;
        }
        const glm::vec2 size = glm::max(tiles.tileSize, glm::vec2(kTiny));
        const glm::ivec2 low(glm::floor(area.min / size));
        const glm::ivec2 high(glm::floor(area.max / size));

        // Heights of the solid part at both sides of a tile, of its height
        struct Fill {
            float left = 0.0f;
            float right = 0.0f;
            bool any = false; // If so, its bottom is solid
            bool full = false;
            TileCollision kind = TileCollision::Empty;
        };
        // One tile more on every side
        const int columns = high.x - low.x + 3;
        ScratchVector<Fill> fills;
        for (int y = low.y - 1; y <= high.y + 1; ++y) {
            for (int x = low.x - 1; x <= high.x + 1; ++x) {
                const TileShape shape = tiles.shape({x, y});
                Fill fill;
                fill.kind = shape.kind;
                if (shape.kind == TileCollision::Solid) {
                    fill.left = fill.right = 1.0f;
                } else if (shape.kind == TileCollision::Slope) {
                    fill.left = std::clamp(shape.leftHeight, 0.0f, 1.0f);
                    fill.right = std::clamp(shape.rightHeight, 0.0f, 1.0f);
                }
                fill.any = fill.left > 0.0f || fill.right > 0.0f;
                fill.full = fill.left >= 1.0f && fill.right >= 1.0f;
                fills->push_back(fill);
            }
        }
        const auto fillOf = [&](int x, int y) -> const Fill& {
            return (*fills)[static_cast<std::size_t>((y - low.y + 1) * columns + (x - low.x + 1))];
        };
        const auto add = [&](const glm::vec2& from, const glm::vec2& to, bool oneWay) {
            edges.push_back(GroundEdge::alone(from * size, to * size, oneWay));
        };
        // Pieces in a row are one
        const auto extend = [&](std::size_t first, const glm::vec2& from, const glm::vec2& to, bool oneWay,
                                bool backwards) {
            if (edges.size() > first && edges.back().oneWay == oneWay) {
                GroundEdge& last = edges.back();
                if (!backwards && last.to == from * size) {
                    last.to = to * size;
                    return;
                }
                if (backwards && last.from == to * size) {
                    last.from = from * size;
                    return;
                }
            }
            add(from, to, oneWay);
        };

        for (int y = low.y; y <= high.y + 1; ++y) {
            // The line between the row above and this one
            std::size_t first = edges.size();
            const float fy = static_cast<float>(y);
            for (int x = low.x; x <= high.x; ++x) {
                const float fx = static_cast<float>(x);
                const Fill& lower = fillOf(x, y);
                const Fill& upper = fillOf(x, y - 1);
                if (lower.full && !upper.any) {
                    extend(first, {fx, fy}, {fx + 1.0f, fy}, false, false);
                } else if (!upper.any &&
                           (lower.kind == TileCollision::OneWay ||
                            (lower.kind == TileCollision::Ladder && upper.kind != TileCollision::Ladder))) {
                    extend(first, {fx, fy}, {fx + 1.0f, fy}, true, false);
                }
            }
            first = edges.size();
            for (int x = low.x; x <= high.x; ++x) {
                const float fx = static_cast<float>(x);
                if (fillOf(x, y - 1).any && !fillOf(x, y).full) {
                    extend(first, {fx + 1.0f, fy}, {fx, fy}, false, true);
                }
            }
        }
        for (int x = low.x; x <= high.x + 1; ++x) {
            // The line between the column on the left and this one
            const float fx = static_cast<float>(x);
            std::size_t first = edges.size();
            for (int y = low.y; y <= high.y; ++y) {
                const float bottom = static_cast<float>(y) + 1.0f;
                const float left = fillOf(x - 1, y).right;
                const float right = fillOf(x, y).left;
                if (left > right) {
                    extend(first, {fx, bottom - left}, {fx, bottom - right}, false, false);
                }
            }
            first = edges.size();
            for (int y = low.y; y <= high.y; ++y) {
                const float bottom = static_cast<float>(y) + 1.0f;
                const float left = fillOf(x - 1, y).right;
                const float right = fillOf(x, y).left;
                if (right > left) {
                    extend(first, {fx, bottom - left}, {fx, bottom - right}, false, true);
                }
            }
        }
        for (int y = low.y; y <= high.y; ++y) {
            for (int x = low.x; x <= high.x; ++x) {
                const Fill& fill = fillOf(x, y);
                if (fill.any && !fill.full) {
                    const float fx = static_cast<float>(x);
                    const float bottom = static_cast<float>(y) + 1.0f;
                    add({fx, bottom - fill.left}, {fx + 1.0f, bottom - fill.right}, false);
                }
            }
        }

        // Who comes after whom. Going straight on wins, for platforms at the level of the floor.
        const float near = 1e-3f * std::min(size.x, size.y);
        const auto meet = [&](const glm::vec2& a, const glm::vec2& b) {
            return std::abs(a.x - b.x) < near && std::abs(a.y - b.y) < near;
        };
        for (std::size_t i = 0; i < edges.size(); ++i) {
            for (std::size_t j = 0; j < edges.size();) {
                GroundEdge& edge = edges[i];
                const GroundEdge& other = edges[j];
                if (i == j || other.oneWay != edge.oneWay || !meet(edge.to, other.from) ||
                    glm::dot(edge.normal, other.normal) < kSameDirection) {
                    ++j;
                    continue;
                }
                edge.to = other.to; // Slopes of several tiles
                edges.erase(edges.begin() + static_cast<std::ptrdiff_t>(j));
                if (j < i) {
                    --i;
                }
                j = 0;
            }
        }
        for (GroundEdge& edge : edges) {
            float straightest = -2.0f;
            for (const GroundEdge& other : edges) {
                if (&other == &edge || !meet(edge.to, other.from)) {
                    continue;
                }
                const float straight = glm::dot(edge.normal, other.normal);
                if (straight > straightest) {
                    straightest = straight;
                    edge.normalAfter = other.normal;
                    edge.cornerAfter = straight < kSameDirection && cross(edge.normal, other.normal) > 0.0f;
                }
            }
            straightest = -2.0f;
            for (const GroundEdge& other : edges) {
                if (&other == &edge || !meet(edge.from, other.to)) {
                    continue;
                }
                const float straight = glm::dot(edge.normal, other.normal);
                if (straight > straightest) {
                    straightest = straight;
                    edge.normalBefore = other.normal;
                    edge.cornerBefore = straight < kSameDirection && cross(other.normal, edge.normal) > 0.0f;
                }
            }
        }
    }

    // --- Queries ---

    bool overlapHulls(const Hull2D& a, const Hull2D& b, Contact2D* contact) {
        const Manifold2D manifold = collideHulls(a, b, 0.0f, 0.0f);
        float depth = 0.0f;
        for (std::uint32_t i = 0; i < manifold.count; ++i) {
            depth = std::max(depth, -manifold.points[i].separation);
        }
        if (depth <= 0.0f) {
            return false;
        }
        if (contact) {
            contact->normal = manifold.normal;
            contact->depth = depth;
        }
        return true;
    }

    std::optional<float> raycastHull(const Hull2D& hull, const glm::vec2& origin, const glm::vec2& direction,
                                     float maxDistance, glm::vec2* normal) {
        const Manifold2D inside = collidePoint(hull, origin, 0.0f, 0.0f);
        if (inside.count > 0) {
            if (normal) *normal = -direction;
            return 0.0f;
        }
        std::optional<float> best;
        const auto consider = [&](float distance, const glm::vec2& n) {
            if (distance >= 0.0f && distance <= maxDistance && (!best || distance < *best)) {
                best = distance;
                if (normal) *normal = n;
            }
        };
        for (std::uint32_t i = 0; i < hull.count; ++i) {
            if (hull.count > 1) {
                const glm::vec2 n = hull.normal(i);
                const glm::vec2 from = hull.points[i] + n * hull.radius;
                const glm::vec2 along = hull.next(i) - hull.points[i];
                const float towards = glm::dot(direction, n);
                if (towards < 0.0f) {
                    const float distance = glm::dot(from - origin, n) / towards;
                    const float part = glm::dot(origin + direction * distance - from, along);
                    if (part >= 0.0f && part <= glm::dot(along, along)) {
                        consider(distance, n);
                    }
                }
            }
            if (hull.radius > 0.0f) {
                const glm::vec2 m = origin - hull.points[i];
                const float b = glm::dot(m, direction);
                const float inner = b * b - glm::dot(m, m) + hull.radius * hull.radius;
                if (b < 0.0f && inner >= 0.0f) {
                    const float distance = -b - std::sqrt(inner);
                    consider(distance, (m + direction * distance) / hull.radius);
                }
            }
        }
        return best;
    }

} // namespace mge
