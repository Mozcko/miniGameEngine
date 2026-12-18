#include <mge/net/Replication.h>

#include <mge/core/Log.h>
#include <mge/core/ecs/Transform.h>
#include <mge/core/serial/SaveFile.h>
#include <mge/core/serial/Scene.h>

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cstring>

namespace mge::net {

    namespace {
        // Message kinds (first byte of every replication message)
        constexpr std::uint8_t kSnapshot = 1, kSnapshotAck = 2, kInput = 3, kEvent = 4;
        constexpr std::size_t kSnapshotBudget = 900; // Encoded bytes per snapshot part
        constexpr std::size_t kHistory = 64;         // Snapshots kept for deltas

        void put32(std::vector<std::uint8_t>& out, std::uint32_t v) {
            for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
        }
        std::uint32_t get32(const std::uint8_t* p) {
            return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
                   (std::uint32_t(p[3]) << 24);
        }

        std::vector<std::uint8_t> tagged(std::uint8_t kind, const json::Value& value) {
            std::vector<std::uint8_t> out{kind};
            const std::vector<std::uint8_t> body = encodeBinary(value);
            out.insert(out.end(), body.begin(), body.end());
            return out;
        }

        // Entity references inside replicated components travel as network ids
        SerialContext saveContext(const Registry& registry) {
            SerialContext ctx;
            ctx.idOf = [&registry](Entity e) -> double {
                const NetworkId* id =
                    registry.valid(e) ? const_cast<Registry&>(registry).tryGet<NetworkId>(e) : nullptr;
                return id ? double(id->id) : -1.0;
            };
            return ctx;
        }
    } // namespace

    // ---- Server ----

    ReplicationServer::ReplicationServer(Registry& registry, const Reflection& reflection, NetServer& server,
                                         const ReplicationConfig& config)
        : m_registry(registry), m_reflection(reflection), m_server(server), m_config(config) {}

    void ReplicationServer::replicate(Entity entity, ClientId owner) {
        if (!m_registry.valid(entity)) return;
        NetworkId& id = m_registry.has<NetworkId>(entity) ? m_registry.get<NetworkId>(entity)
                                                          : m_registry.add<NetworkId>(entity);
        if (id.id == 0) id.id = m_nextId++;
        id.owner = owner;
    }

    Entity ReplicationServer::entityOf(std::uint32_t networkId) const {
        Entity found = kNullEntity;
        const_cast<Registry&>(m_registry).each<NetworkId>([&](Entity e, NetworkId& id) {
            if (id.id == networkId) found = e;
        });
        return found;
    }

    void ReplicationServer::sendEvent(ClientId to, const std::string& name, const json::Value& data) {
        json::Value message;
        message.object()["n"] = name;
        message.object()["d"] = data;
        const std::vector<std::uint8_t> bytes = tagged(kEvent, message);
        if (to == kNoClient)
            m_server.broadcast(Channel::Reliable, bytes);
        else
            m_server.send(to, Channel::Reliable, bytes);
    }

    std::vector<NetEvent> ReplicationServer::update(double now, float dt) {
        std::vector<NetEvent> unhandled;
        for (NetEvent& e : m_server.events()) {
            if (e.type == NetEventType::Connected) m_clients[e.client] = ClientState{};
            if (e.type == NetEventType::Disconnected) m_clients.erase(e.client);
            if (e.type == NetEventType::Message && !e.message.data.empty() &&
                e.message.data[0] >= kSnapshot && e.message.data[0] <= kEvent) {
                handleMessage(e.client, e.message.data);
                continue;
            }
            unhandled.push_back(std::move(e));
        }
        applyInputs();
        (void)dt;
        if (now - m_lastSnapshot >= 1.0 / std::max(m_config.snapshotRate, 1.0) - 1e-9) {
            m_lastSnapshot = now;
            ++m_tick;
            sendSnapshots(now);
        }
        return unhandled;
    }

