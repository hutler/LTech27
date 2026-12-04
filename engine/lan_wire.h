#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include "lan.h"
#include "json.hpp"
#include <chrono>
#include <functional>

namespace lan {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
Json packArena(const arena::Frame&);
arena::Frame unpackArena(const Json&);
struct Address {
    sockaddr_in ip{};
    bool operator==(const Address& b) const {
        return ip.sin_addr.s_addr == b.ip.sin_addr.s_addr && ip.sin_port == b.ip.sin_port;
    }
};
Address address(const std::string& hostPort);
std::string nonce();
Json vector(DirectX::XMFLOAT3 v);
Json rotation(DirectX::XMFLOAT4 q);
DirectX::XMFLOAT3 vector(const Json& j);
DirectX::XMFLOAT4 rotation(const Json& j);
class Socket {
  public:
    Socket(Address bindTo, bool impaired);
    ~Socket();
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    void send(Address to, Json msg);
    void receive(const std::function<void(Address, const Json&)>& handle);
    unsigned port() const;
    unsigned drops = 0, duplicates = 0, reordered = 0;

  private:
    void transmit(Address to, const std::string& bytes);
    SOCKET socket_ = INVALID_SOCKET;
    bool impaired_;
    unsigned sent_ = 0;
    std::string delayed_;
    Address destination_;
};
} // namespace lan
