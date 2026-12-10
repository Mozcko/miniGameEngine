#include "Action2D.h"

#include <mge/core/serial/SaveFile.h>

#include <algorithm>
#include <cmath>

namespace action2d {

    namespace {
        bool overlaps(const mge::Rect2& a, const mge::Rect2& b) {
            return a.min.x < b.max.x && a.max.x > b.min.x && a.min.y < b.max.y && a.max.y > b.min.y;
        }

        Room makeRoom(std::string name, const std::array<const char*, kRoomHeight>& text) {
            Room room;
            room.name = std::move(name);
            for (int y = 0; y < kRoomHeight; ++y) {
                std::string row = text[std::size_t(y)];
                for (int x = 0; x < kRoomWidth; ++x) {
                    const glm::vec2 centre{float(x) + 0.5f, float(y) + 0.5f};
                    switch (row[std::size_t(x)]) {
                    case 'P': room.spawn = centre; break;
                    case 'S': room.savePoints.push_back(centre); break;
                    case 'A': room.dashPickups.push_back(centre); break;
                    case 'w':
                    case 'f':
                    case 'B': room.enemies.emplace_back(row[std::size_t(x)], centre); break;
                    default: continue;
                    }
                    row[std::size_t(x)] = '.';
                }
                room.rows[std::size_t(y)] = row;
            }
            return room;
        }

        // Exits: runs of open (or gate) tiles on the left / right edges
        void findExits(Room& room) {
            for (const int side : {-1, 1}) {
                const int x = side < 0 ? 0 : kRoomWidth - 1;
                int start = -1;
                for (int y = 0; y <= kRoomHeight; ++y) {
                    const bool open = y < kRoomHeight && room.rows[std::size_t(y)][std::size_t(x)] != '#';
                    if (open && start < 0) start = y;
                    if (!open && start >= 0) {
                        room.exits.push_back({side, start, y - 1, -1});
                        start = -1;
                    }
                }
            }
        }
    } // namespace

    Tile Room::tile(int x, int y, bool hasDash) const {
        if (x < 0 || x >= kRoomWidth || y < 0 || y >= kRoomHeight) return Tile::Empty; // Open edges: exits
        switch (rows[std::size_t(y)][std::size_t(x)]) {
        case '#': return Tile::Solid;
        case '=': return Tile::OneWay;
        case 'G': return hasDash ? Tile::Empty : Tile::Gate;
        default: return Tile::Empty;
        }
    }

    const std::array<Room, kRoomCount>& rooms() {
        static const std::array<Room, kRoomCount> kRooms = [] {
            std::array<Room, kRoomCount> r{
                makeRoom("Start", {"################################", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#.........======...............#",
                                   "#..............................#", "#..............................#",
                                   "#.....................======....", "#...............................",
                                   "#..P.....S......................", "################################"}),
                makeRoom("Hall", {"################################", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#...............................", "#...............................",
                                  "#...............................", "#.......................===#####",
                                  "#..............................#", "#...................====.......#",
                                  "#..............................#", "#.............====.............#",
                                  "...............................G", "........====...................G",
                                  "......w.............w..........G", "################################"}),
                makeRoom("Shrine", {"################################", "#..............................#",
                                    "#..............................#", "#..............................#",
                                    "#..............................#", "#..............................#",
                                    "...................f...........#", "...............................#",
                                    "...............................#", "#####..........................#",
                                    "#.........................f....#", "#.....=====....................#",
                                    "#..............................#", "#...........=====..............#",
                                    "#..............................#", "#.................=====........#",
                                    "#..........................A...#", "################################"}),
                makeRoom("Cave", {"################################", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#..............................#", "#..............................#",
                                  "#.............f................#", "#.........====.......====......#",
                                  "#..............................#", "#..............................#",
                                  "................................", "................................",
                                  ".........w..........w...........", "################################"}),
                makeRoom("Arena", {"################################", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#.....======..........======...#",
                                   "#..............................#", "#..............................#",
                                   "#..............................#", "#..............................#",
                                   "...............................#", "...............................#",
                                   "..............B.............S..#", "################################"})};
            for (Room& room : r) findExits(room);
            // Connections: Start ⇄ Hall (floor), Hall ⇄ Shrine (upper), Hall ⇄ Cave (floor, behind the gate),
            // Cave ⇄ Arena (floor)
            auto link = [&](int a, int side, int rowMin, int b) {
                for (Exit& e : r[std::size_t(a)].exits)
                    if (e.side == side && e.rowMin <= rowMin && e.rowMax >= rowMin) e.room = b;
            };
            link(0, 1, 14, 1);
            link(1, -1, 14, 0);
            link(1, 1, 6, 2);
            link(2, -1, 6, 1);
            link(1, 1, 14, 3);
            link(3, -1, 14, 1);
            link(3, 1, 14, 4);
            link(4, -1, 14, 3);
            return r;
        }();
        return kRooms;
    }