    void ReplicationServer::handleMessage(ClientId from, const std::vector<std::uint8_t>& data) {
        const auto client = m_clients.find(from);
        if (client == m_clients.end()) return;
        const std::uint8_t kind = data[0];
        if (kind == kSnapshotAck && data.size() >= 5) {
            client->second.ackedTick = std::max(client->second.ackedTick, get32(data.data() + 1));
        } else if (kind == kInput) {
            // count u8, then [sequence u32, dt f32, size u16, bytes] oldest first
            std::size_t offset = 2;
            const int count = data.size() > 1 ? data[1] : 0;
            for (int i = 0; i < count && offset + 10 <= data.size(); ++i) {
                const std::uint32_t sequence = get32(data.data() + offset);
                float inputDt = 0.0f;
                std::memcpy(&inputDt, data.data() + offset + 4, 4);
                const std::size_t size = std::size_t(data[offset + 8] | (data[offset + 9] << 8));
                offset += 10;
                if (offset + size > data.size()) break;
                if (sequence > client->second.lastQueued && std::isfinite(inputDt) && inputDt > 0.0f &&
                    inputDt < 0.5f) {
                    // (A gap – every copy of an input lost – is skipped: the client reconciles)
                    client->second.lastQueued = sequence;
                    client->second.inputs.push_back(
                        {sequence,
                         std::vector<std::uint8_t>(data.begin() + std::ptrdiff_t(offset),
                                                   data.begin() + std::ptrdiff_t(offset + size)),
                         inputDt});
                }
                offset += size;
            }
        } else if (kind == kEvent) {
            const std::optional<json::Value> message = decodeBinary(data.data() + 1, data.size() - 1);
            if (message && m_event) m_event(from, message->string("n"), (*message)["d"]);
        }
    }

    void ReplicationServer::applyInputs() {
        for (auto& entry : m_clients) {
            const ClientId clientId = entry.first;
            ClientState& client = entry.second;
            if (!client.started && client.inputs.size() >= m_config.inputBuffer) client.started = true;
            if (!client.started || client.inputs.empty()) continue;
            Entity owned = kNullEntity;
            m_registry.each<NetworkId>([&](Entity e, NetworkId& id) {
                if (id.owner == clientId && owned.isNull()) owned = e;
            });
            const int steps = client.inputs.size() > m_config.inputBuffer * 2 ? 2 : 1;
            for (int i = 0; i < steps && !client.inputs.empty(); ++i) {
                const ClientState::QueuedInput& input = client.inputs.front();
                if (m_input && !owned.isNull()) m_input(m_registry, owned, input.data, input.dt);
                client.lastInput = input.sequence;
                client.inputs.pop_front();
            }
        }
    }

    void ReplicationServer::setFocus(ClientId client, const glm::vec3& position) {
        const auto it = m_clients.find(client);
        if (it == m_clients.end()) return;
        it->second.hasFocus = true;
        it->second.focus = position;
    }

    void ReplicationServer::clearFocus(ClientId client) {
        if (const auto it = m_clients.find(client); it != m_clients.end()) it->second.hasFocus = false;
    }

    ReplicationClientStats ReplicationServer::clientStats(ClientId client) const {
        const auto it = m_clients.find(client);
        return it == m_clients.end() ? ReplicationClientStats{} : it->second.stats;
    }

    namespace {
        struct EntityInfo {
            NetworkId id;
            bool hasPosition = false;
            glm::vec3 position{0.0f};
        };

        std::int64_t cellKey(int x, int y, int z) {
            return (std::int64_t(x) & 0x1FFFFF) | ((std::int64_t(y) & 0x1FFFFF) << 21) |
                   ((std::int64_t(z) & 0x1FFFFF) << 42);
        }
    } // namespace

