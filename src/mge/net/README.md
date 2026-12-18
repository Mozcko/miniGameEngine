# mge_net – networking (#223, ADR 0011)

Headless networking, always built. It has three layers, and every one is polled with an explicit time
(`update(now)`), so the same code runs on the game clock and in deterministic tests.

| File | What |
|---|---|
| `Transport.h/.cpp` | `Address` (IPv4 + port, `parse`/`toString`). `Transport` interface: datagrams, non-blocking. `UdpTransport::open(port)` (POSIX / Winsock). |
| `NetSimulator.h/.cpp` | An in-process network for tests. Seeded latency, jitter, loss and duplication; per-link conditions; partitions. Runs on a manual clock (`advance`, `now`). |
| `Connection.h/.cpp` | Reliability over datagrams. Sequence, ack and ack-bits headers. Reliable messages are resent until acked and delivered once, in order; unreliable messages are sent once. RTT and loss estimates. |
| `Replication.h/.cpp` | Layer 4. `ReplicationServer` / `ReplicationClient` replicate the entities that have a `NetworkId`, sending the listed reflected components.<br>• **Snapshots:** delta-compressed per client against its last ack and split to fit in messages. Each one carries the server's time.<br>• **Remote entities:** interpolated `interpolationDelay` in the past on a smooth playback clock.<br>• **The owned entity:** predicted with the game's `InputFunction`; the server queues inputs in a jitter buffer; the client rewinds to the server state and replays its unacknowledged inputs.<br>• **Events:** named JSON RPCs in both directions.<br>• **Interest management (#374):** with `interestRadius` each client gets only the entities near its focus (owned entity or `setFocus`), its own and `alwaysRelevant` ones; `snapshotByteBudget` caps each snapshot, sending changed entities by accumulated priority; `clientStats` reports what was sent.<br>• **Compact snapshots (#375):** binary headers; `compactTransforms` quantizes Transforms (cell + offset, smallest-three rotation); `stats()` gives bytes/s per client and component.<br>• **Lag compensation (#376):** inputs carry the client's view time; `rewind(viewTime(client), client)` moves the other replicated Transforms back to it from `historySeconds` of history, `restore()` undoes it. |
| `Rollback.h/.cpp` | `RollbackSession` (GGPO-style): input delay, prediction of missing remote inputs, and save/restore + resimulation when a prediction was wrong (at most `maxRollback` frames, else it stalls). Transport-agnostic: `messages()` / `receive()`. |
| `Lobby.h/.cpp` | `LobbyHost` / `LobbyClient`: join by address with a name, ready flags, the host's authoritative player list, and `start(settings)`. |
| `Session.h/.cpp` | Client–server sessions. `NetServer`: accept, reject when full, session keys, keep-alives, timeouts, kick, broadcast, per-client stats. `NetClient`: connect with retries, timeouts, disconnect. Events: `Connected`, `Disconnected` (with a reason), `Message`. |
| `BitStream.h/.cpp` | Bit packing for compact snapshots: `BitWriter` / `BitReader` (LSB-first, past-end reads set an error flag and return 0), quantized floats and smallest-three quaternions (32 bits). |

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
one real UDP round trip on localhost. The replication test runs two clients walking squares at 150 ms and 5 % loss:
prediction never needs a correction, remote players move without jumps, and every view converges on the server.
The rollback test runs two peers at 100 ms and 5 % loss through 600 frames: dozens of rollbacks, no stalls, and
both end bit-identical to a run with every input known.
