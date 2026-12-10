#pragma once

#include <mge/core/Random.h>
#include <mge/net/Transport.h>

#include <deque>
#include <map>
#include <memory>
#include <vector>

// A deterministic in-process network for tests (#223): endpoints exchange datagrams through links with
// latency, jitter, loss and duplication drawn from a seeded PCG32, on a clock the test advances. Two clients
// and a server can run in one process, step by step, with the same results on every run and platform.
//
//     NetSimulator net(42);
//     net.setConditions({150.0f, 20.0f, 0.05f});        // 150 ms ± 20 ms, 5 % loss
//     auto server = net.createEndpoint(4000), client = net.createEndpoint(5000);
//     ... each step: net.advance(1.0 / 60); serverEndpoint.update(net.now()); …
namespace mge::net {

    struct LinkConditions {
        float latencyMs = 0.0f; // One way
        float jitterMs = 0.0f;  // ± uniform
        float loss = 0.0f;      // 0..1
        float duplicate = 0.0f; // 0..1
    };

    class NetSimulator {
    public:
        struct Stats {
            std::uint64_t sent = 0, delivered = 0, dropped = 0, duplicated = 0;
        };

        explicit NetSimulator(std::uint64_t seed = 1);
        ~NetSimulator();
        NetSimulator(const NetSimulator&) = delete;
        NetSimulator& operator=(const NetSimulator&) = delete;

        // An endpoint at 127.0.0.1:port (the simulator must outlive it)
        std::unique_ptr<Transport> createEndpoint(std::uint16_t port);
        void setConditions(const LinkConditions& conditions) { m_conditions = conditions; }
        // Conditions for datagrams sent from `from` to `to` (overrides the default)
        void setLink(const Address& from, const Address& to, const LinkConditions& conditions);
        void setPartitioned(const Address& a, bool partitioned); // Drops everything to and from `a`

        void advance(double seconds); // Moves the clock and delivers what arrived
        double now() const { return m_now; }
        const Stats& stats() const { return m_stats; }

    private:
        class Endpoint;
        friend class Endpoint;
        struct InFlight {
            double arrival;
            std::uint64_t order; // Stable tie-break
            Address from, to;
            std::vector<std::uint8_t> data;
        };
        void submit(const Address& from, const Address& to, const std::uint8_t* data, std::size_t size);
        void detach(const Address& address);

        Pcg32 m_rng;
        double m_now = 0.0;
        std::uint64_t m_order = 0;
        LinkConditions m_conditions;
        std::map<std::pair<Address, Address>, LinkConditions> m_links;
        std::map<Address, bool> m_partitioned;
        std::vector<InFlight> m_inFlight;
        std::map<Address, std::deque<Datagram>*> m_inboxes;
        Stats m_stats;
    };

} // namespace mge::net
