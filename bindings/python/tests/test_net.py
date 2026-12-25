"""Networking (#383): sessions, and replication between two worlds, on a simulated network."""

import gc
import struct
import weakref

import mge
import pytest

STEP = 1 / 60


class Link:
    """A server and a client, on their own endpoints of a simulator."""

    def __init__(self, port=4000, latency_ms=20.0):
        self.sim = mge.NetSimulator(seed=7)
        self.sim.set_conditions(latency_ms=latency_ms)
        self.server = mge.NetServer(self.sim.endpoint(port))
        self.client = mge.NetClient(self.sim.endpoint(port + 1))
        self.address = f"127.0.0.1:{port}"

    def run(self, seconds, update=None):
        """Steps both sides and returns the (server, client) events."""
        server_events, client_events = [], []
        for _ in range(round(seconds / STEP)):
            if update:
                update(self.sim.now)
            else:
                self.client.update(self.sim.now)
                self.server.update(self.sim.now)
            server_events += self.server.events()
            client_events += self.client.events()
            self.sim.advance(STEP)
        return server_events, client_events


def test_session():
    link = Link()
    with pytest.raises(ValueError, match="not an address"):
        link.client.connect("not an address", 0.0)
    assert link.client.state == mge.NetClientState.DISCONNECTED and link.client.id is None
    link.client.connect(link.address, 0.0)
    assert link.client.state == mge.NetClientState.CONNECTING

    server_events, client_events = link.run(0.5)
    (joined,) = server_events
    assert joined.type == mge.NetEventType.CONNECTED and joined.client == link.client.id
    assert [e.type for e in client_events] == [mge.NetEventType.CONNECTED]
    assert link.server.clients == [link.client.id] and link.server.client_count == 1

    assert link.server.send(joined.client, b"hello\x00!")
    assert link.client.send(bytearray(b"hi"), mge.NetChannel.UNRELIABLE)
    link.server.broadcast(memoryview(b"all"))
    server_events, client_events = link.run(0.5)
    assert [(e.data, e.channel) for e in server_events] == [(b"hi", mge.NetChannel.UNRELIABLE)]
    assert [e.data for e in client_events] == [b"hello\x00!", b"all"]
    assert client_events[0].channel == mge.NetChannel.RELIABLE
    assert 30 < link.client.rtt_ms < 120

    assert not link.server.send(99, b"nobody")
    assert not link.client.send(bytes(2000))  # Larger than a message can be
    for bad in ("text", 5):
        with pytest.raises(TypeError, match="bytes"):
            link.client.send(bad)

    link.server.kick(joined.client)
    _, client_events = link.run(0.5)
    assert [(e.type, e.reason) for e in client_events] == [
        (mge.NetEventType.DISCONNECTED, mge.DisconnectReason.KICKED)
    ]
    assert link.server.client_count == 0


def test_config_and_full_server():
    sim = mge.NetSimulator()
    server = mge.NetServer(sim.endpoint(1), protocol_id=5, max_clients=1)
    clients = [
        mge.NetClient(sim.endpoint(2), protocol_id=5),
        mge.NetClient(sim.endpoint(3), protocol_id=5),
        mge.NetClient(sim.endpoint(4), timeout=0.3),  # Another game: ignored
    ]
    reasons = {}
    for i, client in enumerate(clients):
        client.connect("127.0.0.1:1", sim.now)
        for _ in range(30):
            server.update(sim.now)
            client.update(sim.now)
            for event in client.events():
                reasons[i] = event.reason
            sim.advance(STEP)
    assert reasons == {
        0: mge.DisconnectReason.NONE,
        1: mge.DisconnectReason.SERVER_FULL,
        2: mge.DisconnectReason.TIMED_OUT,
    }
    with pytest.raises(ValueError):
        sim.endpoint(0)
    with pytest.raises(ValueError):
        mge.NetServer(sim.endpoint(5), max_clients=0)
    with pytest.raises(ValueError):
        mge.NetClient(sim.endpoint(6), timeout=0)


def test_udp():
    transport = mge.NetTransport.udp()
    assert transport.port > 0
    with pytest.raises(mge.EngineError, match="UDP port"):
        mge.NetTransport.udp(transport.port)  # Taken


