#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Networking (#223, ADR 0011), layer 1: datagram transports. A Transport sends and receives unreliable,
// unordered datagrams. UdpTransport uses real sockets; NetSimulator (NetSimulator.h) is an in-process network
// with latency, jitter, loss and duplication for deterministic tests. Connection/NetServer/NetClient build
// reliability and sessions on top of any Transport.
namespace mge::net {

    struct Address {
        std::uint32_t ipv4 = 0; // Host order: 127.0.0.1 = 0x7f000001
        std::uint16_t port = 0;

        static Address loopback(std::uint16_t port) { return {0x7f000001u, port}; }
        // "a.b.c.d:port" (or "localhost:port"); nullopt if malformed
        static std::optional<Address> parse(std::string_view text);
        std::string toString() const;
        bool valid() const { return port != 0; }
        bool operator==(const Address& o) const { return ipv4 == o.ipv4 && port == o.port; }
        bool operator!=(const Address& o) const { return !(*this == o); }
        bool operator<(const Address& o) const { return ipv4 != o.ipv4 ? ipv4 < o.ipv4 : port < o.port; }
    };

    struct Datagram {
        Address from;
        std::vector<std::uint8_t> data;
    };

    class Transport {
    public:
        static constexpr std::size_t kMaxDatagram = 1400; // Bytes; larger sends fail

        virtual ~Transport() = default;
        virtual bool send(const Address& to, const std::uint8_t* data, std::size_t size) = 0;
        // Next received datagram, or nullopt when none is waiting (never blocks)
        virtual std::optional<Datagram> receive() = 0;
        virtual Address localAddress() const = 0;
    };

    // UDP socket (IPv4, non-blocking). Binds to `port` (0 = any free port) on all interfaces. Null if it
    // can't, which is always the case in WebAssembly.
    class UdpTransport final : public Transport {
    public:
        static std::unique_ptr<UdpTransport> open(std::uint16_t port = 0);
        ~UdpTransport() override;
        UdpTransport(const UdpTransport&) = delete;
        UdpTransport& operator=(const UdpTransport&) = delete;

        bool send(const Address& to, const std::uint8_t* data, std::size_t size) override;
        std::optional<Datagram> receive() override;
        Address localAddress() const override { return m_local; }

    private:
        UdpTransport() = default;
        std::intptr_t m_socket = -1;
        Address m_local;
    };

} // namespace mge::net
