#include "room_physics.h"
#include "wiPhysics.h"
#include <algorithm>
#include <limits>
#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>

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

PhysicsRoom::PhysicsRoom() {
    scene_.weather.gravity = XMFLOAT3(0, -10, 0);
}
wi::ecs::Entity PhysicsRoom::addStaticBox(const std::array<float,3>& low,const std::array<float,3>& high) {
    Placement p;
    p.type="StaticBox";
    p.position={(low[0]+high[0])*.5f,(low[1]+high[1])*.5f,(low[2]+high[2])*.5f};
    p.half={(high[0]-low[0])*.5f,(high[1]-low[1])*.5f,(high[2]-low[2])*.5f};
    return body(scene_,p);
}
PhysicsRoom::PhysicsRoom(const RoomMap& map) : PhysicsRoom() {
    closedDoor_=map.first("Door");
    recoverBelowSpawn_=true;
    for (const auto& p : map.objects) {
        if (p.shape == "trigger_box") pickups_.push_back(p);
        if (p.shape != "box") continue;
        const auto id = body(scene_, p);
        if (p.type == "Door") door_ = id;
        if (p.type == "DynamicBox") box_ = id;
    }
}

namespace { constexpr float eyeHeight = 1.75f; }

wi::ecs::Entity PhysicsRoom::addWalker(XMFLOAT3 spawnEye) {
    spawnEye.y -= eyeHeight;
    return addCharacter(spawnEye);
}

wi::ecs::Entity PhysicsRoom::addCharacter(XMFLOAT3 feet,float radius,float halfCylinder) {
    const auto walker = wi::ecs::CreateEntity();
    spawnFeet_.emplace(walker, feet);
    auto& t = scene_.transforms.Create(walker);
    t.translation_local = feet;
    t.UpdateTransform();
    auto& body = scene_.rigidbodies.Create(walker);
    body.shape = RigidBodyPhysicsComponent::CAPSULE;
    body.capsule.radius = radius;
    body.capsule.height = halfCylinder;
    body.mass = 75;
    body.SetCharacterPhysics();
    body.SetDisableDeactivation(true);
    return walker;
}

void PhysicsRoom::removeWalker(wi::ecs::Entity walker) {
    scene_.Entity_Remove(walker);
    spawnFeet_.erase(walker);
}

void PhysicsRoom::walk(wi::ecs::Entity walker, XMFLOAT3 direction, float speed) {
    wi::physics::MoveCharacter(*scene_.rigidbodies.GetComponent(walker), direction, speed);
}

XMFLOAT3 PhysicsRoom::walkerEye(wi::ecs::Entity walker) {
    auto feet = characterFeet(walker);
    return {feet.x, feet.y + eyeHeight, feet.z};
}

XMFLOAT3 PhysicsRoom::characterFeet(wi::ecs::Entity walker) {
    auto& body = *scene_.rigidbodies.GetComponent(walker);
    const auto spawnFeet = spawnFeet_.at(walker);
    auto feet = body.physicsobject ? wi::physics::GetPosition(body) : spawnFeet;
    if (recoverBelowSpawn_ && feet.y < spawnFeet.y - 5) {
        wi::physics::SetPosition(body, spawnFeet);
        wi::physics::SetLinearVelocity(body, {});
        feet = spawnFeet;
    }
    return feet;
}
bool PhysicsRoom::grounded(wi::ecs::Entity body) {
    return wi::physics::GetCharacterGroundState(*scene_.rigidbodies.GetComponent(body))==wi::physics::CharacterGroundStates::OnGround;
}
DirectX::XMFLOAT3 PhysicsRoom::groundPoint(wi::ecs::Entity body) {
    return wi::physics::GetCharacterGroundPosition(*scene_.rigidbodies.GetComponent(body));
}
DirectX::XMFLOAT3 PhysicsRoom::groundVelocity(wi::ecs::Entity body) {
    return wi::physics::GetCharacterGroundVelocity(*scene_.rigidbodies.GetComponent(body));
}
PhysicsRoom::Hit PhysicsRoom::trace(XMFLOAT3 start,XMFLOAT3 end) const {
    using namespace DirectX;
    const auto delta=XMLoadFloat3(&end)-XMLoadFloat3(&start);
    const float distance=XMVectorGetX(XMVector3Length(delta));
    if(distance<0.00001f || !ticks_) return {};
    XMFLOAT3 direction; XMStoreFloat3(&direction,delta/distance);
    const auto hit=wi::physics::Intersects(scene_,wi::primitive::Ray(start,direction,0,distance));
    return {hit.entity,hit.position,hit.normal};
}

