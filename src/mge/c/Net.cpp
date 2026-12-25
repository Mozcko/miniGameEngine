// NOLINTBEGIN(readability-identifier-naming)
// C API: networking (#382) – transports, sessions and replication over mge_net.
#include <mge/c/mge_c_internal.h>

#include <mge/net/NetSimulator.h>
#include <mge/net/Replication.h>
#include <mge/net/Session.h>
#include <mge/net/Transport.h>

#include <algorithm>
#include <cstring>
#include <deque>

namespace net = mge::net;

struct mge_net_simulator {
    net::NetSimulator simulator;
    explicit mge_net_simulator(std::uint64_t seed) : simulator(seed) {}
};

struct mge_net_transport {
    std::unique_ptr<net::Transport> transport;
};

// Events of one session, handed out one at a time (the current one owns the data the caller sees)
struct EventQueue {
    std::deque<net::NetEvent> pending;
    net::NetEvent current;

    void push(std::vector<net::NetEvent> events) {
        for (net::NetEvent& e : events) pending.push_back(std::move(e));
    }

    bool poll(mge_net_event* out) {
        if (pending.empty()) return false;
        current = std::move(pending.front());
        pending.pop_front();
        if (out) {
            out->type = static_cast<mge_net_event_type>(current.type);
            out->client = current.client;
            out->reason = static_cast<int32_t>(current.reason);
            out->channel = static_cast<mge_net_channel>(current.message.channel);
            out->data = current.message.data.empty() ? nullptr : current.message.data.data();
            out->size = current.message.data.size();
        }
        return true;
    }
};

struct mge_net_server {
    std::unique_ptr<net::NetServer> server;
    EventQueue events;
};

struct mge_net_client {
    std::unique_ptr<net::NetClient> client;
    EventQueue events;
};

struct mge_replication_server {
    mge_app* app = nullptr;
    mge_net_server* server = nullptr;
    std::unique_ptr<net::ReplicationServer> replication;
    mge_net_input_fn input = nullptr;
    void* inputUser = nullptr;
};

struct mge_replication_client {
    mge_app* app = nullptr;
    mge_net_client* client = nullptr;
    std::unique_ptr<net::ReplicationClient> replication;
    mge_net_input_fn input = nullptr;
    void* inputUser = nullptr;
};

namespace {

    net::SessionConfig toConfig(const mge_net_config* config) {
        mge_net_config c;
        mge_net_config_default(&c);
        if (config && config->struct_size >= sizeof(size_t))
            std::memcpy(&c, config, std::min(config->struct_size, sizeof(c)));
        net::SessionConfig out;
        out.protocolId = c.protocol_id;
        out.timeout = c.timeout > 0.0 ? c.timeout : 5.0;
        out.maxClients = c.max_clients > 0 ? c.max_clients : 16;
        return out;
    }

    std::vector<std::uint8_t> bytesOf(const void* data, size_t size) {
        const auto* p = static_cast<const std::uint8_t*>(data);
        return data && size ? std::vector<std::uint8_t>(p, p + size) : std::vector<std::uint8_t>{};
    }

    net::Channel channelOf(mge_net_channel channel) {
        return channel == MGE_NET_UNRELIABLE ? net::Channel::Unreliable : net::Channel::Reliable;
    }

    net::ReplicationConfig replicationConfig(const char* const* components, size_t count) {
        net::ReplicationConfig config;
        if (components && count > 0) {
            config.components.clear();
            for (size_t i = 0; i < count; ++i)
                if (components[i]) config.components.emplace_back(components[i]);
        }
        return config;
    }

    template <typename Replication> net::InputFunction inputFunction(Replication* r) {
        return [r](mge::Registry&, mge::Entity e, const std::vector<std::uint8_t>& input, float dt) {
            if (r->input && r->app)
                r->input(r->app, mge::c_impl::fromEngineEntity(e), input.empty() ? nullptr : input.data(),
                         input.size(), dt, r->inputUser);
        };
    }

} // namespace