    // --- Save state ---

    mge::json::Value SaveState::toJson() const {
        mge::json::Value::Object o;
        o["room"] = room;
        o["x"] = double(position.x);
        o["y"] = double(position.y);
        o["dash"] = hasDash;
        o["boss"] = bossDefeated;
        mge::json::Value::Array v;
        for (bool b : visited) v.emplace_back(b);
        o["visited"] = std::move(v);
        return o;
    }

    bool SaveState::fromJson(const mge::json::Value& value, SaveState& out) {
        if (!value.isObject() || !value["room"].isNumber()) return false;
        SaveState s;
        s.room = value.integer("room");
        if (s.room < 0 || s.room >= kRoomCount) return false;
        s.position = {float(value.number("x")), float(value.number("y"))};
        s.hasDash = value.boolean("dash");
        s.bossDefeated = value.boolean("boss");
        const mge::json::Value& v = value["visited"];
        for (std::size_t i = 0; i < s.visited.size() && i < v.size(); ++i) s.visited[i] = v[i].asBool();
        out = s;
        return true;
    }

    // --- Game ---

    Game::Game() {
        mge::KinematicSettings2D settings;
        settings.size = {0.7f, 0.9f};
        settings.runSpeed = 7.5f;
        settings.jumpSpeed = 13.5f;
        settings.coyoteTime = 0.1f;
        settings.jumpBufferTime = 0.1f;
        settings.dashSpeed = 22.0f;
        settings.dashTime = 0.16f;
        m_player = mge::KinematicController2D(settings);
        m_collision.shape = [this](const glm::ivec2& t) {
            switch (currentRoom().tile(t.x, t.y, m_hasDash)) {
            case Tile::Solid:
            case Tile::Gate: return mge::TileShape::solid();
            case Tile::OneWay: return mge::TileShape::oneWay();
            default: return mge::TileShape::empty();
            }
        };
        applyAbilities();
        enterRoom(0, rooms()[0].spawn - glm::vec2(0.0f, 0.45f));
    }

    void Game::applyAbilities() {
        m_player.settings.airDashes = m_hasDash ? 1 : 0;
    }

    void Game::teleport(int room, const glm::vec2& position) {
        enterRoom(room, position);
    }

    void Game::enterRoom(int room, const glm::vec2& position) {
        const bool changed = room != m_room || m_enemies.empty();
        m_room = room;
        m_visited[std::size_t(room)] = true;
        m_player.teleport(position - m_player.settings.size * 0.5f);
        if (changed) spawnEnemies();
    }

    void Game::spawnEnemies() {
        m_enemies.clear();
        for (const auto& [kind, centre] : currentRoom().enemies) {
            Enemy e;
            e.kind = kind == 'w' ? EnemyKind::Walker : kind == 'f' ? EnemyKind::Flyer : EnemyKind::Boss;
            if (e.kind == EnemyKind::Boss && m_bossDefeated) continue;
            e.size = e.kind == EnemyKind::Boss ? glm::vec2(1.8f, 1.8f) : glm::vec2(0.8f, 0.8f);
            e.health = e.kind == EnemyKind::Walker ? 2 : e.kind == EnemyKind::Flyer ? 1 : 8;
            e.position = centre + glm::vec2(-e.size.x * 0.5f, 0.5f - e.size.y); // Feet on the tile bottom
            e.home = e.position;
            e.timer = 1.0f;
            m_enemies.push_back(e);
        }
    }

    mge::Rect2 Game::attackBox() const {
        const mge::Rect2 box = m_player.box();
        const float reach = 1.1f;
        if (m_player.facing() > 0)
            return {{box.max.x, box.min.y - 0.1f}, {box.max.x + reach, box.max.y + 0.1f}};
        return {{box.min.x - reach, box.min.y - 0.1f}, {box.min.x, box.max.y + 0.1f}};
    }

    bool Game::nearSavePoint() const {
        const glm::vec2 c = m_player.box().center();
        return std::any_of(currentRoom().savePoints.begin(), currentRoom().savePoints.end(),
                           [&](const glm::vec2& s) { return glm::length(s - c) < 1.2f; });
    }

