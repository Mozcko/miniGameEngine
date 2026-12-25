// Networking for Python (#383): transports, client/server sessions and replication, mirroring the C API's
// mge_net_* and mge_replication_* functions.
#include "Ecs.h"

#include <mge/net/NetSimulator.h>
#include <mge/net/Replication.h>
#include <mge/net/Session.h>
#include <mge/net/Transport.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace mge::python {

    namespace nb = nanobind;
    namespace net = mge::net;

    namespace {
        using Bytes = std::vector<std::uint8_t>;

        Bytes bytesOf(const nb::object& data) {
            if (nb::isinstance<nb::str>(data))
                throw nb::type_error("Expected bytes, not str: encode() it first");
            // bytes, bytearray, memoryview, array…: anything bytes() accepts, except an int (a size there)
            if (nb::isinstance<nb::int_>(data)) throw nb::type_error("Expected bytes, not int");
            const nb::bytes b(nb::module_::import_("builtins").attr("bytes")(data));
            const auto* p = reinterpret_cast<const std::uint8_t*>(b.c_str());
            return Bytes(p, p + b.size());
        }

        nb::bytes toPython(const Bytes& data) {
            return nb::bytes(reinterpret_cast<const char*>(data.data()), data.size());
        }

        struct PyTransport {
            std::shared_ptr<net::NetSimulator> simulator; // Of an endpoint: outlives it
            std::unique_ptr<net::Transport> transport;
        };

        net::SessionConfig configOf(std::uint32_t protocolId, double timeout, std::size_t maxClients = 16) {
            if (timeout <= 0.0) throw nb::value_error("timeout must be > 0");
            if (maxClients == 0) throw nb::value_error("max_clients must be > 0");
            net::SessionConfig config;
            config.protocolId = protocolId;
            config.timeout = timeout;
            config.maxClients = maxClients;
            return config;
        }

        // A session and its events, which replication hands over too
        struct PyNetServer {
            std::shared_ptr<PyTransport> transport;
            net::NetServer server;
            std::vector<net::NetEvent> events;

            PyNetServer(std::shared_ptr<PyTransport> t, const net::SessionConfig& config)
                : transport(std::move(t)), server(*transport->transport, config) {}
        };
        struct PyNetClient {
            std::shared_ptr<PyTransport> transport;
            net::NetClient client;
            std::vector<net::NetEvent> events;

            PyNetClient(std::shared_ptr<PyTransport> t, const net::SessionConfig& config)
                : transport(std::move(t)), client(*transport->transport, config) {}
        };

        void append(std::vector<net::NetEvent>& to, std::vector<net::NetEvent> events) {
            std::move(events.begin(), events.end(), std::back_inserter(to));
        }

        // What ReplicationServer and ReplicationClient share: the world, the session and the input callback
        template <typename Session, typename Replication> class PyReplication : public WorldUser {
        public:
            PyReplication(PyWorld& world, std::shared_ptr<Session> session,
                          std::optional<std::vector<std::string>> components)
                : m_world(&world), m_session(std::move(session)) {
                net::ReplicationConfig config;
                if (components) config.components = std::move(*components);
                for (const std::string& name : config.components)
                    if (!world.reflection().find(name))
                        throw nb::value_error(("Unknown component '" + name +
                                               "' (register Python classes with World.register_component)")
                                                  .c_str());
                m_replication = std::make_unique<Replication>(world.registry(), world.reflection(),
                                                              sessionOf(*m_session), config);
                m_replication->setInputFunction(
                    [this](mge::Registry&, mge::Entity entity, const Bytes& input, float dt) {
                        // An exception must not leave the replication half updated: update() raises it at its
                        // end
                        const nb::object fn = m_input; // It may replace itself with set_input()
                        if (fn.is_none() || m_error) return;
                        try {
                            fn(PyEntity(entity), toPython(input), dt);
                        } catch (nb::python_error& e) {
                            m_error = std::make_unique<nb::python_error>(std::move(e));
                        }
                    });
                world.addUser(this);
            }
            ~PyReplication() override {
                if (m_world) m_world->removeUser(this);
            }
            PyReplication(const PyReplication&) = delete;
            PyReplication& operator=(const PyReplication&) = delete;

            void setInput(nb::object fn) { m_input = std::move(fn); }
            const nb::object& input() const { return m_input; }

            // The world is gone (or was cleared): from now on the calls do nothing
            void close() override {
                m_world = nullptr;
                if (m_busy) return; // Cleared from the input callback: run() finishes the job
                m_replication.reset();
                m_input = nb::none();
            }

            Replication* replication() const { return m_replication.get(); }
            Session& session() const { return *m_session; }
            PyWorld* world() const { return m_world; }

            template <typename Fn> void run(Fn&& update) {
                if (!m_replication) return;
                if (m_busy) throw EngineError("update() called from its own input callback");
                m_busy = true;
                update();
                m_busy = false;
                if (!m_world)
                    close();
                else
                    m_world->purgeDead(); // Entities the server removed
                if (m_error) {
                    nb::python_error error = std::move(*m_error);
                    m_error.reset();
                    throw error;
                }
            }

        private:
            static net::NetServer& sessionOf(PyNetServer& s) { return s.server; }
            static net::NetClient& sessionOf(PyNetClient& s) { return s.client; }

            PyWorld* m_world = nullptr;
            std::shared_ptr<Session> m_session;
            std::unique_ptr<Replication> m_replication;
            nb::object m_input = nb::none();
            std::unique_ptr<nb::python_error> m_error;
            bool m_busy = false;
        };
        using PyReplicationServer = PyReplication<PyNetServer, net::ReplicationServer>;
        using PyReplicationClient = PyReplication<PyNetClient, net::ReplicationClient>;

        std::shared_ptr<PyTransport> required(std::shared_ptr<PyTransport> transport) {
            if (!transport) throw nb::type_error("A transport is required");
            return transport;
        }

        std::optional<net::ClientId> clientOrNone(net::ClientId id) {
            return id == net::kNoClient ? std::nullopt : std::optional<net::ClientId>(id);
        }
    } // namespace

    void initNet(nb::module_& m) {
        nb::enum_<net::Channel>(m, "NetChannel")
            .value("UNRELIABLE", net::Channel::Unreliable, "May be lost or arrive out of order (state).")
            .value("RELIABLE", net::Channel::Reliable, "Delivered once, in order (events, chat).");
        nb::enum_<net::NetEventType>(m, "NetEventType")
            .value("CONNECTED", net::NetEventType::Connected)
            .value("DISCONNECTED", net::NetEventType::Disconnected)
            .value("MESSAGE", net::NetEventType::Message);
        nb::enum_<net::DisconnectReason>(m, "DisconnectReason")
            .value("NONE", net::DisconnectReason::None)
            .value("REQUESTED", net::DisconnectReason::Requested)
            .value("TIMED_OUT", net::DisconnectReason::TimedOut)
            .value("REJECTED", net::DisconnectReason::Rejected)
            .value("SERVER_FULL", net::DisconnectReason::ServerFull)
            .value("KICKED", net::DisconnectReason::Kicked);
        nb::enum_<net::NetClient::State>(m, "NetClientState")
            .value("DISCONNECTED", net::NetClient::State::Disconnected)
            .value("CONNECTING", net::NetClient::State::Connecting)
            .value("CONNECTED", net::NetClient::State::Connected);

        nb::class_<net::NetEvent>(m, "NetEvent")
            .def_ro("type", &net::NetEvent::type)
            .def_prop_ro("client", [](const net::NetEvent& e) { return clientOrNone(e.client); })
            .def_ro("reason", &net::NetEvent::reason, "Of a disconnect.")
            .def_prop_ro("channel", [](const net::NetEvent& e) { return e.message.channel; })
            .def_prop_ro("data", [](const net::NetEvent& e) { return toPython(e.message.data); });

        nb::class_<PyTransport>(m, "NetTransport", "Sends and receives datagrams.")
            .def_static(
                "udp",
                [](std::uint16_t port) {
                    auto transport = std::make_shared<PyTransport>();
                    transport->transport = net::UdpTransport::open(port);
                    if (!transport->transport)
                        throw EngineError("Can't open UDP port " + std::to_string(port));
                    return transport;
                },
                nb::arg("port") = 0, "A UDP socket on all interfaces (0 = any free port).")
            .def_prop_ro("port", [](const PyTransport& t) { return t.transport->localAddress().port; });

        nb::class_<net::NetSimulator>(m, "NetSimulator",
                                      "A deterministic network inside the process, on a clock you advance: "
                                      "for tests with latency and loss.")
            .def(nb::init<std::uint64_t>(), nb::arg("seed") = 1)
            .def(
                "endpoint",
                [](std::shared_ptr<net::NetSimulator> simulator, std::uint16_t port) {
                    if (port == 0) throw nb::value_error("endpoint(): the port can't be 0");
                    auto transport = std::make_shared<PyTransport>();
                    transport->transport = simulator->createEndpoint(port);
                    transport->simulator = std::move(simulator);
                    return transport;
                },
                nb::arg("port"), "A transport at 127.0.0.1:port.")
            .def(
                "set_conditions",
                [](net::NetSimulator& s, float latency, float jitter, float loss, float duplicate) {
                    s.setConditions({latency, jitter, loss, duplicate});
                },
                nb::arg("latency_ms") = 0.0f, nb::arg("jitter_ms") = 0.0f, nb::arg("loss") = 0.0f,
                nb::arg("duplicate") = 0.0f, "One-way latency; loss and duplicate from 0 to 1.")
            .def(
                "advance",
                [](net::NetSimulator& s, double seconds) {
                    if (seconds > 0.0) s.advance(seconds);
                },
                nb::arg("seconds"))
            .def_prop_ro("now", &net::NetSimulator::now, "Seconds.");

        const std::uint32_t protocol = net::SessionConfig{}.protocolId;
        nb::class_<PyNetServer>(m, "NetServer", "Accepts clients on a transport. Call update() every tick.")
            .def(
                "__init__",
                [](PyNetServer* self, std::shared_ptr<PyTransport> transport, std::uint32_t protocolId,
                   double timeout, std::size_t maxClients) {
                    new (self) PyNetServer(required(std::move(transport)),
                                           configOf(protocolId, timeout, maxClients));
                },
                nb::arg("transport"), nb::arg("protocol_id") = protocol, nb::arg("timeout") = 5.0,
                nb::arg("max_clients") = 16,
                "protocol_id must be the same on both sides; timeout: seconds of silence before a "
                "disconnect.")
            .def(
                "update",
                [](PyNetServer& s, double now) {
                    s.server.update(now);
                    append(s.events, s.server.events());
                },
                nb::arg("now"), "Seconds, from any clock that only goes forward.")
            .def(
                "events", [](PyNetServer& s) { return std::exchange(s.events, {}); },
                "The NetEvents since the last call.")
            .def(
                "send",
                [](PyNetServer& s, net::ClientId client, const nb::object& data, net::Channel channel) {
                    return s.server.send(client, channel, bytesOf(data));
                },
                nb::arg("client"), nb::arg("data"), nb::arg("channel") = net::Channel::Reliable,
                "False: unknown client, more than 1024 bytes, or too many unacknowledged messages.")
            .def(
                "broadcast",
                [](PyNetServer& s, const nb::object& data, net::Channel channel) {
                    s.server.broadcast(channel, bytesOf(data));
                },
                nb::arg("data"), nb::arg("channel") = net::Channel::Reliable)
            .def(
                "kick", [](PyNetServer& s, net::ClientId client) { s.server.disconnect(client); },
                nb::arg("client"))
            .def_prop_ro("clients", [](const PyNetServer& s) { return s.server.clients(); })
            .def_prop_ro("client_count", [](const PyNetServer& s) { return s.server.clientCount(); });

        nb::class_<PyNetClient>(m, "NetClient", "Connects to one NetServer. Call update() every tick.")
            .def(
                "__init__",
                [](PyNetClient* self, std::shared_ptr<PyTransport> transport, std::uint32_t protocolId,
                   double timeout) {
                    new (self) PyNetClient(required(std::move(transport)), configOf(protocolId, timeout));
                },
                nb::arg("transport"), nb::arg("protocol_id") = protocol, nb::arg("timeout") = 5.0)
            .def(
                "connect",
                [](PyNetClient& c, const std::string& address, double now) {
                    const std::optional<net::Address> parsed = net::Address::parse(address);
                    if (!parsed || !parsed->valid())
                        throw nb::value_error(
                            ("Invalid address '" + address + "' (expected a.b.c.d:port)").c_str());
                    c.client.connect(*parsed, now);
                },
                nb::arg("address"), nb::arg("now"), "address: \"127.0.0.1:7777\".")
            .def("disconnect", [](PyNetClient& c) { c.client.disconnect(); })
            .def(
                "update",
                [](PyNetClient& c, double now) {
                    c.client.update(now);
                    append(c.events, c.client.events());
                },
                nb::arg("now"))
            .def(
                "events", [](PyNetClient& c) { return std::exchange(c.events, {}); },
                "The NetEvents since the last call.")
            .def(
                "send",
                [](PyNetClient& c, const nb::object& data, net::Channel channel) {
                    return c.client.send(channel, bytesOf(data));
                },
                nb::arg("data"), nb::arg("channel") = net::Channel::Reliable)
            .def_prop_ro("state", [](const PyNetClient& c) { return c.client.state(); })
            .def_prop_ro(
                "id", [](const PyNetClient& c) { return clientOrNone(c.client.id()); },
                "The server's id for this client, or None.")
            .def_prop_ro(
                "rtt_ms", [](const PyNetClient& c) { return c.client.stats().rttMs; },
                "Smoothed round trip.");

        using Components = std::optional<std::vector<std::string>>;
        const char* componentsDoc =
            "components: names of the replicated components (default: Transform), the same on both sides. "
            "Python classes need World.register_component.";
        const char* inputDoc =
            "fn(entity, input: bytes, dt) applies one input to its entity. The same function runs on the "
            "server and on the client that owns the entity (prediction).";

        nb::class_<PyReplicationServer>(m, "ReplicationServer",
                                        "Sends the replicated entities of a world to every client.")
            .def(
                "__init__",
                [](PyReplicationServer* self, PyWorld& world, std::shared_ptr<PyNetServer> server,
                   Components components) {
                    if (!server) throw nb::type_error("A server is required");
                    new (self) PyReplicationServer(world, std::move(server), std::move(components));
                },
                nb::arg("world"), nb::arg("server"), nb::arg("components") = nb::none(), componentsDoc)
            .def(
                "replicate",
                [](PyReplicationServer& r, PyEntity entity, std::optional<net::ClientId> owner) {
                    if (!r.replication()) return;
                    if (!r.world()->isAlive(entity)) throw nb::value_error("The entity isn't alive");
                    r.replication()->replicate(entity.toEngine(), owner.value_or(net::kNoClient));
                },
                nb::arg("entity"), nb::arg("owner") = nb::none(),
                "owner: the client whose inputs control it (None = the server's).")
            .def("set_input", &PyReplicationServer::setInput, nb::arg("fn").none(), inputDoc)
            .def(
                "update",
                [](PyReplicationServer& r, double now, float dt) {
                    r.run([&] {
                        r.session().server.update(now);
                        append(r.session().events, r.replication()->update(now, dt));
                    });
                },
                nb::arg("now"), nb::arg("dt"),
                "Every fixed step: updates the session too (its events() has the connects), applies the "
                "inputs and sends snapshots.");

        nb::class_<PyReplicationClient>(m, "ReplicationClient",
                                        "Mirrors the server's replicated entities in a world.")
            .def(
                "__init__",
                [](PyReplicationClient* self, PyWorld& world, std::shared_ptr<PyNetClient> client,
                   Components components) {
                    if (!client) throw nb::type_error("A client is required");
                    new (self) PyReplicationClient(world, std::move(client), std::move(components));
                },
                nb::arg("world"), nb::arg("client"), nb::arg("components") = nb::none(), componentsDoc)
            .def("set_input", &PyReplicationClient::setInput, nb::arg("fn").none(), inputDoc)
            .def(
                "update",
                [](PyReplicationClient& r, double now, float dt, const nb::object& input) {
                    const Bytes bytes = bytesOf(input);
                    r.run([&] {
                        r.session().client.update(now);
                        append(r.session().events, r.replication()->update(now, dt, bytes));
                    });
                },
                nb::arg("now"), nb::arg("dt"), nb::arg("input") = nb::bytes("", 0),
                "Every fixed step: sends this step's input, predicts the owned entity and applies "
                "snapshots. Updates the session too.")
            .def(
                "interpolate",
                [](PyReplicationClient& r, double now) {
                    if (r.replication()) r.replication()->interpolate(now);
                },
                nb::arg("now"), "Before drawing: places the remote entities between two snapshots.")
            .def_prop_ro(
                "owned_entity",
                [](const PyReplicationClient& r) -> std::optional<PyEntity> {
                    const mge::Entity e = r.replication() ? r.replication()->ownedEntity() : mge::kNullEntity;
                    return e.isNull() ? std::nullopt : std::optional<PyEntity>(PyEntity(e));
                },
                "The entity this client controls, or None.")
            .def_prop_ro("entity_count", [](const PyReplicationClient& r) {
                return r.replication() ? r.replication()->entityCount() : 0;
            });
    }

} // namespace mge::python
