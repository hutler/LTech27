#pragma once
#include "room_map.h"
#include "room_protocol.h"

namespace room {
constexpr int probeTicks = 600;
wi::ecs::Entity createBrushCollider(wi::scene::Scene& scene, const std::vector<arena::Vec>& triangles, bool movable);
class PhysicsRoom {
public:
    PhysicsRoom();
    void setGravity(float gravity){scene_.weather.gravity.y=gravity;}
    void setFlying(wi::ecs::Entity id){scene_.rigidbodies.GetComponent(id)->character.gravityFactor=0;}
    explicit PhysicsRoom(const RoomMap& map);
    wi::ecs::Entity addStaticBox(const std::array<float,3>& low,const std::array<float,3>& high);
    void removeStaticBox(wi::ecs::Entity id) { scene_.Entity_Remove(id); }
    wi::ecs::Entity addBrush(const std::vector<arena::Vec>& triangles,bool movable);
    void setBrushOffset(wi::ecs::Entity brush,arena::Vec offset);
    void teleport(wi::ecs::Entity body,DirectX::XMFLOAT3 feet);
    void climbStep(wi::ecs::Entity body,arena::Vec wish);
    wi::ecs::Entity addWalker(DirectX::XMFLOAT3 spawnEye);
    wi::ecs::Entity addCharacter(DirectX::XMFLOAT3 feet,float radius=0.30f,float halfCylinder=0.63f);
    struct Hit { wi::ecs::Entity entity{}; DirectX::XMFLOAT3 point{},normal{}; };
    Hit trace(DirectX::XMFLOAT3 start,DirectX::XMFLOAT3 end) const;
    bool grounded(wi::ecs::Entity body);
    DirectX::XMFLOAT3 groundPoint(wi::ecs::Entity body);
    DirectX::XMFLOAT3 groundVelocity(wi::ecs::Entity body);
    DirectX::XMFLOAT3 characterFeet(wi::ecs::Entity walker);
    float distanceToDoor(wi::ecs::Entity walker, DirectX::XMFLOAT3 destination);
    void setWalkerVelocity(wi::ecs::Entity walker, DirectX::XMFLOAT3 velocity);
    void removeWalker(wi::ecs::Entity walker);
    void walk(wi::ecs::Entity walker, DirectX::XMFLOAT3 direction, float speed = 3.2f);
    DirectX::XMFLOAT3 walkerEye(wi::ecs::Entity walker);
    float solidDistance(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 direction, float maximum) const;
    void step(float doorStep);
    bool lookingAtDoor(DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 aim, float reach) const;
    DirectX::XMFLOAT3 walkerVelocity(wi::ecs::Entity walker);
    DirectX::XMFLOAT3 boxVelocity();
    void restore(unsigned tick, float doorStep, wi::ecs::Entity walker, DirectX::XMFLOAT3 eye, DirectX::XMFLOAT3 velocity,
        DirectX::XMFLOAT3 crate, DirectX::XMFLOAT4 rotation, DirectX::XMFLOAT3 crateVelocity);
    Pose pose();
    bool rayHitsDoor(float x) const;
    std::string pickupAt(DirectX::XMFLOAT3 position) const;
    unsigned ticks() const { return ticks_; }
private:
    void setDoor(float doorStep);
    void updatePhysics();
    wi::scene::Scene scene_;
    wi::ecs::Entity box_{}, door_{};
    bool recoverBelowSpawn_ = false;
    std::map<wi::ecs::Entity, DirectX::XMFLOAT3> spawnFeet_;
    Placement closedDoor_;
    std::vector<Placement> pickups_;
    unsigned ticks_ = 0;
};
}
