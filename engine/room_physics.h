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
    wi::ecs::Entity addWalker(DirectX::XMFLOAT3 spawnEye);
    wi::ecs::Entity addCharacter(DirectX::XMFLOAT3 feet);
    DirectX::XMFLOAT3 characterFeet(wi::ecs::Entity walker);
    float distanceToDoor(wi::ecs::Entity walker, DirectX::XMFLOAT3 destination);
    void setWalkerVelocity(wi::ecs::Entity walker, DirectX::XMFLOAT3 velocity);
    void removeWalker(wi::ecs::Entity walker);
    void walk(wi::ecs::Entity walker, DirectX::XMFLOAT3 direction, float speed = 3.2f);
    DirectX::XMFLOAT3 walkerEye(wi::ecs::Entity walker);
    float solidDistance(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 direction, float maximum) const;
    void step(unsigned doorStep);
    bool lookingAtDoor(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim, float reach) const;
    DirectX::XMFLOAT3 walkerVelocity(wi::ecs::Entity walker);
    DirectX::XMFLOAT3 boxVelocity();
    void restore(unsigned tick, unsigned doorStep, wi::ecs::Entity walker, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 velocity,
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
    std::map<wi::ecs::Entity, DirectX::XMFLOAT3> spawnFeet_;
    Placement closedDoor_;
    std::vector<Placement> pickups_;
    unsigned ticks_ = 0;
};
}
