#pragma once
#include "arena/protocol.h"
#include <DirectXMath.h>

namespace room {
constexpr int tickRate = 60;
constexpr unsigned doorTravelTicks = 120;
constexpr unsigned doorCheckpointTick = doorTravelTicks * 2 / 5;

struct Pose {
    DirectX::XMFLOAT3 box;
    DirectX::XMFLOAT3 door;
    DirectX::XMFLOAT4 boxRotation, doorRotation;
};

enum class PatrolMode { Walking, WaitingForDoor };
struct PatrolView {
    std::string guid, target;
    DirectX::XMFLOAT3 feet{};
    float yaw = 0;
    PatrolMode mode = PatrolMode::Walking;
};

struct WalkInput {
    float forward = 0, right = 0;
    float yaw = 0, pitch = 0;
    arena::Command combat{};
};
} // namespace room
