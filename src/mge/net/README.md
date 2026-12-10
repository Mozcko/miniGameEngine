# mge_net – networking (#223, ADR 0011)

Headless networking, always built. It has three layers, and every one is polled with an explicit time
(`update(now)`), so the same code runs on the game clock and in deterministic tests.

| File | What |
|---|---|
| `Transport.h/.cpp` | `Address` (IPv4 + port, `parse`/`toString`). `Transport` interface: datagrams, non-blocking. `UdpTransport::open(port)` (POSIX / Winsock). |
| `NetSimulator.h/.cpp` | An in-process network for tests. Seeded latency, jitter, loss and duplication; per-link conditions; partitions. Runs on a manual clock (`advance`, `now`). |
| `Connection.h/.cpp` | Reliability over datagrams. Sequence, ack and ack-bits headers. Reliable messages are resent until acked and delivered once, in order; unreliable messages are sent once. RTT and loss estimates. |
| `Session.h/.cpp` | Client–server sessions. `NetServer`: accept, reject when full, session keys, keep-alives, timeouts, kick, broadcast, per-client stats. `NetClient`: connect with retries, timeouts, disconnect. Events: `Connected`, `Disconnected` (with a reason), `Message`. |

```cpp
auto socket = mge::net::UdpTransport::open(7777);           // Server
mge::net::NetServer server(*socket);
// … each tick:
server.update(time().elapsed());
for (const auto& e : server.events())
    if (e.type == mge::net::NetEventType::Message) server.broadcast(mge::net::Channel::Reliable, e.message.data);

auto clientSocket = mge::net::UdpTransport::open();         // Client
mge::net::NetClient client(*clientSocket);
client.connect(*mge::net::Address::parse("127.0.0.1:7777"), now);
client.send(mge::net::Channel::Unreliable, snapshotBytes);
```

Tests (`tests/net/`) run a server and two clients through `NetSimulator` at 150 ms latency and 5 % loss, and do
one real UDP round trip on localhost. Replication, prediction, lobbies and rollback build on these layers in the
next parts of #223.
