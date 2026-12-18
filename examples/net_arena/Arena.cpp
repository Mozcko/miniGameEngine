#include "Arena.h"

#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>

#include <algorithm>
#include <cmath>

namespace arena {

    namespace {
        std::uint8_t packUnit(float v) {
            return std::uint8_t(std::lround((std::clamp(v, -1.0f, 1.0f) + 1.0f) * 127.5f));
        }
        float unpackUnit(std::uint8_t v) {
            return float(v) / 127.5f - 1.0f;
        }
        std::uint16_t packAngle(float radians) {
            const float turns = radians / 6.28318531f;
            return std::uint16_t(std::lround((turns - std::floor(turns)) * 65535.0f));
        }
        float unpackAngle(std::uint16_t v) {
            return float(v) / 65535.0f * 6.28318531f;
        }
    } // namespace

    std::vector<std::uint8_t> encodeInput(const Input& input) {
        const std::uint16_t yaw = packAngle(input.yaw);
        const std::uint16_t pitch = packAngle(input.pitch);
        return {packUnit(input.moveX),           packUnit(input.moveZ), std::uint8_t(yaw),
                std::uint8_t(yaw >> 8),          std::uint8_t(pitch),   std::uint8_t(pitch >> 8),
                std::uint8_t(input.fire ? 1 : 0)};
    }

    Input decodeInput(const std::vector<std::uint8_t>& bytes) {
        Input input;
        if (bytes.size() < 7) return input;
        input.moveX = unpackUnit(bytes[0]);
        input.moveZ = unpackUnit(bytes[1]);
        input.yaw = unpackAngle(std::uint16_t(bytes[2] | (bytes[3] << 8)));
        input.pitch = unpackAngle(std::uint16_t(bytes[4] | (bytes[5] << 8)));
        if (input.pitch > 3.14159265f) input.pitch -= 6.28318531f;
        input.fire = bytes[6] != 0;
        return input;
    }