    void Game::hurtPlayer(int damage, float fromX) {
        if (m_invulnerable > 0.0f || dead()) return;
        m_health = std::max(0, m_health - damage);
        m_invulnerable = 1.0f;
        const float away = m_player.box().center().x < fromX ? -1.0f : 1.0f;
        m_player.setVelocity({away * 9.0f, -8.0f});
        m_events.push_back(
            {m_health > 0 ? EventKind::PlayerHurt : EventKind::PlayerDied, m_player.box().center()});
    }

    void Game::checkExits() {
        const mge::Rect2 box = m_player.box();
        const float cx = box.center().x;
        int side = 0;
        if (cx < 0.0f) side = -1;
        if (cx > float(kRoomWidth)) side = 1;
        if (side == 0) return;
        const int row = int(std::floor(box.center().y));
        for (const Exit& e : currentRoom().exits) {
            if (e.side != side || e.room < 0 || row < e.rowMin - 1 || row > e.rowMax + 1) continue;
            const float x = side > 0 ? 0.6f : float(kRoomWidth) - 0.6f;
            enterRoom(e.room, {x, box.center().y});
            m_events.push_back({EventKind::RoomChanged, m_player.box().center()});
            return;
        }
        // No exit there (shouldn't happen with closed walls): keep the player inside
        enterRoom(m_room, {std::clamp(cx, 0.6f, float(kRoomWidth) - 0.6f), box.center().y});
    }

    void Game::updateEnemies() {
        const mge::Rect2 playerBox = m_player.box();
        const glm::vec2 playerCentre = playerBox.center();
        auto solidAt = [&](float x, float y) {
            const Tile t = currentRoom().tile(int(std::floor(x)), int(std::floor(y)), m_hasDash);
            return t == Tile::Solid || t == Tile::Gate || (x < 0.0f || x >= float(kRoomWidth));
        };
        for (Enemy& e : m_enemies) {
            if (!e.alive()) continue;
            e.hurt = std::max(0.0f, e.hurt - kStep);
            e.timer -= kStep;
            switch (e.kind) {
            case EnemyKind::Walker: {
                // Patrol: turn at walls and ledges
                const float speed = 2.0f;
                const float aheadX = e.direction > 0 ? e.position.x + e.size.x + 0.05f : e.position.x - 0.05f;
                const float feetY = e.position.y + e.size.y;
                if (solidAt(aheadX, feetY - 0.1f) || !solidAt(aheadX, feetY + 0.1f))
                    e.direction = -e.direction;
                e.position.x += float(e.direction) * speed * kStep;
                break;
            }
            case EnemyKind::Flyer: {
                // Hover near home, swoop at the player when close
                const glm::vec2 toPlayer = playerCentre - e.center();
                glm::vec2 target =
                    e.home + glm::vec2(std::sin(e.timer * 1.5f) * 2.0f, std::cos(e.timer * 2.0f) * 0.5f);
                if (glm::length(toPlayer) < 7.0f) target = playerCentre - e.size * 0.5f;
                e.velocity += (target - e.position) * 4.0f * kStep;
                e.velocity *= 0.92f;
                e.position += e.velocity * kStep;
                e.direction = toPlayer.x >= 0.0f ? 1 : -1;
                break;
            }
            case EnemyKind::Boss: {
                // Jumps at the player every 1.6 s, faster when hurt
                e.velocity.y = std::min(e.velocity.y + 35.0f * kStep, 20.0f);
                const bool grounded =
                    solidAt(e.center().x, e.position.y + e.size.y + 0.05f) && e.velocity.y >= 0.0f;
                if (grounded) {
                    e.velocity.x = 0.0f;
                    e.velocity.y = 0.0f;
                    e.position.y = std::floor(e.position.y + e.size.y + 0.05f) - e.size.y;
                    if (e.timer <= 0.0f && glm::length(playerCentre - e.center()) < 16.0f) {
                        e.direction = playerCentre.x > e.center().x ? 1 : -1;
                        e.velocity = {float(e.direction) * 8.0f, -13.0f};
                        e.timer = e.health > 4 ? 1.6f : 1.0f;
                    }
                }
                glm::vec2 next = e.position + e.velocity * kStep;
                const float side = e.velocity.x > 0.0f ? next.x + e.size.x : next.x;
                if (solidAt(side, e.center().y)) {
                    next.x = e.position.x;
                    e.velocity.x = -e.velocity.x * 0.3f;
                }
                if (e.velocity.y < 0.0f && solidAt(e.center().x, next.y)) {
                    next.y = e.position.y;
                    e.velocity.y = 0.0f;
                }
                if (e.velocity.y > 0.0f && solidAt(e.center().x, next.y + e.size.y)) {
                    next.y = std::floor(next.y + e.size.y) - e.size.y;
                    e.velocity.y = 0.0f;
                }
                e.position = next;
                break;
            }
            }
            // Contact damage
            const mge::Rect2 box{e.position, e.position + e.size};
            if (overlaps(box, playerBox)) hurtPlayer(e.kind == EnemyKind::Boss ? 2 : 1, e.center().x);
            // The player's attack
            if (attacking() && e.hurt <= 0.0f && overlaps(box, attackBox())) {
                --e.health;
                e.hurt = 0.3f;
                e.position.x += float(m_player.facing()) * (e.kind == EnemyKind::Boss ? 0.3f : 0.8f);
                m_events.push_back({EventKind::Hit, e.center()});
                if (!e.alive()) {
                    m_events.push_back({EventKind::EnemyKilled, e.center()});
                    if (e.kind == EnemyKind::Boss) {
                        m_bossDefeated = true;
                        m_events.push_back({EventKind::BossDefeated, e.center()});
                    }
                }
            }
        }
    }

