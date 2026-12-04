#pragma once
#include "room_protocol.h"
#include <map>
#include <optional>
#include <memory>
#include <set>

namespace lan {
struct Frame {
    unsigned tick = 0, player = 0, doorStep = 0, acknowledged = 0, batteries = 0;
    bool doorFocused = false, accepted = false;
    std::string focus;
    std::set<std::string> available;
    DirectX::XMFLOAT3 eye{}, aim{};
    room::Pose pose{};
    std::optional<room::PatrolView> patrol;
    std::optional<arena::Frame> arena;
    std::map<unsigned, DirectX::XMFLOAT3> players;
};

class Client {
  public:
    explicit Client(const std::string& address, bool impaired = false,bool arenaMode=false);
    ~Client();
    void update(room::WalkInput input);
    void interact(const std::string& guid);
    void reconnect();
    const Frame* frame() const;
    std::vector<DirectX::XMFLOAT3> takeSounds();
    const std::string& epoch() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace lan