extern "C" {

void mge_net_config_default(mge_net_config* config) {
    if (!config) return;
    const net::SessionConfig d;
    std::memset(config, 0, sizeof(*config));
    config->struct_size = sizeof(*config);
    config->protocol_id = d.protocolId;
    config->timeout = d.timeout;
    config->max_clients = static_cast<uint32_t>(d.maxClients);
}

/* --- Transports --- */

mge_net_transport* mge_net_udp_open(uint16_t port) {
    std::unique_ptr<net::UdpTransport> udp = net::UdpTransport::open(port);
    if (!udp) {
        mge::c_impl::setLastError("mge_net_udp_open: can't open UDP port " + std::to_string(port));
        return nullptr;
    }
    return new mge_net_transport{std::move(udp)};
}

mge_net_simulator* mge_net_simulator_create(uint64_t seed) {
    return new mge_net_simulator(seed ? seed : 1);
}

void mge_net_simulator_destroy(mge_net_simulator* sim) {
    delete sim;
}

mge_net_transport* mge_net_simulator_endpoint(mge_net_simulator* sim, uint16_t port) {
    if (!sim || port == 0) {
        mge::c_impl::setLastError("mge_net_simulator_endpoint: invalid simulator or port 0");
        return nullptr;
    }
    return new mge_net_transport{sim->simulator.createEndpoint(port)};
}

void mge_net_simulator_set_conditions(mge_net_simulator* sim, const mge_net_conditions* conditions) {
    if (!sim) return;
    net::LinkConditions c;
    if (conditions) {
        c.latencyMs = conditions->latency_ms;
        c.jitterMs = conditions->jitter_ms;
        c.loss = conditions->loss;
        c.duplicate = conditions->duplicate;
    }
    sim->simulator.setConditions(c);
}

void mge_net_simulator_advance(mge_net_simulator* sim, double seconds) {
    if (sim && seconds > 0.0) sim->simulator.advance(seconds);
}

double mge_net_simulator_now(const mge_net_simulator* sim) {
    return sim ? sim->simulator.now() : 0.0;
}

uint16_t mge_net_transport_port(const mge_net_transport* transport) {
    return transport && transport->transport ? transport->transport->localAddress().port : 0;
}

void mge_net_transport_destroy(mge_net_transport* transport) {
    delete transport;
}

/* --- Server --- */

mge_net_server* mge_net_server_create(mge_net_transport* transport, const mge_net_config* config) {
    if (!transport || !transport->transport) {
        mge::c_impl::setLastError("mge_net_server_create: no transport");
        return nullptr;
    }
    auto* server = new mge_net_server();
    server->server = std::make_unique<net::NetServer>(*transport->transport, toConfig(config));
    return server;
}

void mge_net_server_destroy(mge_net_server* server) {
    delete server;
}

void mge_net_server_update(mge_net_server* server, double now) {
    if (!server) return;
    server->server->update(now);
    server->events.push(server->server->events());
}

bool mge_net_server_poll(mge_net_server* server, mge_net_event* out_event) {
    return server && server->events.poll(out_event);
}

bool mge_net_server_send(mge_net_server* server, mge_net_client_id client, mge_net_channel channel,
                         const void* data, size_t size) {
    return server && server->server->send(client, channelOf(channel), bytesOf(data, size));
}

void mge_net_server_broadcast(mge_net_server* server, mge_net_channel channel, const void* data,
                              size_t size) {
    if (server) server->server->broadcast(channelOf(channel), bytesOf(data, size));
}

void mge_net_server_kick(mge_net_server* server, mge_net_client_id client) {
    if (server) server->server->disconnect(client);
}

uint32_t mge_net_server_client_count(const mge_net_server* server) {
    return server ? static_cast<uint32_t>(server->server->clientCount()) : 0;
}

/* --- Client --- */

mge_net_client* mge_net_client_create(mge_net_transport* transport, const mge_net_config* config) {
    if (!transport || !transport->transport) {
        mge::c_impl::setLastError("mge_net_client_create: no transport");
        return nullptr;
    }
    auto* client = new mge_net_client();
    client->client = std::make_unique<net::NetClient>(*transport->transport, toConfig(config));
    return client;
}

void mge_net_client_destroy(mge_net_client* client) {
    delete client;
}

mge_result mge_net_client_connect(mge_net_client* client, const char* address, double now) {
    if (!client || !address) return MGE_ERROR_INVALID_ARGUMENT;
    const std::optional<net::Address> parsed = net::Address::parse(address);
    if (!parsed || !parsed->valid()) {
        mge::c_impl::setLastError(std::string("mge_net_client_connect: invalid address '") + address +
                                  "' (expected a.b.c.d:port)");
        return MGE_ERROR_INVALID_ARGUMENT;
    }
    client->client->connect(*parsed, now);
    return MGE_OK;
}

void mge_net_client_disconnect(mge_net_client* client) {
    if (client) client->client->disconnect();
}

void mge_net_client_update(mge_net_client* client, double now) {
    if (!client) return;
    client->client->update(now);
    client->events.push(client->client->events());
}

bool mge_net_client_poll(mge_net_client* client, mge_net_event* out_event) {
    return client && client->events.poll(out_event);
}

bool mge_net_client_send(mge_net_client* client, mge_net_channel channel, const void* data, size_t size) {
    return client && client->client->send(channelOf(channel), bytesOf(data, size));
}

mge_net_client_state mge_net_client_get_state(const mge_net_client* client) {
    return client ? static_cast<mge_net_client_state>(client->client->state()) : MGE_NET_CLIENT_DISCONNECTED;
}

mge_net_client_id mge_net_client_get_id(const mge_net_client* client) {
    return client ? client->client->id() : MGE_NET_NO_CLIENT;
}

float mge_net_client_rtt_ms(const mge_net_client* client) {
    return client ? client->client->stats().rttMs : 0.0f;
}

/* --- Replication --- */

mge_replication_server* mge_replication_server_create(mge_app* app, mge_net_server* server,
                                                      const char* const* components, size_t component_count) {
    if (!app || !app->world || !server) {
        mge::c_impl::setLastError("mge_replication_server_create: invalid app or server");
        return nullptr;
    }
    auto* r = new mge_replication_server();
    r->app = app;
    r->server = server;
    r->replication = std::make_unique<net::ReplicationServer>(
        app->world->registry(), mge::c_impl::appReflection(*app), *server->server,
        replicationConfig(components, component_count));
    r->replication->setInputFunction(inputFunction(r));
    mge::c_impl::addShutdownHook(*app, r, [r]() {
        r->replication.reset();
        r->app = nullptr;
    });
    return r;
}

void mge_replication_server_destroy(mge_replication_server* replication) {
    if (!replication) return;
    mge::c_impl::removeShutdownHook(replication->app, replication);
    delete replication;
}

mge_result mge_replication_server_replicate(mge_replication_server* replication, mge_entity entity,
                                            mge_net_client_id owner) {
    if (!replication || !replication->replication) return MGE_ERROR_INVALID_HANDLE;
    const mge::Entity e = mge::c_impl::toEngineEntity(entity);
    if (!replication->app->world->registry().valid(e)) return MGE_ERROR_INVALID_HANDLE;
    replication->replication->replicate(e, owner);
    return MGE_OK;
}

void mge_replication_server_set_input(mge_replication_server* replication, mge_net_input_fn fn,
                                      void* user_data) {
    if (!replication) return;
    replication->input = fn;
    replication->inputUser = user_data;
}

void mge_replication_server_update(mge_replication_server* replication, double now, float dt) {
    if (!replication || !replication->replication) return;
    replication->server->server->update(now);
    replication->server->events.push(replication->replication->update(now, dt));
}

mge_replication_client* mge_replication_client_create(mge_app* app, mge_net_client* client,
                                                      const char* const* components, size_t component_count) {
    if (!app || !app->world || !client) {
        mge::c_impl::setLastError("mge_replication_client_create: invalid app or client");
        return nullptr;
    }
    auto* r = new mge_replication_client();
    r->app = app;
    r->client = client;
    r->replication = std::make_unique<net::ReplicationClient>(
        app->world->registry(), mge::c_impl::appReflection(*app), *client->client,
        replicationConfig(components, component_count));
    r->replication->setInputFunction(inputFunction(r));
    mge::c_impl::addShutdownHook(*app, r, [r]() {
        r->replication.reset();
        r->app = nullptr;
    });
    return r;
}

void mge_replication_client_destroy(mge_replication_client* replication) {
    if (!replication) return;
    mge::c_impl::removeShutdownHook(replication->app, replication);
    delete replication;
}

void mge_replication_client_set_input(mge_replication_client* replication, mge_net_input_fn fn,
                                      void* user_data) {
    if (!replication) return;
    replication->input = fn;
    replication->inputUser = user_data;
}

void mge_replication_client_update(mge_replication_client* replication, double now, float dt,
                                   const void* input, size_t input_size) {
    if (!replication || !replication->replication) return;
    replication->client->client->update(now);
    replication->client->events.push(replication->replication->update(now, dt, bytesOf(input, input_size)));
}

void mge_replication_client_interpolate(mge_replication_client* replication, double now) {
    if (replication && replication->replication) replication->replication->interpolate(now);
}

mge_entity mge_replication_client_owned_entity(const mge_replication_client* replication) {
    if (!replication || !replication->replication) return MGE_NULL_ENTITY;
    return mge::c_impl::fromEngineEntity(replication->replication->ownedEntity());
}

uint32_t mge_replication_client_entity_count(const mge_replication_client* replication) {
    return replication && replication->replication
               ? static_cast<uint32_t>(replication->replication->entityCount())
               : 0;
}

} // extern "C"
// NOLINTEND(readability-identifier-naming)
