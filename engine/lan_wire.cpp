#include "lan_wire.h"
#include <objbase.h>
#include <cstdio>

namespace lan {
Address address(const std::string& hostPort) {
    const auto sep = hostPort.rfind(':');
    const auto host = hostPort.substr(0, sep);
    const auto port = sep == std::string::npos ? "27888" : hostPort.substr(sep + 1);
    if (port.empty() || port.size() > 5 || port.find_first_not_of("0123456789") != std::string::npos ||
        std::stoul(port) > 65535)
        throw std::runtime_error("Invalid UDP port");
    Address a;
    a.ip.sin_family = AF_INET;
    a.ip.sin_port = htons(static_cast<unsigned short>(std::stoul(port)));
    if (InetPtonA(AF_INET, host == "localhost" ? "127.0.0.1" : host.c_str(), &a.ip.sin_addr) != 1)
        throw std::runtime_error("Expected IPv4[:port]");
    return a;
}
std::string nonce() {
    GUID id{};
    wchar_t text[39]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, text, 39))
        throw std::runtime_error("Cannot create session ID");
    return std::string(text + 1, text + 37);
}
Json vector(DirectX::XMFLOAT3 v) { return {v.x, v.y, v.z}; }
Json rotation(DirectX::XMFLOAT4 q) { return {q.x, q.y, q.z, q.w}; }
DirectX::XMFLOAT3 vector(const Json& j) {
    const auto a = j.get<std::array<float, 3>>();
    return {a[0], a[1], a[2]};
}
DirectX::XMFLOAT4 rotation(const Json& j) {
    const auto a = j.get<std::array<float, 4>>();
    return {a[0], a[1], a[2], a[3]};
}

Socket::Socket(Address bindTo, bool impaired) : impaired_(impaired) {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data))
        throw std::runtime_error("WSAStartup failed");
    socket_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    u_long nonblocking = 1;
    if (socket_ == INVALID_SOCKET ||
        bind(socket_, reinterpret_cast<const sockaddr*>(&bindTo.ip), sizeof(bindTo.ip)) ||
        ioctlsocket(socket_, FIONBIO, &nonblocking)) {
        if (socket_ != INVALID_SOCKET)
            closesocket(socket_);
        WSACleanup();
        throw std::runtime_error("Cannot bind UDP endpoint");
    }
}
Socket::~Socket() {
    closesocket(socket_);
    WSACleanup();
}
unsigned Socket::port() const {
    sockaddr_in a{};
    int size = sizeof(a);
    if (getsockname(socket_, reinterpret_cast<sockaddr*>(&a), &size))
        throw std::runtime_error("getsockname failed");
    return ntohs(a.sin_port);
}
void Socket::transmit(Address to, const std::string& bytes) {
    if (bytes.size() > 8192)
        throw std::runtime_error("Room snapshot exceeds UDP size limit");
    sendto(socket_, bytes.data(), int(bytes.size()), 0, reinterpret_cast<const sockaddr*>(&to.ip), sizeof(to.ip));
}
void Socket::send(Address to, Json msg) {
    msg["v"] = 1;
    auto bytes = msg.dump();
    ++sent_;
    if (impaired_ && sent_ % 7 == 0) {
        ++drops;
        return;
    }
    if (impaired_ && sent_ % 11 == 0 && delayed_.empty()) {
        delayed_ = std::move(bytes);
        destination_ = to;
        return;
    }
    transmit(to, bytes);
    if (impaired_ && sent_ % 5 == 0) {
        transmit(to, bytes);
        ++duplicates;
    }
    if (!delayed_.empty()) {
        transmit(destination_, delayed_);
        delayed_.clear();
        ++reordered;
    }
}
void Socket::receive(const std::function<void(Address, const Json&)>& handle) {
    std::array<char, 8192> bytes;
    for (unsigned i = 0; i < 128; ++i) {
        Address from;
        int len = sizeof(from.ip);
        const int n =
            recvfrom(socket_, bytes.data(), int(bytes.size()), 0, reinterpret_cast<sockaddr*>(&from.ip), &len);
        if (n == SOCKET_ERROR) {
            if (WSAGetLastError() == WSAEWOULDBLOCK)
                break;
            continue;
        }
        try {
            const auto j = Json::parse(bytes.data(), bytes.data() + n, nullptr, false);
            if (j.is_object() && j.value("v", 0) == 1)
                handle(from, j);
        } catch (const Json::exception&) { /* Ignore malformed packets. */
        } catch (const std::out_of_range&) { /* An arena tag is outside the protocol enum. */
        }
    }
}
} // namespace lan