    void ReplicationServer::sendSnapshots(double now) {
        // Current state: network id → {owner, components}, plus what interest management needs
        std::map<std::uint32_t, json::Value> state;
        std::map<std::uint32_t, EntityInfo> info;
        const SerialContext ctx = saveContext(m_registry);
        m_registry.each<NetworkId>([&](Entity e, NetworkId& id) {
            json::Value entry;
            entry.object()["o"] = id.owner == kNoClient ? -1.0 : double(id.owner);
            json::Value::Object& components = entry.object()["c"].object();
            for (const std::string& name : m_config.components) {
                const ReflectedType* type = m_reflection.find(name);
                if (!type) continue;
                if (const void* c = type->find(m_registry, e)) components[name] = type->save(c, ctx);
            }
            state[id.id] = std::move(entry);
            EntityInfo& entity = info[id.id];
            entity.id = id;
            if (const Transform* t = m_registry.tryGet<Transform>(e)) {
                entity.hasPosition = true;
                entity.position = t->position;
            }
        });

        // Spatial grid of the entities that use the default radius (#374)
        const bool interest = m_config.interestRadius > 0.0f;
        const float cell = std::max(m_config.interestCellSize, 1e-3f);
        std::unordered_map<std::int64_t, std::vector<std::uint32_t>> grid;
        std::vector<std::uint32_t> special; // alwaysRelevant or own radius: checked one by one
        if (interest) {
            for (const auto& [id, entity] : info) {
                if (entity.id.alwaysRelevant || entity.id.relevanceRadius > 0.0f || !entity.hasPosition) {
                    special.push_back(id);
                    continue;
                }
                const glm::ivec3 c = glm::ivec3(glm::floor(entity.position / cell));
                grid[cellKey(c.x, c.y, c.z)].push_back(id);
            }
        }
        const float elapsed = float(std::clamp(now - m_previousSnapshot, 0.0, 1.0));
        m_previousSnapshot = now;

        for (auto& clientEntry : m_clients) {
            // (No structured bindings: lambdas below capture them, a C++20 feature)
            const ClientId clientId = clientEntry.first;
            ClientState& client = clientEntry.second;
            // Interest centre: setFocus, else the client's first owned entity with a Transform
            bool hasFocus = client.hasFocus;
            glm::vec3 focus = client.focus;
            if (!hasFocus)
                for (const auto& [id, entity] : info)
                    if (entity.id.owner == clientId && entity.hasPosition) {
                        hasFocus = true;
                        focus = entity.position;
                        break;
                    }

            // Relevant entities and their send weight (closer = faster priority growth)
            std::map<std::uint32_t, float> relevant; // id → weight
            const auto weightAt = [&](const EntityInfo& entity, float radius) {
                if (!hasFocus || !entity.hasPosition || radius <= 0.0f) return 1.0f;
                return 1.0f + 4.0f * std::max(0.0f, 1.0f - glm::distance(entity.position, focus) / radius);
            };
            if (!interest) {
                for (const auto& [id, entity] : info) relevant[id] = weightAt(entity, 0.0f);
            } else {
                for (const auto& [id, entity] : info)
                    if (entity.id.owner == clientId) relevant[id] = 5.0f;
                for (const std::uint32_t id : special) {
                    const EntityInfo& entity = info[id];
                    const float radius = entity.id.relevanceRadius > 0.0f ? entity.id.relevanceRadius
                                                                          : m_config.interestRadius;
                    if (entity.id.alwaysRelevant)
                        relevant[id] = 5.0f;
                    else if (hasFocus && entity.hasPosition &&
                             glm::distance(entity.position, focus) <= radius)
                        relevant[id] = weightAt(entity, radius);
                }
                if (hasFocus) {
                    const float r = m_config.interestRadius;
                    const glm::ivec3 lo = glm::ivec3(glm::floor((focus - glm::vec3(r)) / cell));
                    const glm::ivec3 hi = glm::ivec3(glm::floor((focus + glm::vec3(r)) / cell));
                    for (int z = lo.z; z <= hi.z; ++z)
                        for (int y = lo.y; y <= hi.y; ++y)
                            for (int x = lo.x; x <= hi.x; ++x) {
                                const auto found = grid.find(cellKey(x, y, z));
                                if (found == grid.end()) continue;
                                for (const std::uint32_t id : found->second) {
                                    const EntityInfo& entity = info[id];
                                    if (glm::distance(entity.position, focus) <= r)
                                        relevant[id] = weightAt(entity, r);
                                }
                            }
                }
            }

            // Delta against the last state the client confirmed (if we still have it)
            const auto baseIt = client.sent.find(client.ackedTick);
            const std::map<std::uint32_t, json::Value>* base =
                baseIt != client.sent.end() ? &baseIt->second : nullptr;
            const std::uint32_t baseTick = base ? client.ackedTick : 0;
            struct Change {
                std::uint32_t id;
                json::Value entry; // Full or delta
                bool owned;
                float priority;
            };
            std::vector<Change> changed;
            for (const auto& [id, weight] : relevant) {
                const json::Value& entry = state[id];
                float& priority = client.priority[id];
                priority += elapsed * weight;
                const bool owned = info[id].id.owner == clientId;
                if (base) {
                    const auto old = base->find(id);
                    if (old != base->end() && old->second == entry) continue;
                    if (old != base->end()) {
                        // Only the components that changed (null = removed)
                        json::Value delta;
                        delta.object()["o"] = entry["o"];
                        json::Value::Object& c = delta.object()["c"].object();
                        for (const auto& [name, value] : entry["c"].asObject())
                            if (old->second["c"][name] != value) c[name] = value;
                        for (const auto& [name, value] : old->second["c"].asObject())
                            if (!entry["c"].contains(name)) c[name] = nullptr;
                        changed.push_back({id, std::move(delta), owned, priority});
                        continue;
                    }
                }
                changed.push_back({id, entry, owned, priority});
            }
            for (auto it = client.priority.begin(); it != client.priority.end();)
                it = relevant.count(it->first) ? std::next(it) : client.priority.erase(it);
            json::Value::Array removed;
            if (base)
                for (const auto& [id, entry] : *base)
                    if (!relevant.count(id)) removed.emplace_back(double(id));

            // Budget order: own entities, then by accumulated priority
            std::stable_sort(changed.begin(), changed.end(), [](const Change& a, const Change& b) {
                if (a.owned != b.owned) return a.owned;
                return a.priority > b.priority;
            });

            // Split into parts that fit in a message; the client applies a tick once all parts arrived
            const auto build = [&](std::size_t count, bool complete) {
                std::vector<json::Value> parts;
                json::Value current;
                std::size_t size = 0;
                auto startPart = [&]() {
                    current = json::Value();
                    current.object()["e"].object();
                    size = 0;
                };
                startPart();
                for (std::size_t k = 0; k < count; ++k) {
                    const std::size_t entrySize = encodeBinary(changed[k].entry).size() + 8;
                    if (size > 0 && size + entrySize > kSnapshotBudget) {
                        parts.push_back(std::move(current));
                        startPart();
                    }
                    current.object()["e"].object()[std::to_string(changed[k].id)] = changed[k].entry;
                    size += entrySize;
                }
                parts.push_back(std::move(current));
                std::vector<std::vector<std::uint8_t>> messages;
                for (std::size_t i = 0; i < parts.size(); ++i) {
                    json::Value& part = parts[i];
                    part.object()["t"] = double(m_tick);
                    part.object()["st"] = now; // Server time: snapshots aren't evenly spaced on a fixed step
                    part.object()["b"] = double(baseTick);
                    part.object()["li"] = double(client.lastInput);
                    part.object()["p"] = double(i);
                    part.object()["n"] = double(parts.size());
                    if (i == 0) {
                        part.object()["r"] = removed;
                        // Only a complete snapshot without a base lets the client drop entities it lacks
                        if (!complete) part.object()["f"] = 0.0;
                    }
                    messages.push_back(tagged(kSnapshot, part));
                }
                return messages;
            };
            const auto bytesOf = [](const std::vector<std::vector<std::uint8_t>>& messages) {
                std::size_t total = 0;
                for (const auto& m : messages) total += m.size();
                return total;
            };
            std::size_t count = changed.size();
            std::vector<std::vector<std::uint8_t>> messages = build(count, true);
            if (m_config.snapshotByteBudget > 0 && bytesOf(messages) > m_config.snapshotByteBudget) {
                // Estimate from the entry sizes, then trim until the real messages fit (own entities stay)
                std::size_t owned = 0;
                while (owned < changed.size() && changed[owned].owned) ++owned;
                const std::size_t header = bytesOf(build(0, false));
                std::size_t total = header;
                count = 0;
                while (count < changed.size()) {
                    const std::size_t size = encodeBinary(changed[count].entry).size() + 16;
                    if (count >= owned && total + size > m_config.snapshotByteBudget) break;
                    total += size;
                    ++count;
                }
                messages = build(count, count == changed.size());
                while (count > owned && bytesOf(messages) > m_config.snapshotByteBudget)
                    messages = build(--count, false);
            }
            for (const std::vector<std::uint8_t>& message : messages)
                m_server.send(clientId, Channel::Unreliable, message);

            // What the client will have after this tick: the sent entities' new state, the others' old one
            std::map<std::uint32_t, json::Value> sentState;
            for (std::size_t k = 0; k < count; ++k) {
                sentState[changed[k].id] = state[changed[k].id];
                client.priority[changed[k].id] = 0.0f;
            }
            for (const auto& [id, weight] : relevant) {
                if (sentState.count(id)) continue;
                if (base) {
                    if (const auto old = base->find(id); old != base->end()) sentState[id] = old->second;
                }
            }
            client.stats.relevant = relevant.size();
            client.stats.changed = changed.size();
            client.stats.sent = count;
            client.stats.snapshotBytes = bytesOf(messages);
            client.stats.totalBytes += client.stats.snapshotBytes;

            client.sent[m_tick] = std::move(sentState);
            while (client.sent.size() > kHistory) client.sent.erase(client.sent.begin());
            for (auto it = client.sent.begin(); it != client.sent.end() && it->first < client.ackedTick;)
                it = client.sent.erase(it);
        }
    }