float PhysicsRoom::distanceToDoor(wi::ecs::Entity walker, XMFLOAT3 destination) {
    if (!ticks_) return std::numeric_limits<float>::infinity();
    const auto feet = characterFeet(walker);
    const auto& profile = scene_.rigidbodies.GetComponent(walker)->capsule;
    auto& gate = *scene_.rigidbodies.GetComponent(door_);
    const auto p = wi::physics::GetPosition(gate);
    const auto q = wi::physics::GetRotation(gate);
    const auto half = gate.box.halfextents;
    // Same dimensions and convex radius used by Wicked's Jolt body factory.
    JPH::CapsuleShape capsule(profile.height,profile.radius);
    JPH::BoxShape box(JPH::Vec3(half.x,half.y,half.z),0.001f);
    const JPH::Vec3 delta(destination.x-feet.x,0,destination.z-feet.z);
    if (delta.LengthSq()<1e-10f) return std::numeric_limits<float>::infinity();
    const auto start = JPH::Mat44::sTranslation({feet.x,feet.y+profile.height+profile.radius,feet.z});
    const auto panel = JPH::Mat44::sRotationTranslation({q.x,q.y,q.z,q.w},{p.x,p.y,p.z});
    const auto scale = JPH::Vec3::sReplicate(1);
    JPH::ShapeCast cast(&capsule,scale,start,delta);
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> hits;
    JPH::CollisionDispatch::sCastShapeVsShapeWorldSpace(cast,{},&box,scale,{},panel,{},{},hits);
    return hits.HadHit() ? hits.mHit.mFraction*delta.Length() : std::numeric_limits<float>::infinity();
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

XMFLOAT3 PhysicsRoom::walkerVelocity(wi::ecs::Entity walker) { return wi::physics::GetVelocity(*scene_.rigidbodies.GetComponent(walker)); }
void PhysicsRoom::setWalkerVelocity(wi::ecs::Entity walker, XMFLOAT3 velocity) {
    wi::physics::SetLinearVelocity(*scene_.rigidbodies.GetComponent(walker),velocity);
}
XMFLOAT3 PhysicsRoom::boxVelocity() { return wi::physics::GetVelocity(*scene_.rigidbodies.GetComponent(box_)); }

void PhysicsRoom::restore(unsigned tick, float doorStep, wi::ecs::Entity walker, XMFLOAT3 eye, XMFLOAT3 velocity,
                          XMFLOAT3 crate, DirectX::XMFLOAT4 rotation, XMFLOAT3 crateVelocity) {
    auto* player = scene_.transforms.GetComponent(walker);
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
    wi::physics::SetLinearVelocity(*scene_.rigidbodies.GetComponent(walker), velocity);
    wi::physics::SetLinearVelocity(*scene_.rigidbodies.GetComponent(box_), crateVelocity);
    ticks_ = tick;
}

void PhysicsRoom::setDoor(float doorStep) {
    const float open = float(doorStep) / doorTravelTicks;
    auto* transform = scene_.transforms.GetComponent(door_);
    transform->translation_local.x = closedDoor_.position.x + closedDoor_.travel * open;
    transform->SetDirty();
    transform->UpdateTransform();
}

void PhysicsRoom::step(float doorStep) {
    ++ticks_;
    if (door_) setDoor(doorStep);
    updatePhysics();
}

wi::ecs::Entity PhysicsRoom::addBrush(const std::vector<arena::Vec>& triangles,bool movable) {
    return createBrushCollider(scene_, triangles, movable);
}
wi::ecs::Entity createBrushCollider(wi::scene::Scene& scene, const std::vector<arena::Vec>& triangles, bool movable) {
    if(triangles.empty()) return {};
    auto id=wi::ecs::CreateEntity();
    scene.transforms.Create(id).UpdateTransform();
    auto& mesh=scene.meshes.Create(id);
    for(auto p:triangles){mesh.indices.push_back(uint32_t(mesh.vertex_positions.size()));mesh.vertex_positions.emplace_back(p.x,p.y,p.z);}
    mesh.subsets.emplace_back().indexCount=uint32_t(mesh.indices.size());
    scene.objects.Create(id).meshID=id;
    auto& body=scene.rigidbodies.Create(id);
    body.shape=RigidBodyPhysicsComponent::TRIANGLE_MESH;
    body.mass=movable?1.f:0.f; body.SetKinematic(movable);
    return id;
}
void PhysicsRoom::setBrushOffset(wi::ecs::Entity brush,arena::Vec offset){
    if(!brush)return;
    auto* t=scene_.transforms.GetComponent(brush);
    t->translation_local={offset.x,offset.y,offset.z}; t->SetDirty();t->UpdateTransform();
}
void PhysicsRoom::teleport(wi::ecs::Entity entity,XMFLOAT3 feet){
    auto& b=*scene_.rigidbodies.GetComponent(entity);
    auto& t=*scene_.transforms.GetComponent(entity);t.translation_local=feet;t.SetDirty();t.UpdateTransform();
    if(b.physicsobject){wi::physics::SetPosition(b,feet); wi::physics::SetLinearVelocity(b,{});}
}
void PhysicsRoom::climbStep(wi::ecs::Entity body,arena::Vec wish){
    if(!ticks_ || !grounded(body))return;
    const float len=std::hypot(wish.x,wish.z);if(len<.1f)return;
    const auto at=characterFeet(body);
    const float x=at.x+wish.x*.43f/len,z=at.z+wish.z*.43f/len;
    if(!trace({at.x,at.y+.1f,at.z},{x,at.y+.1f,z}).entity)return;
    auto top=trace({x,at.y+.59f,z},{x,at.y+.02f,z});
    if(!top.entity || top.normal.y<.65f || top.point.y-at.y<.06f)return;
    // Both the upper step and the capsule's path need clearance under low ceilings.
    if(trace({x,top.point.y+.03f,z},{x,top.point.y+1.86f,z}).entity ||
        trace({at.x,at.y+1.82f,at.z},{at.x,top.point.y+1.86f,at.z}).entity)return;
    auto velocity=walkerVelocity(body);teleport(body,{at.x,top.point.y+.015f,at.z});
    setWalkerVelocity(body,velocity);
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
