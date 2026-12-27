#include <mge/net/NetSimulator.h>

#include <algorithm>
#include <iterator>

namespace mge::net {

    class NetSimulator::Endpoint final : public Transport {
    public:
        Endpoint(NetSimulator& net, Address address) : m_net(&net), m_address(address) {
            m_net->m_inboxes[address] = &m_inbox;
        }
        ~Endpoint() override {
            if (m_net) m_net->detach(m_address);
        }
        bool send(const Address& to, const std::uint8_t* data, std::size_t size) override {
            if (!m_net || size > kMaxDatagram) return false;
            m_net->submit(m_address, to, data, size);
            return true;
        }
        std::optional<Datagram> receive() override {
            if (m_inbox.empty()) return std::nullopt;
            Datagram d = std::move(m_inbox.front());
            m_inbox.pop_front();
            return d;
        }
        Address localAddress() const override { return m_address; }

    private:
        NetSimulator* m_net;
        Address m_address;
        std::deque<Datagram> m_inbox;
    };

    NetSimulator::NetSimulator(std::uint64_t seed) : m_rng(seed, 0x6e6574u) {}

    NetSimulator::~NetSimulator() = default;

    std::unique_ptr<Transport> NetSimulator::createEndpoint(std::uint16_t port) {
        return std::make_unique<Endpoint>(*this, Address::loopback(port));
    }

    void NetSimulator::setLink(const Address& from, const Address& to, const LinkConditions& conditions) {
        m_links[{from, to}] = conditions;
    }

    void NetSimulator::setPartitioned(const Address& a, bool partitioned) {
        m_partitioned[a] = partitioned;
    }

    void NetSimulator::detach(const Address& address) {
        m_inboxes.erase(address);
    }

    void NetSimulator::submit(const Address& from, const Address& to, const std::uint8_t* data,
                              std::size_t size) {
        ++m_stats.sent;
        const auto link = m_links.find({from, to});
        const LinkConditions& c = link != m_links.end() ? link->second : m_conditions;
        const auto cut = [&](const Address& a) {
            const auto it = m_partitioned.find(a);
            return it != m_partitioned.end() && it->second;
        };
        // Draw every random number in a fixed order so results don't depend on the conditions
        const float lossRoll = m_rng.nextFloat01();
        const float dupRoll = m_rng.nextFloat01();
        const float jitter1 = m_rng.nextFloat01() * 2.0f - 1.0f;
        const float jitter2 = m_rng.nextFloat01() * 2.0f - 1.0f;
        if (cut(from) || cut(to) || lossRoll < c.loss) {
            ++m_stats.dropped;
            return;
        }
        const int copies = dupRoll < c.duplicate ? 2 : 1;
        if (copies == 2) ++m_stats.duplicated;
        for (int i = 0; i < copies; ++i) {
            const float delayMs = std::max(0.0f, c.latencyMs + c.jitterMs * (i == 0 ? jitter1 : jitter2));
            InFlight packet{m_now + double(delayMs) / 1000.0, m_order++, from, to,
                            std::vector<std::uint8_t>(data, data + size)};
            m_inFlight.push_back(std::move(packet));
        }
    }

    void NetSimulator::advance(double seconds) {
        m_now += std::max(seconds, 0.0);
        std::vector<InFlight> due;
        auto split = std::partition(m_inFlight.begin(), m_inFlight.end(),
                                    [&](const InFlight& p) { return p.arrival > m_now; });
        std::move(split, m_inFlight.end(), std::back_inserter(due));
        m_inFlight.erase(split, m_inFlight.end());
        std::sort(due.begin(), due.end(), [](const InFlight& a, const InFlight& b) {
            return a.arrival != b.arrival ? a.arrival < b.arrival : a.order < b.order;
        });
        for (InFlight& p : due) {
            const auto inbox = m_inboxes.find(p.to);
            if (inbox == m_inboxes.end()) {
                ++m_stats.dropped; // Nobody listening
                continue;
            }
            inbox->second->push_back(Datagram{p.from, std::move(p.data)});
            ++m_stats.delivered;
        }
    }

} // namespace mge::net