    // ---- Client ----

    ReplicationClient::ReplicationClient(Registry& registry, const Reflection& reflection, NetClient& client,
                                         const ReplicationConfig& config)
        : m_registry(registry), m_reflection(reflection), m_client(client), m_config(config) {}

    Entity ReplicationClient::entityOf(std::uint32_t networkId) const {
        const auto it = m_entities.find(networkId);
        return it == m_entities.end() ? kNullEntity : it->second;
    }

    Entity ReplicationClient::ownedEntity() const {
        for (const auto& [id, e] : m_entities) {
            const NetworkId* nid = const_cast<Registry&>(m_registry).tryGet<NetworkId>(e);
            if (nid && nid->owner == m_client.id()) return e;
        }
        return kNullEntity;
    }

    void ReplicationClient::sendEvent(const std::string& name, const json::Value& data) {
        json::Value message;
        message.object()["n"] = name;
        message.object()["d"] = data;
        m_client.send(Channel::Reliable, tagged(kEvent, message));
    }

    std::vector<NetEvent> ReplicationClient::update(double now, float dt,
                                                    const std::vector<std::uint8_t>& input) {
        std::vector<NetEvent> unhandled;
        // Snapshots: assemble parts per tick; apply the newest complete one
        std::map<std::uint32_t, std::vector<json::Value>> parts;
        for (NetEvent& e : m_client.events()) {
            if (e.type == NetEventType::Message && !e.message.data.empty() &&
                e.message.data[0] == kSnapshot) {
                if (std::optional<json::Value> part =
                        decodeBinary(e.message.data.data() + 1, e.message.data.size() - 1))
                    parts[std::uint32_t(part->number("t"))].push_back(std::move(*part));
                continue;
            }
            if (e.type == NetEventType::Message && !e.message.data.empty() && e.message.data[0] == kEvent) {
                const std::optional<json::Value> message =
                    decodeBinary(e.message.data.data() + 1, e.message.data.size() - 1);
                if (message && m_event) m_event(kNoClient, message->string("n"), (*message)["d"]);
                continue;
            }
            unhandled.push_back(std::move(e));
        }
        for (auto& [tick, list] : parts) {
            if (tick <= m_lastTick || list.empty() || int(list.size()) != list.front().integer("n")) continue;
            // A delta against an older acked state still applies on top of a newer one (it carries every
            // change since its base); one against a state we never applied can't
            const std::uint32_t base = std::uint32_t(list.front().number("b"));
            if (base > m_lastTick) continue;
            json::Value merged = list.front();
            for (std::size_t i = 1; i < list.size(); ++i)
                for (const auto& [id, entry] : list[i]["e"].asObject())
                    merged.object()["e"].object()[id] = entry;
            applySnapshot(merged, now);
        }

        // Prediction: apply our input now and send it with the recent unacknowledged ones
        if (m_client.state() == NetClient::State::Connected && !input.empty()) {
            const Entity owned = ownedEntity();
            if (!owned.isNull() && m_input) m_input(m_registry, owned, input, dt);
            m_pending.push_back(PendingInput{m_nextInput++, input, dt});
            while (m_pending.size() > 256) m_pending.pop_front();
            std::vector<std::uint8_t> message{kInput, 0};
            const std::size_t first = m_pending.size() > std::size_t(m_config.inputRedundancy)
                                          ? m_pending.size() - m_config.inputRedundancy
                                          : 0;
            for (std::size_t i = first; i < m_pending.size(); ++i) {
                const PendingInput& p = m_pending[i];
                put32(message, p.sequence);
                std::uint8_t dtBytes[4];
                std::memcpy(dtBytes, &p.dt, 4);
                message.insert(message.end(), dtBytes, dtBytes + 4);
                message.push_back(std::uint8_t(p.data.size()));
                message.push_back(std::uint8_t(p.data.size() >> 8));
                message.insert(message.end(), p.data.begin(), p.data.end());
                ++message[1];
            }
            m_client.send(Channel::Unreliable, message);
        }
        return unhandled;
    }

