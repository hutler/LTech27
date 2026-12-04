#pragma once
#include "room_map.h"

namespace room {
constexpr int tickRate = 60;
constexpr int probeTicks = 600;
constexpr unsigned doorTravelTicks = 120;
constexpr unsigned doorCheckpointTick = doorTravelTicks * 2 / 5;

struct Pose {
    DirectX::XMFLOAT3 box;
    DirectX::XMFLOAT3 door;
    DirectX::XMFLOAT4 boxRotation, doorRotation;
};

class PhysicsRoom {
public:
    explicit PhysicsRoom(const RoomMap& map);
    void addWalker(DirectX::XMFLOAT3 spawnEye);
    void walk(DirectX::XMFLOAT3 direction);
    DirectX::XMFLOAT3 walkerEye();
    float solidDistance(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 direction, float maximum) const;
    void step(unsigned doorStep);
    bool lookingAtDoor(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim, float reach) const;
    DirectX::XMFLOAT3 walkerVelocity();
    DirectX::XMFLOAT3 boxVelocity();
    void restore(unsigned tick, unsigned doorStep, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 velocity,
        DirectX::XMFLOAT3 crate, DirectX::XMFLOAT4 rotation, DirectX::XMFLOAT3 crateVelocity);
    Pose pose();
    bool rayHitsDoor(float x) const;
    std::string pickupAt(DirectX::XMFLOAT3 position) const;
    unsigned ticks() const { return ticks_; }
private:
    void setDoor(unsigned doorStep);
    void updatePhysics();
    wi::scene::Scene scene_;
    wi::ecs::Entity box_, door_;
    wi::ecs::Entity walker_ = wi::ecs::INVALID_ENTITY;
    DirectX::XMFLOAT3 spawnFeet_{};
    Placement closedDoor_;
    std::vector<Placement> pickups_;
    unsigned ticks_ = 0;
};
}
