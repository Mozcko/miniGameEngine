#include <mge/physics/TileCollision2D.h>

#include <mge/core/2d/Tilemap.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace mge {

    namespace {
        // Everything below works in tile units (tile size 1); moveBox2D/raycastTiles convert.
        constexpr float kEdge = 1e-5f;      // Box edges exactly on a tile border don't touch that tile
        constexpr float kTolerance = 1e-3f; // Faces this far behind the leading edge still count
        constexpr int kMaxSpan = 1 << 16;   // Tiles scanned along one sweep (absurd deltas are clamped)
        constexpr int kMaxRaySteps = 4096;

        int floorInt(float v) {
            return static_cast<int>(std::floor(v));
        }

        struct Grid {
            const TileShapeQuery& query;
            TileShape at(int x, int y) const { return query ? query({x, y}) : TileShape{}; }
            bool solid(int x, int y) const { return at(x, y).kind == TileCollision::Solid; }
            // One-way floors: one-way tiles and the top rung of a ladder
            bool oneWayTop(int x, int y) const {
                const TileShape s = at(x, y);
                if (s.kind == TileCollision::OneWay) return true;
                return s.kind == TileCollision::Ladder && at(x, y - 1).kind != TileCollision::Ladder;
            }
        };

        int firstRow(const Rect2& b) {
            return floorInt(b.min.y + kEdge);
        }
        int lastRow(const Rect2& b) {
            return floorInt(b.max.y - kEdge);
        }
        int firstCol(const Rect2& b) {
            return floorInt(b.min.x + kEdge);
        }
        int lastCol(const Rect2& b) {
            return floorInt(b.max.x - kEdge);
        }

        bool rowRangeHasSolid(const Grid& grid, int col, int row0, int row1) {
            for (int r = row0; r <= row1; ++r)
                if (grid.solid(col, r)) return true;
            return false;
        }

        bool colRangeHasSolid(const Grid& grid, int row, int col0, int col1) {
            for (int c = col0; c <= col1; ++c)
                if (grid.solid(c, row)) return true;
            return false;
        }

        // Allowed horizontal displacement (same sign as dx, |result| <= |dx|) against solid tiles
        float sweepX(const Grid& grid, const Rect2& b, float dx, float skin, bool& hit) {
            hit = false;
            if (dx == 0.0f) return 0.0f;
            if (b.max.y - b.min.y <= 2.0f * kEdge) return dx; // Probe raised above the whole box
            const int row0 = firstRow(b);
            const int row1 = lastRow(b);
            if (dx > 0.0f) {
                const float e = b.max.x;
                const int c0 = floorInt(e - kTolerance);
                const int c1 = std::min(floorInt(e + dx + skin), c0 + kMaxSpan);
                for (int c = c0; c <= c1; ++c) {
                    if (float(c) < e - kTolerance) continue; // Already overlapping it: may move out
                    if (rowRangeHasSolid(grid, c, row0, row1)) {
                        hit = float(c) < e + dx + skin;
                        if (hit) return std::clamp(float(c) - e - skin, 0.0f, dx);
                        break;
                    }
                }
            } else {
                const float e = b.min.x;
                const int c0 = floorInt(e + kTolerance) - 1;
                const int c1 = std::max(floorInt(e + dx - skin) - 1, c0 - kMaxSpan);
                for (int c = c0; c >= c1; --c) {
                    const float face = float(c + 1);
                    if (face > e + kTolerance) continue;
                    if (rowRangeHasSolid(grid, c, row0, row1)) {
                        hit = face > e + dx - skin;
                        if (hit) return std::clamp(face - e + skin, dx, 0.0f);
                        break;
                    }
                }
            }
            return dx;
        }

        // Allowed upward displacement (dy < 0) against the bottom faces of solid tiles
        float sweepUp(const Grid& grid, const Rect2& b, float dy, float skin, bool& hit) {
            hit = false;
            if (dy >= 0.0f) return dy;
            const float e = b.min.y;
            const int col0 = firstCol(b);
            const int col1 = lastCol(b);
            const int r0 = floorInt(e + kTolerance) - 1;
            const int r1 = std::max(floorInt(e + dy - skin) - 1, r0 - kMaxSpan);
            for (int r = r0; r >= r1; --r) {
                const float face = float(r + 1);
                if (face > e + kTolerance) continue;
                if (colRangeHasSolid(grid, r, col0, col1)) {
                    hit = face > e + dy - skin;
                    if (hit) return std::clamp(face - e + skin, dy, 0.0f);
                    break;
                }
            }
            return dy;
        }

        bool overlapsSolidLocal(const Grid& grid, const Rect2& b) {
            for (int r = firstRow(b); r <= lastRow(b); ++r)
                if (colRangeHasSolid(grid, r, firstCol(b), lastCol(b))) return true;
            return false;
        }

        struct Ground {
            bool found = false;
            float y = 0.0f; // Surface height (tile units, y down)
            bool slope = false;
            glm::vec2 normal{0.0f, -1.0f};
        };

        // First floor at or below `bottom` (within `range`) under the box: slopes are sampled under the box
        // centre and replace the other columns of the same row; solid and one-way tops under any
        // column. Surfaces above bottom − tolerance are ignored (the box is inside them and may move out).
        Ground findGround(const Grid& grid, const Rect2& b, float bottom, float range, bool dropThrough) {
            Ground g;
            const int col0 = firstCol(b);
            const int col1 = lastCol(b);
            const float cxf = (b.min.x + b.max.x) * 0.5f;
            const int cx = floorInt(cxf);
            const float fx = cxf - float(cx);
            const int r0 = floorInt(bottom - kTolerance);
            const int r1 = std::min(floorInt(bottom + range), r0 + kMaxSpan);
            for (int r = r0; r <= r1; ++r) {
                const TileShape centre = grid.at(cx, r);
                if (centre.kind == TileCollision::Slope) {
                    const float y = float(r) + 1.0f - centre.heightAt(fx);
                    if (y >= bottom - kTolerance && y <= bottom + range) {
                        g.found = true;
                        g.y = y;
                        g.slope = centre.leftHeight != centre.rightHeight;
                        g.normal = glm::normalize(glm::vec2(centre.leftHeight - centre.rightHeight, -1.0f));
                        return g;
                    }
                    continue; // The slope governs its row: the box corners may overlap the tiles beside it
                }
                const float y = float(r);
                if (y < bottom - kTolerance || y > bottom + range) continue;
                for (int c = col0; c <= col1; ++c) {
                    if (grid.solid(c, r) || (!dropThrough && grid.oneWayTop(c, r))) {
                        g.found = true;
                        g.y = y;
                        return g;
                    }
                }
            }
            return g;
        }

        Rect2 translated(Rect2 b, const glm::vec2& d) {
            b.min += d;
            b.max += d;
            return b;
        }

        // Moves in tile units
        MoveResult2D moveTiles(const Grid& grid, const Rect2& box, const glm::vec2& delta,
                               const MoveOptions2D& opt, float stepHeight, float snapDistance) {
            MoveResult2D res;
            Rect2 b = box;
            const float skin = std::max(opt.skin, 0.0f);

            // --- X (with step-up onto ledges and slopes) ---
            if (delta.x != 0.0f) {
                const float step = opt.grounded ? std::max(stepHeight, 0.0f) : 0.0f;
                bool hit = false;
                Rect2 probe = b;
                probe.max.y = std::max(probe.min.y, probe.max.y - step);
                float dx = sweepX(grid, probe, delta.x, skin, hit);
                Rect2 moved = translated(b, {dx, 0.0f});
                // Lift onto whatever floor the box now overlaps (slopes rise at most 1 per unit moved)
                const float maxLift = step + std::abs(dx) + kTolerance;
                const Ground g = findGround(grid, moved, moved.max.y - maxLift, maxLift, opt.dropThrough);
                bool lifted = false;
                if (g.found && g.y < moved.max.y - skin) {
                    const float lift = moved.max.y - (g.y - skin);
                    bool ceiling = false;
                    if (sweepUp(grid, moved, -lift, 0.0f, ceiling) == -lift && !ceiling) {
                        moved = translated(moved, {0.0f, -lift});
                        res.moved.y -= lift;
                        res.stepped = true;
                        lifted = true;
                    }
                }
                if (!lifted && step > 0.0f && overlapsSolidLocal(grid, moved)) {
                    // The raised probe got past a ledge the box can't climb: sweep the full box instead
                    dx = sweepX(grid, b, delta.x, skin, hit);
                    moved = translated(b, {dx, 0.0f});
                }
                b = moved;
                res.moved.x = dx;
                res.hitRight = hit && delta.x > 0.0f;
                res.hitLeft = hit && delta.x < 0.0f;
            }

            // --- Y ---
            if (delta.y < 0.0f) {
                bool hit = false;
                const float dy = sweepUp(grid, b, delta.y, skin, hit);
                b = translated(b, {0.0f, dy});
                res.moved.y += dy;
                res.hitCeiling = hit;
            } else if (delta.y > 0.0f) {
                const float bottom = b.max.y;
                const Ground g = findGround(grid, b, bottom, delta.y + skin, opt.dropThrough);
                float dy = delta.y;
                if (g.found && g.y < bottom + delta.y + skin) {
                    dy = std::clamp(g.y - bottom - skin, 0.0f, delta.y);
                    res.grounded = true;
                    res.onSlope = g.slope;
                    res.groundNormal = g.normal;
                }
                b = translated(b, {0.0f, dy});
                res.moved.y += dy;
            }

            // --- Snap down (walking down slopes and steps) ---
            if (opt.grounded && !res.grounded && delta.y >= 0.0f && snapDistance > 0.0f) {
                const Ground g = findGround(grid, b, b.max.y, snapDistance + skin, opt.dropThrough);
                if (g.found) {
                    const float dy = std::max(g.y - b.max.y - skin, 0.0f);
                    b = translated(b, {0.0f, dy});
                    res.moved.y += dy;
                    res.grounded = true;
                    res.snapped = true;
                    res.onSlope = g.slope;
                    res.groundNormal = g.normal;
                }
            }
            if (res.stepped && !res.grounded) {
                // Lifted onto a floor: still standing on it
                const Ground g = findGround(grid, b, b.max.y, 2.0f * skin + kTolerance, opt.dropThrough);
                if (g.found) {
                    res.grounded = true;
                    res.onSlope = g.slope;
                    res.groundNormal = g.normal;
                }
            }
            res.box = b;
            return res;
        }
    } // namespace

    TileCollisionMap tileCollisionFromTilemap(const Tilemap& map, int layer,
                                              std::function<TileShape(std::uint32_t tileId)> shapeOf,
                                              TileShape outside) {
        TileCollisionMap result;
        result.tileSize = glm::vec2(map.tileSize());
        result.shape = [&map, layer, shapeOf = std::move(shapeOf), outside](const glm::ivec2& tile) {
            if (!map.inBounds(tile)) return outside;
            const TileId id = map.get(layer, tile);
            return id == 0 || !shapeOf ? TileShape{} : shapeOf(id);
        };
        return result;
    }

    MoveResult2D moveBox2D(const Rect2& box, const glm::vec2& delta, const TileCollisionMap& map,
                           const MoveOptions2D& options) {
        const glm::vec2 ts = glm::max(map.tileSize, glm::vec2(1e-6f));
        const Grid grid{map.shape};
        Rect2 local{box.min / ts, box.max / ts};
        MoveResult2D res = moveTiles(grid, local, delta / ts, options, options.stepHeight / ts.y,
                                     options.snapDistance / ts.y);
        res.box = Rect2{res.box.min * ts, res.box.max * ts};
        res.moved *= ts;
        if (res.onSlope) res.groundNormal = glm::normalize(res.groundNormal / ts); // Normals scale inversely
        return res;
    }

    bool overlapsSolidTiles(const Rect2& box, const TileCollisionMap& map) {
        const glm::vec2 ts = glm::max(map.tileSize, glm::vec2(1e-6f));
        const Rect2 b{box.min / ts, box.max / ts};
        return overlapsSolidLocal(Grid{map.shape}, b);
    }

    bool overlapsTileKind(const Rect2& box, const TileCollisionMap& map, TileCollision kind) {
        const glm::vec2 ts = glm::max(map.tileSize, glm::vec2(1e-6f));
        const Rect2 b{box.min / ts, box.max / ts};
        const Grid grid{map.shape};
        for (int r = firstRow(b); r <= lastRow(b); ++r)
            for (int c = firstCol(b); c <= lastCol(b); ++c)
                if (grid.at(c, r).kind == kind) return true;
        return false;
    }

    std::optional<TileRayHit> raycastTiles(const TileCollisionMap& map, const glm::vec2& origin,
                                           const glm::vec2& direction, float maxDistance,
                                           const TileRayOptions& options) {
        const float len = glm::length(direction);
        if (!(len > 0.0f) || !(maxDistance >= 0.0f)) return std::nullopt;
        const glm::vec2 dir = direction / len;
        const glm::vec2 ts = glm::max(map.tileSize, glm::vec2(1e-6f));
        const Grid grid{map.shape};

        glm::ivec2 cell(floorInt(origin.x / ts.x), floorInt(origin.y / ts.y));
        const glm::ivec2 step(dir.x > 0.0f ? 1 : -1, dir.y > 0.0f ? 1 : -1);
        constexpr float kInf = std::numeric_limits<float>::infinity();
        auto boundary = [&](int axis) {
            const float next = float(cell[axis] + (step[axis] > 0 ? 1 : 0)) * ts[axis];
            return dir[axis] != 0.0f ? (next - origin[axis]) / dir[axis] : kInf;
        };
        glm::vec2 tMax(boundary(0), boundary(1));
        const glm::vec2 tDelta(dir.x != 0.0f ? ts.x / std::abs(dir.x) : kInf,
                               dir.y != 0.0f ? ts.y / std::abs(dir.y) : kInf);
        float tEnter = 0.0f;
        int enteredAxis = -1; // -1 = the start cell

        for (int i = 0; i < kMaxRaySteps && tEnter <= maxDistance; ++i) {
            const float tExit = std::min(tMax.x, tMax.y);
            const TileShape s = grid.at(cell.x, cell.y);
            TileRayHit hit;
            hit.tile = cell;
            hit.shape = s;
            if (s.kind == TileCollision::Solid) {
                hit.distance = tEnter;
                hit.point = origin + dir * tEnter;
                if (enteredAxis < 0)
                    hit.normal = -dir;
                else
                    hit.normal[enteredAxis] = -float(step[enteredAxis]);
                return hit;
            }
            if (options.oneWay && enteredAxis == 1 && step.y > 0 && grid.oneWayTop(cell.x, cell.y)) {
                hit.distance = tEnter;
                hit.point = origin + dir * tEnter;
                hit.normal = {0.0f, -1.0f};
                return hit;
            }
            if (options.slopes && s.kind == TileCollision::Slope) {
                // Surface segment from p0 (left edge) to p1 (right edge)
                const glm::vec2 p0(float(cell.x) * ts.x, (float(cell.y) + 1.0f - s.leftHeight) * ts.y);
                const glm::vec2 p1(float(cell.x + 1) * ts.x, (float(cell.y) + 1.0f - s.rightHeight) * ts.y);
                const glm::vec2 t = p1 - p0;
                const glm::vec2 n = glm::normalize(glm::vec2(t.y, -t.x)); // Points up (−y)
                const float denom = glm::dot(dir, n);
                if (denom < 0.0f) { // Only from above
                    const float tHit = glm::dot(p0 - origin, n) / denom;
                    if (tHit >= tEnter - 1e-5f && tHit <= tExit + 1e-5f && tHit >= 0.0f &&
                        tHit <= maxDistance) {
                        hit.distance = tHit;
                        hit.point = origin + dir * tHit;
                        hit.normal = n;
                        return hit;
                    }
                }
            }
            const int axis = tMax.x < tMax.y ? 0 : 1;
            tEnter = tMax[axis];
            tMax[axis] += tDelta[axis];
            cell[axis] += step[axis];
            enteredAxis = axis;
        }
        return std::nullopt;
    }

} // namespace mge
