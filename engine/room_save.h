#pragma once
#include "patrol.h"
#include "types.hpp"

namespace room {
struct RoomSave {
    std::string doorGuid, boxGuid, gameplay;
    unsigned tick = 0;
    float doorStep = 0;
    bool doorActivated = false;
    DirectX::XMFLOAT3 eye{}, aim{}, playerVelocity{}, box{}, boxVelocity{};
    DirectX::XMFLOAT4 boxRotation{};
    pickup::InventoryView inventory;
    pickup::Revision worldRevision = 0;
    std::map<std::string, bool> available;
    std::optional<PatrolView> patrol;
    DirectX::XMFLOAT3 patrolVelocity{};
};
void writeSave(const RoomSave& save, const std::filesystem::path& path);
RoomSave readSave(const std::filesystem::path& path, const RoomMap& map);
}
