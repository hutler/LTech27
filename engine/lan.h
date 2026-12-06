#pragma once
#include "room_protocol.h"
#include "gameplay_frame.h"
#include <map>
#include <optional>
#include <memory>
#include <set>

namespace lan {
struct Frame {
    unsigned tick = 0, player = 0, acknowledged = 0, batteries = 0;
    float doorStep = 0;
    bool doorFocused = false, accepted = false;
    std::string focus;
    std::set<std::string> available;
    DirectX::XMFLOAT3 eye{}, aim{};
    room::Pose pose{};
    std::optional<room::PatrolView> patrol;
    std::optional<arena::Frame> arena;
    std::optional<gameplay::Frame> gameplay;
    std::map<std::string,std::string> submaps;
    std::map<unsigned, DirectX::XMFLOAT3> players;
};

class Client {
  public:
    explicit Client(const std::string& address, bool impaired = false,bool arenaMode=false,bool gameplayMode=false,std::string worldId={});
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