class Health:
    def __init__(self):
        self.points = 100


def worlds():
    server, client = mge.World(), mge.World()
    for world in (server, client):
        world.register_component(Health)
    return server, client


def test_replication():
    link = Link(5000)
    server_world, client_world = worlds()
    names = ["Transform", "Health"]
    server = mge.ReplicationServer(server_world, link.server, names)
    client = mge.ReplicationClient(client_world, link.client, names)

    crate = server_world.create()
    server_world.add(crate, mge.Transform(mge.Vec3(3, 4, 5)))
    server_world.add(crate, Health())
    server.replicate(crate)

    def update(now):
        client.update(now, STEP)
        server.update(now, STEP)
        client.interpolate(now)

    link.client.connect(link.address, 0.0)
    server_events, _ = link.run(1.0, update)
    assert [e.type for e in server_events] == [mge.NetEventType.CONNECTED]
    assert client.entity_count == 1 and client.owned_entity is None
    ((copy, transform, health),) = client_world.each(mge.Transform, Health)
    assert (transform.position.x, transform.position.y) == (3.0, 4.0)
    assert health.points == 100

    server_world.get(crate, Health).points = 40
    server_world.get(crate, mge.Transform).position = mge.Vec3(6, 4, 5)
    link.run(1.0, update)
    assert client_world.get(copy, Health).points == 40
    assert client_world.get(copy, mge.Transform).position.x == pytest.approx(6.0)

    server_world.destroy(crate)
    link.run(1.0, update)
    assert client.entity_count == 0 and not client_world.is_alive(copy)
    assert list(client_world.each(Health)) == []

    with pytest.raises(ValueError, match="alive"):
        server.replicate(crate)
    with pytest.raises(ValueError, match="Nothing"):
        mge.ReplicationServer(server_world, link.server, ["Nothing"])


def test_prediction_and_input_errors():
    link = Link(6000, latency_ms=50.0)
    server_world, client_world = worlds()
    server = mge.ReplicationServer(server_world, link.server)
    client = mge.ReplicationClient(client_world, link.client)

    def mover(world):
        def apply(entity, data, dt):
            if data:
                world.get(entity, mge.Transform).position += mge.Vec3(struct.unpack("<f", data)[0] * dt, 0, 0)

        return apply

    server.set_input(mover(server_world))
    client.set_input(mover(client_world))
    player = server_world.create()
    server_world.add(player, mge.Transform())
    speed = 0.0

    def update(now):
        client.update(now, STEP, struct.pack("<f", speed))
        server.update(now, STEP)
        for event in link.server.events():
            if event.type == mge.NetEventType.CONNECTED:
                server.replicate(player, owner=event.client)

    link.client.connect(link.address, 0.0)
    link.run(1.0, update)
    mine = client.owned_entity
    assert mine is not None and client_world.is_alive(mine)

    speed = 6.0
    update(link.sim.now)  # Predicted at once, before the server knows
    assert client_world.get(mine, mge.Transform).position.x == pytest.approx(0.1)
    assert server_world.get(player, mge.Transform).position.x == 0.0
    link.run(0.5, update)
    speed = 0.0
    link.run(0.5, update)
    here = client_world.get(mine, mge.Transform).position.x
    assert here > 2.9 and server_world.get(player, mge.Transform).position.x == pytest.approx(here, abs=1e-3)

    def broken(entity, data, dt):
        raise RuntimeError("game bug")

    client.set_input(broken)
    with pytest.raises(RuntimeError, match="game bug"):
        client.update(link.sim.now, STEP, b"x")
    client.set_input(None)
    client.update(link.sim.now, STEP, b"x")


def test_replication_stops_with_its_app():
    class Game(mge.Application):
        def on_init(self):
            self.link = Link(7000)
            self.replication = mge.ReplicationServer(self.world, self.link.server)
            self.replication.set_input(self.apply)  # A cycle through C++: dropped at shutdown

        def apply(self, entity, data, dt):
            pass

        def on_update(self, dt):
            self.replication.update(self.time.elapsed, dt)

    app = Game(headless=True, max_frames=3)
    assert app.run() == 0
    app.replication.update(1.0, STEP)  # Nothing left to do
    ref = weakref.ref(app)
    del app
    gc.collect()
    assert ref() is None