    void ReplicationClient::applySnapshot(const json::Value& snapshot, double now) {
        const std::uint32_t tick = std::uint32_t(snapshot.number("t"));
        const std::uint32_t lastInput = std::uint32_t(snapshot.number("li"));
        // A full snapshot (no base) lists every entity the client should have, unless the server's byte
        // budget cut it short ("f": 0, #374)
        const bool full = snapshot.number("b") == 0.0 && snapshot.number("f", 1.0) != 0.0;
        // Entity references: network id → local entity (created first so references resolve)
        for (const auto& [key, entry] : snapshot["e"].asObject()) {
            const auto id = std::uint32_t(std::stoul(key));
            if (!m_entities.count(id)) {
                const Entity e = m_registry.create();
                m_registry.add<NetworkId>(e) =
                    NetworkId{id, entry["o"].asNumber(-1) < 0 ? kNoClient : ClientId(entry["o"].asNumber())};
                m_entities[id] = e;
            }
        }
        SerialContext ctx;
        ctx.entityOf = [this](double id) { return entityOf(std::uint32_t(id)); };

        const Entity owned = ownedEntity();
        const Transform* ownedTransform = owned.isNull() ? nullptr : m_registry.tryGet<Transform>(owned);
        const glm::vec3 predicted = ownedTransform ? ownedTransform->position : glm::vec3(0.0f);

        if (full) {
            // Entities missing from a full snapshot are gone
            std::vector<std::uint32_t> gone;
            for (const auto& [id, e] : m_entities)
                if (!snapshot["e"].contains(std::to_string(id))) gone.push_back(id);
            for (std::uint32_t id : gone) {
                m_registry.destroy(m_entities[id]);
                m_entities.erase(id);
                m_baseline.erase(id);
                m_samples.erase(id);
            }
        }
        for (const json::Value& removed : snapshot["r"].asArray()) {
            const auto id = std::uint32_t(removed.asNumber());
            if (const auto it = m_entities.find(id); it != m_entities.end()) {
                m_registry.destroy(it->second);
                m_entities.erase(it);
                m_baseline.erase(id);
                m_samples.erase(id);
            }
        }
        for (const auto& [key, entry] : snapshot["e"].asObject()) {
            const auto id = std::uint32_t(std::stoul(key));
            const Entity e = m_entities[id];
            std::map<std::string, json::Value>& baseline = m_baseline[id];
            for (const auto& [name, value] : entry["c"].asObject()) {
                if (value.isNull()) {
                    baseline.erase(name);
                    continue;
                }
                baseline[name] = value;
                if (const ReflectedType* type = m_reflection.find(name)) {
                    // Remote Transforms go through interpolation; everything else applies at once
                    void* component = type->getOrAdd(m_registry, e);
                    if (component) type->load(component, value, ctx);
                }
            }
        }
        // Interpolation samples for remote entities, at the server's time of the snapshot
        const double serverTime = snapshot.number("st", double(tick) / std::max(m_config.snapshotRate, 1.0));
        for (const auto& [id, e] : m_entities) {
            if (e == owned) continue;
            if (const Transform* t = m_registry.tryGet<Transform>(e)) {
                std::deque<Sample>& samples = m_samples[id];
                samples.push_back(Sample{serverTime, t->position, t->rotation});
                while (samples.size() > 32) samples.pop_front();
            }
        }
        if (!m_haveClock || serverTime > m_latestServerTime) {
            m_latestServerTime = serverTime;
            m_latestArrival = now;
        }
        if (!m_haveClock) {
            m_renderTime = serverTime - m_config.interpolationDelay;
            m_lastInterpolate = now;
            m_haveClock = true;
        }

        // Reconciliation: the server state of our entity + the inputs it hasn't seen yet
        while (!m_pending.empty() && m_pending.front().sequence <= lastInput) m_pending.pop_front();
        if (!owned.isNull() && m_input) {
            // Rewind to the server's state of our entity (from the baseline: a delta may not mention it when
            // it didn't change on the server), then replay
            for (const auto& [id, e] : m_entities) {
                if (e != owned) continue;
                for (const auto& [name, value] : m_baseline[id])
                    if (const ReflectedType* type = m_reflection.find(name))
                        if (void* component = type->getOrAdd(m_registry, e))
                            type->load(component, value, ctx);
            }
            for (const PendingInput& p : m_pending) m_input(m_registry, owned, p.data, p.dt);
            if (const Transform* t = m_registry.tryGet<Transform>(owned))
                m_lastCorrection = glm::distance(predicted, t->position);
        }
        m_lastTick = tick;
        m_client.send(Channel::Unreliable, [&] {
            std::vector<std::uint8_t> ack{kSnapshotAck};
            put32(ack, tick);
            return ack;
        }());
    }

