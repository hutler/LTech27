#include "room_physics.h"
#include "wiPhysics.h"
#include <algorithm>

namespace room {
using namespace wi::scene;
using DirectX::XMFLOAT3;

static wi::ecs::Entity body(Scene& scene, const Placement& p) {
    const auto id = wi::ecs::CreateEntity();
    auto& transform = scene.transforms.Create(id);
    transform.translation_local = p.position;
    transform.rotation_local = p.rotation;
    transform.UpdateTransform();
    auto& rigid = scene.rigidbodies.Create(id);
    rigid.shape = RigidBodyPhysicsComponent::BOX;
    rigid.box.halfextents = p.half;
    rigid.mass = p.type == "StaticBox" ? 0.0f : 1.0f;
    rigid.SetKinematic(p.type == "Door");
    return id;
}

PhysicsRoom::PhysicsRoom(const RoomMap& map) : closedDoor_(map.first("Door")) {
    scene_.weather.gravity = XMFLOAT3(0, -10, 0);
    for (const auto& p : map.objects) {
        if (p.shape == "trigger_box") pickups_.push_back(p);
        if (p.shape != "box") continue;
        const auto id = body(scene_, p);
        if (p.type == "Door") door_ = id;
        if (p.type == "DynamicBox") box_ = id;
    }
}

namespace { constexpr float eyeHeight = 1.75f; }

void PhysicsRoom::addWalker(XMFLOAT3 spawnEye) {
    spawnFeet_ = spawnEye;
    spawnFeet_.y -= eyeHeight;
    walker_ = wi::ecs::CreateEntity();
    auto& t = scene_.transforms.Create(walker_);
    t.translation_local = spawnFeet_;
    t.UpdateTransform();
    auto& body = scene_.rigidbodies.Create(walker_);
    body.shape = RigidBodyPhysicsComponent::CAPSULE;
    body.capsule.radius = 0.30f;
    body.capsule.height = 0.63f; // Jolt cylinder half-height, total capsule height 1.86 m.
    body.mass = 75;
    body.SetCharacterPhysics();
    body.SetDisableDeactivation(true);
}

void PhysicsRoom::walk(XMFLOAT3 direction) {
    wi::physics::MoveCharacter(*scene_.rigidbodies.GetComponent(walker_), direction, 3.2f);
}

XMFLOAT3 PhysicsRoom::walkerEye() {
    auto& body = *scene_.rigidbodies.GetComponent(walker_);
    auto feet = ticks_ ? wi::physics::GetPosition(body) : spawnFeet_;
    if (feet.y < spawnFeet_.y - 5) {
        wi::physics::SetPosition(body, spawnFeet_);
        wi::physics::SetLinearVelocity(body, {});
        feet = spawnFeet_;
    }
    return {feet.x, feet.y + eyeHeight, feet.z};
}

float PhysicsRoom::solidDistance(XMFLOAT3 eye, XMFLOAT3 direction, float maximum) const {
    // The eye is inside the player capsule. Jolt's surface ray ignores its convex back faces.
    const auto hit = wi::physics::Intersects(scene_, wi::primitive::Ray(eye, direction, 0, maximum));
    if (!hit.IsValid()) return maximum;
    return DirectX::XMVectorGetX(DirectX::XMVector3Length(
        DirectX::XMLoadFloat3(&hit.position) - DirectX::XMLoadFloat3(&eye)));
}

bool PhysicsRoom::lookingAtDoor(XMFLOAT3 eye, XMFLOAT3 aim, float reach) const {
    return wi::physics::Intersects(scene_, wi::primitive::Ray(eye, aim, 0, reach)).entity == door_;
}

XMFLOAT3 PhysicsRoom::walkerVelocity() { return wi::physics::GetVelocity(*scene_.rigidbodies.GetComponent(walker_)); }
XMFLOAT3 PhysicsRoom::boxVelocity() { return wi::physics::GetVelocity(*scene_.rigidbodies.GetComponent(box_)); }

void PhysicsRoom::restore(unsigned tick, unsigned doorStep, XMFLOAT3 eye, XMFLOAT3 velocity,
                          XMFLOAT3 crate, DirectX::XMFLOAT4 rotation, XMFLOAT3 crateVelocity) {
    auto* player = scene_.transforms.GetComponent(walker_);
    player->translation_local = {eye.x, eye.y - eyeHeight, eye.z};
    player->SetDirty();
    player->UpdateTransform();
    auto* box = scene_.transforms.GetComponent(box_);
    box->translation_local = crate;
    box->rotation_local = rotation;
    box->SetDirty();
    box->UpdateTransform();
    setDoor(doorStep);
    // At the world-swap boundary all jobs are joined. Register bodies and broadphase
    // at the saved transforms without integrating a tick of gravity or door movement.
    struct Registration {
        bool wasSimulating = wi::physics::IsSimulationEnabled();
        Registration() { wi::physics::SetSimulationEnabled(false); }
        ~Registration() { wi::physics::SetSimulationEnabled(wasSimulating); }
    } registration;
    updatePhysics();
    wi::physics::SetLinearVelocity(*scene_.rigidbodies.GetComponent(walker_), velocity);
    wi::physics::SetLinearVelocity(*scene_.rigidbodies.GetComponent(box_), crateVelocity);
    ticks_ = tick;
}

void PhysicsRoom::setDoor(unsigned doorStep) {
    const float open = float(doorStep) / doorTravelTicks;
    auto* transform = scene_.transforms.GetComponent(door_);
    transform->translation_local.x = closedDoor_.position.x + closedDoor_.travel * open;
    transform->SetDirty();
    transform->UpdateTransform();
}

void PhysicsRoom::step(unsigned doorStep) {
    ++ticks_;
    setDoor(doorStep);
    updatePhysics();
}

void PhysicsRoom::updatePhysics() {
    constexpr float dt = 1.0f / tickRate;
    // The Jolt bridge uses scene.dt as well as the explicit dt for kinematic motion.
    scene_.dt = dt;
    wi::jobsystem::context ctx;
    wi::physics::RunPhysicsUpdateSystem(ctx, scene_, dt);
    wi::jobsystem::Wait(ctx);
    // Physics writes local poses. Sleeping bodies read the cached world matrix on the next step.
    scene_.RunTransformUpdateSystem(ctx);
    wi::jobsystem::Wait(ctx);
}

Pose PhysicsRoom::pose() {
    auto& box = *scene_.rigidbodies.GetComponent(box_);
    auto& door = *scene_.rigidbodies.GetComponent(door_);
    return {wi::physics::GetPosition(box), wi::physics::GetPosition(door),
            wi::physics::GetRotation(box), wi::physics::GetRotation(door)};
}

std::string PhysicsRoom::pickupAt(XMFLOAT3 position) const {
    for (const auto& p : pickups_) {
        const DirectX::BoundingOrientedBox bounds(p.position, p.half, p.rotation);
        if (bounds.Contains(DirectX::XMLoadFloat3(&position)) == DirectX::CONTAINS) return p.guid;
    }
    return {};
}

bool PhysicsRoom::rayHitsDoor(float x) const {
    // Sample the doorway itself. A walker elsewhere in the room can cross longer sightlines.
    wi::primitive::Ray ray(XMFLOAT3(x,closedDoor_.position.y,closedDoor_.position.z - 1.0f),
                            XMFLOAT3(0,0,1), 0, 2.0f);
    return wi::physics::Intersects(scene_, ray).entity == door_;
}
}
