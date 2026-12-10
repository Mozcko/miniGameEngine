# 0011. Networking: an in-house UDP transport, client–server sessions, then replication and rollback

- Status: Accepted
- Date: 2026-12-10
- Issues: #223

## Context

Co-op and multiplayer games need a transport, sessions, state replication with prediction, and, for fighting
and action games, rollback. #223 asked for an ADR on three questions:

- the transport library (ENet or GameNetworkingSockets);
- the topology;
- NAT traversal.

It also asked for deterministic tests: a simulated network with latency, jitter and loss that CI covers without
real sockets.

## Decision

- **Transport: in-house, small, on UDP.** The `mge_net` module (headless, always built) defines a `Transport`
  interface with two implementations:
  - `UdpTransport`: IPv4, non-blocking, POSIX and Winsock.
  - `NetSimulator`: an in-process network with seeded latency, jitter, loss, duplication and partitions on a
    manual clock, so tests are bit-for-bit repeatable.
- **Reliability: the classic design behind ENet-style protocols.** `Connection` puts on every packet a 16-bit
  sequence number, the latest received sequence and a 32-bit ack field.
  - Reliable messages are resent until a packet that carried them is acked, then delivered once and in order.
  - Unreliable messages are sent once.
  - The connection keeps RTT and loss estimates.
- **Topology: client–server first.** `NetServer` and `NetClient` work as follows:
  - Handshake: a padded CONNECT (so replies are never larger than requests), then ACCEPT or REJECT.
  - Session keys on every packet, so stray datagrams are ignored.
  - Keep-alives, timeouts, kicks and a server-full rejection.
  - A listen server is a `NetServer` plus a local player in the same process.
- **Not in this module yet: NAT traversal or relays.** Games on the internet need a reachable host or a port
  forward, and LAN games work as is. A platform layer (Steam, EOS) or a relay is a later, optional module.
- **Next parts of #223, built on these layers:**
  - Replication: network ids, reflected-component snapshots (ADR 0007) with delta compression, interpolation
    for remote entities, and client prediction with reconciliation.
  - RPC events.
  - The lobby flow.
  - A rollback session (save/restore through the scene serializer, input delay, resimulation) on the engine's
    deterministic fixed step.

## Alternatives

- **ENet.** It is mature and small, but it brings its own allocation, timing and socket loop. We would still
  need a test transport around it to get deterministic simulated tests, and its channel model gives us little
  over a few hundred lines we fully control.
- **GameNetworkingSockets.** Encryption, relays and P2P are attractive. But the dependency is heavy
  (protobuf, OpenSSL or libsodium), its packaging cost is high, and it is hard to run deterministically in CI.
  It may come back as an optional transport behind the same `Transport` interface.

## Consequences

- Networking adds no dependency and stays headless. CI tests two clients and a server at the acceptance
  conditions (150 ms, 5 % loss) without sockets, plus one real localhost UDP round trip.
- No encryption or authentication beyond session keys. Games that need security must add it, or use a future
  GNS or platform transport.
- Interfaces are polled with explicit time (`update(now)`), so the same code runs on the game clock, in tests on
  the simulator's clock, and later in rollback resimulation.