    void applyMovement(mge::Registry& registry, mge::Entity player, const Input& input, float dt) {
        mge::Transform& t = registry.get<mge::Transform>(player);
        glm::vec2 move(input.moveX, input.moveZ);
        if (glm::length(move) > 1.0f) move = glm::normalize(move);
        t.position += glm::vec3(move.x, 0.0f, move.y) * kSpeed * dt;
        t.position.x = std::clamp(t.position.x, -kHalfSize, kHalfSize);
        t.position.z = std::clamp(t.position.z, -kHalfSize, kHalfSize);
        t.rotation = glm::angleAxis(input.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
    }

    glm::vec3 aimDirection(float yaw, float pitch) {
        return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    }

    float rayCapsule(const glm::vec3& origin, const glm::vec3& direction, const glm::vec3& feet) {
        // Closest approach between the ray and the capsule's axis segment, then a sphere test there
        const glm::vec3 a = feet + glm::vec3(0.0f, kRadius, 0.0f);
        const glm::vec3 b = feet + glm::vec3(0.0f, kHeight - kRadius, 0.0f);
        float best = -1.0f;
        constexpr int kSteps = 16;
        for (int i = 0; i <= kSteps; ++i) {
            const glm::vec3 center = glm::mix(a, b, float(i) / kSteps);
            const glm::vec3 oc = origin - center;
            const float bq = glm::dot(oc, direction);
            const float c = glm::dot(oc, oc) - kRadius * kRadius;
            const float disc = bq * bq - c;
            if (disc < 0.0f) continue;
            const float t = -bq - std::sqrt(disc);
            if (t >= 0.0f && (best < 0.0f || t < best)) best = t;
        }
        return best;
    }

    // ---- Server ----

    Server::Server(mge::net::Transport& transport, const mge::net::ReplicationConfig& config)
        : m_net(transport), m_replication(m_registry, m_reflection, m_net, config) {
        mge::registerCoreComponents(m_reflection);
        m_replication.setInputFunction(
            [this](mge::Registry& registry, mge::Entity e, const std::vector<std::uint8_t>& bytes, float dt) {
                const Input input = decodeInput(bytes);
                // Shoot first: the shooter aimed from where it stood before this input moved it
                if (input.fire) fire(registry, e, input);
                applyMovement(registry, e, input, dt);
            });
    }

    void Server::fire(mge::Registry& registry, mge::Entity shooter, const Input& input) {
        ++m_shots;
        const mge::net::ClientId owner = registry.get<mge::net::NetworkId>(shooter).owner;
        const glm::vec3 origin =
            registry.get<mge::Transform>(shooter).position + glm::vec3(0.0f, kEyeHeight, 0.0f);
        const glm::vec3 direction = aimDirection(input.yaw, input.pitch);
        // Targets where the shooter saw them; the shooter itself stays in the present
        if (m_lagCompensation) m_replication.rewind(m_replication.viewTime(owner), owner);
        mge::net::ClientId hit = mge::net::kNoClient;
        float nearest = kRange;
        for (const auto& [client, player] : m_players) {
            if (player == shooter) continue;
            const float t = rayCapsule(origin, direction, registry.get<mge::Transform>(player).position);
            if (t >= 0.0f && t < nearest) {
                nearest = t;
                hit = client;
            }
        }
        if (m_lagCompensation) m_replication.restore();
        if (hit == mge::net::kNoClient) return;
        ++m_hits;
        mge::json::Value data;
        data.object()["s"] = double(owner);
        data.object()["t"] = double(hit);
        m_replication.sendEvent(mge::net::kNoClient, "hit", data);
    }

    void Server::update(double now, float dt) {
        m_net.update(now);
        for (const mge::net::NetEvent& e : m_replication.update(now, dt)) {
            if (e.type == mge::net::NetEventType::Connected) {
                const mge::Entity player = m_registry.create();
                // Spawn around the centre, facing it
                const float angle = float(m_spawned++) * 2.39996f;
                m_registry.add<mge::Transform>(player).position =
                    glm::vec3(std::sin(angle), 0.0f, std::cos(angle)) * (kHalfSize * 0.6f);
                m_replication.replicate(player, e.client);
                m_players[e.client] = player;
                MGE_LOG_INFO("Arena", "player ", e.client, " joined");
            } else if (e.type == mge::net::NetEventType::Disconnected) {
                if (const auto it = m_players.find(e.client); it != m_players.end()) {
                    m_registry.destroy(it->second);
                    m_players.erase(it);
                }
                MGE_LOG_INFO("Arena", "player ", e.client, " left");
            }
        }
    }

    // ---- Bot ----

    Bot::Bot(mge::net::Transport& transport, const mge::net::Address& server, std::uint32_t seed,
             const mge::net::ReplicationConfig& config)
        : m_net(transport), m_replication(m_registry, m_reflection, m_net, config), m_seed(seed) {
        mge::registerCoreComponents(m_reflection);
        m_replication.setInputFunction([](mge::Registry& registry, mge::Entity e,
                                          const std::vector<std::uint8_t>& bytes,
                                          float dt) { applyMovement(registry, e, decodeInput(bytes), dt); });
        m_replication.setEventFunction(
            [this](mge::net::ClientId, const std::string& name, const mge::json::Value& data) {
                if (name == "hit" && mge::net::ClientId(data.number("s")) == m_net.id()) ++m_confirmed;
            });
        m_net.connect(server, 0.0);
        m_nextShot = 1.0 + double(seed % 7) * 0.05;
    }

    bool Bot::connected() const {
        return m_net.state() == mge::net::NetClient::State::Connected;
    }

    void Bot::update(double now, float dt, const Input* manual) {
        m_time += dt;
        m_net.update(now);
        Input input;
        const mge::Entity self = m_replication.ownedEntity();
        if (!self.isNull()) {
            const glm::vec3 position = m_registry.get<mge::Transform>(self).position;
            // Strafe around the centre (each bot its own way), turning back near the walls
            const float phase = float(m_time) * (0.6f + 0.1f * float(m_seed % 3)) + float(m_seed);
            input.moveX = std::sin(phase);
            input.moveZ = std::cos(phase * 1.3f);
            if (std::abs(position.x) > kHalfSize - 2.0f) input.moveX = -glm::sign(position.x);
            if (std::abs(position.z) > kHalfSize - 2.0f) input.moveZ = -glm::sign(position.z);
            // Aim at the centre of the nearest player, as drawn (interpolated)
            mge::Entity target = mge::kNullEntity;
            float nearest = kRange;
            m_registry.each<mge::net::NetworkId, mge::Transform>(
                [&](mge::Entity e, mge::net::NetworkId&, mge::Transform& t) {
                    if (e == self) return;
                    const float d = glm::distance(t.position, position);
                    if (d < nearest) {
                        nearest = d;
                        target = e;
                    }
                });
            if (!target.isNull()) {
                const glm::vec3 eye = position + glm::vec3(0.0f, kEyeHeight, 0.0f);
                const glm::vec3 aim = m_registry.get<mge::Transform>(target).position +
                                      glm::vec3(0.0f, kHeight * 0.5f, 0.0f) - eye;
                input.yaw = std::atan2(aim.x, aim.z);
                input.pitch = std::atan2(aim.y, glm::length(glm::vec2(aim.x, aim.z)));
                if (!manual && m_time >= m_nextShot) {
                    input.fire = true;
                    m_nextShot = m_time + kFireInterval;
                    ++m_shots;
                    // Check against what we see, with the same quantized aim the server gets
                    const Input sent = decodeInput(encodeInput(input));
                    if (rayCapsule(eye, aimDirection(sent.yaw, sent.pitch),
                                   m_registry.get<mge::Transform>(target).position) >= 0.0f)
                        ++m_localHits;
                }
            }
        }
        if (manual) {
            input = *manual;
            if (input.fire) ++m_shots;
        }
        m_replication.update(now, dt, encodeInput(input));
        m_replication.interpolate(now);
    }

} // namespace arena