    void Game::step(const Input& input) {
        if (dead()) return;
        m_invulnerable = std::max(0.0f, m_invulnerable - kStep);
        m_attackTime = std::max(0.0f, m_attackTime - kStep);
        m_attackCooldown = std::max(0.0f, m_attackCooldown - kStep);
        if (input.attack && m_attackCooldown <= 0.0f) {
            m_attackTime = 0.18f;
            m_attackCooldown = 0.35f;
        }
        mge::KinematicInput2D ki;
        ki.move = m_invulnerable > 0.7f ? 0.0f : input.move; // Brief knockback without control
        ki.jump = input.jump;
        ki.dash = input.dash && m_hasDash;
        const mge::KinematicEvents2D ev = m_player.step(ki, m_collision, kStep);
        if (ev.dashed) m_events.push_back({EventKind::Dash, m_player.box().center()});
        if (ev.jumped) m_events.push_back({EventKind::Jump, m_player.box().center()});
        if (ev.landed) m_events.push_back({EventKind::Land, m_player.box().center()});

        // Pickups and save points
        const glm::vec2 centre = m_player.box().center();
        for (const glm::vec2& p : currentRoom().dashPickups)
            if (!m_hasDash && glm::length(p - centre) < 1.0f) {
                m_hasDash = true;
                applyAbilities();
                m_events.push_back({EventKind::GotDash, p});
            }
        if (input.interact && nearSavePoint()) {
            m_health = kMaxHealth;
            if (saveToFile()) m_events.push_back({EventKind::Saved, centre});
        }
        updateEnemies();
        checkExits();
        // Falling out of the room (not through an exit) costs a heart and respawns at the entrance
        if (m_player.box().min.y > float(kRoomHeight) + 2.0f) {
            hurtPlayer(1, centre.x);
            enterRoom(m_room, currentRoom().spawn.x >= 0.0f ? currentRoom().spawn : glm::vec2(2.0f, 15.0f));
        }
    }

    SaveState Game::saveState() const {
        SaveState s;
        s.room = m_room;
        s.position = m_player.box().center();
        s.hasDash = m_hasDash;
        s.bossDefeated = m_bossDefeated;
        s.visited = m_visited;
        return s;
    }

    void Game::restore(const SaveState& state) {
        m_hasDash = state.hasDash;
        m_bossDefeated = state.bossDefeated;
        m_visited = state.visited;
        m_health = kMaxHealth;
        m_invulnerable = 0.0f;
        applyAbilities();
        m_enemies.clear();
        enterRoom(state.room, state.position);
        spawnEnemies();
    }

    bool Game::saveToFile(std::string* error) const {
        if (m_saveFile.empty()) return false;
        return mge::writeSaveFile(m_saveFile, saveState().toJson(), kSaveVersion, error);
    }

    bool Game::loadFromFile(std::string* error) {
        const mge::SaveReadResult read = mge::readSaveFile(m_saveFile, kSaveVersion);
        SaveState state;
        if (!read || !SaveState::fromJson(*read.data, state)) {
            if (error) *error = read ? "not an action2d save" : read.error;
            return false;
        }
        restore(state);
        return true;
    }

} // namespace action2d
