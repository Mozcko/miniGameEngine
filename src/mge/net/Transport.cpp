#include <mge/net/Transport.h>

#include <mge/core/Log.h>

#include <charconv>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mge::net {

    std::optional<Address> Address::parse(std::string_view text) {
        const std::size_t colon = text.rfind(':');
        if (colon == std::string_view::npos) return std::nullopt;
        const std::string_view host = text.substr(0, colon);
        const std::string_view portText = text.substr(colon + 1);
        unsigned port = 0;
        const auto portResult = std::from_chars(portText.data(), portText.data() + portText.size(), port);
        if (portResult.ec != std::errc() || portResult.ptr != portText.data() + portText.size() ||
            port == 0 || port > 65535)
            return std::nullopt;
        Address address;
        address.port = std::uint16_t(port);
        if (host == "localhost") {
            address.ipv4 = 0x7f000001u;
            return address;
        }
        std::uint32_t ip = 0;
        std::size_t start = 0;
        for (int part = 0; part < 4; ++part) {
            const std::size_t end = part < 3 ? host.find('.', start) : host.size();
            if (end == std::string_view::npos) return std::nullopt;
            unsigned value = 0;
            const std::string_view piece = host.substr(start, end - start);
            const auto r = std::from_chars(piece.data(), piece.data() + piece.size(), value);
            if (piece.empty() || r.ec != std::errc() || r.ptr != piece.data() + piece.size() || value > 255)
                return std::nullopt;
            ip = (ip << 8) | value;
            start = end + 1;
        }
        address.ipv4 = ip;
        return address;
    }

    std::string Address::toString() const {
        return std::to_string(ipv4 >> 24) + "." + std::to_string((ipv4 >> 16) & 255u) + "." +
               std::to_string((ipv4 >> 8) & 255u) + "." + std::to_string(ipv4 & 255u) + ":" +
               std::to_string(port);
    }

    // ---- UDP ----

    namespace {
#ifdef _WIN32
        using SocketHandle = SOCKET;
        constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
        void closeSocket(SocketHandle s) {
            closesocket(s);
        }
        bool startSockets() {
            static const bool started = [] {
                WSADATA data;
                return WSAStartup(MAKEWORD(2, 2), &data) == 0;
            }();
            return started;
        }
#else
        using SocketHandle = int;
        constexpr SocketHandle kInvalidSocket = -1;
        void closeSocket(SocketHandle s) {
            close(s);
        }
        bool startSockets() {
#ifdef __EMSCRIPTEN__
            return false; // Neither browsers nor Emscripten in Node.js have UDP (#386)
#else
            return true;
#endif
        }
#endif
    } // namespace

    std::unique_ptr<UdpTransport> UdpTransport::open(std::uint16_t port) {
        if (!startSockets()) {
            MGE_LOG_ERROR("Net", "Cannot initialise sockets");
            return nullptr;
        }
        const SocketHandle s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == kInvalidSocket) {
            MGE_LOG_ERROR("Net", "Cannot create a UDP socket");
            return nullptr;
        }
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);
        if (bind(s, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0) {
            MGE_LOG_ERROR("Net", "Cannot bind UDP port ", port);
            closeSocket(s);
            return nullptr;
        }
#ifdef _WIN32
        u_long nonBlocking = 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);
#else
        fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
        sockaddr_in bound{};
        socklen_t length = sizeof(bound);
        getsockname(s, reinterpret_cast<sockaddr*>(&bound), &length);
        std::unique_ptr<UdpTransport> transport(new UdpTransport());
        transport->m_socket = std::intptr_t(s);
        transport->m_local = Address{0x7f000001u, ntohs(bound.sin_port)};
        return transport;
    }

    UdpTransport::~UdpTransport() {
        if (m_socket != -1) closeSocket(SocketHandle(m_socket));
    }

    bool UdpTransport::send(const Address& to, const std::uint8_t* data, std::size_t size) {
        if (size > kMaxDatagram || !to.valid()) return false;
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(to.ipv4);
        addr.sin_port = htons(to.port);
        const auto sent = sendto(SocketHandle(m_socket), reinterpret_cast<const char*>(data), int(size), 0,
                                 reinterpret_cast<const sockaddr*>(&addr), sizeof(addr));
        return sent >= 0 && std::size_t(sent) == size;
    }

    std::optional<Datagram> UdpTransport::receive() {
        std::uint8_t buffer[kMaxDatagram + 64];
        sockaddr_in from{};
        socklen_t length = sizeof(from);
        const auto received = recvfrom(SocketHandle(m_socket), reinterpret_cast<char*>(buffer),
                                       int(sizeof(buffer)), 0, reinterpret_cast<sockaddr*>(&from), &length);
        if (received <= 0) return std::nullopt; // Nothing waiting (EWOULDBLOCK) or an error
        Datagram d;
        d.from = Address{ntohl(from.sin_addr.s_addr), ntohs(from.sin_port)};
        d.data.assign(buffer, buffer + received);
        return d;
    }

} // namespace mge::net