    void ReplicationClient::interpolate(double now) {
        if (!m_haveClock) return;
        const double frame = std::max(0.0, now - m_lastInterpolate);
        m_lastInterpolate = now;
        const double target = m_latestServerTime + (now - m_latestArrival) - m_config.interpolationDelay;
        const double error = target - m_renderTime;
        if (std::abs(error) > 0.5)
            m_renderTime = target; // Far off (a long stall): jump once
        else
            m_renderTime += frame * std::clamp(1.0 + error * 2.0, 0.9, 1.1);
        const double renderTime = m_renderTime;
        const Entity owned = ownedEntity();
        for (auto& [id, samples] : m_samples) {
            const auto it = m_entities.find(id);
            if (it == m_entities.end() || it->second == owned || samples.empty()) continue;
            Transform* t = m_registry.tryGet<Transform>(it->second);
            if (!t) continue;
            // The two samples around renderTime (hold the newest if we ran out)
            const Sample* a = &samples.front();
            const Sample* b = &samples.front();
            for (const Sample& s : samples) {
                if (s.time <= renderTime) a = &s;
                if (s.time >= renderTime) {
                    b = &s;
                    break;
                }
                b = &s;
            }
            const double span = b->time - a->time;
            const float f = span > 1e-6 ? float(std::clamp((renderTime - a->time) / span, 0.0, 1.0)) : 1.0f;
            t->position = glm::mix(a->position, b->position, f);
            t->rotation = glm::slerp(a->rotation, b->rotation, f);
            while (samples.size() > 2 && samples[1].time < renderTime - 1.0) samples.pop_front();
        }
    }

} // namespace mge::net
