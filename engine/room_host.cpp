#include "room_host.h"
#include <algorithm>
#include <cmath>

namespace room {
using namespace DirectX;
namespace {
constexpr pickup::PlayerId localPlayer = 1;
pickup::Position position(XMFLOAT3 p) { return {p.x, p.y, p.z}; }
}

RoomHost::RoomHost(const RoomMap& map, const RoomSave* saved)
    : physics_(map), world_({{localPlayer, {position(map.first("SpawnPoint").position)}}}),
      server_(world_), doorGuid_(map.first("Door").guid), boxGuid_(map.first("DynamicBox").guid),
      eye_(map.first("SpawnPoint").position) {
    physics_.addWalker(eye_);
    XMStoreFloat3(&aim_, XMVector3Rotate(XMVectorSet(0,0,1,0), XMLoadFloat4(&map.first("SpawnPoint").rotation)));
    for (const auto& p : map.objects) {
        if (p.type == "PickupItem") {
            const auto id = world_.spawn({pickup::ItemKind::Battery, position(p.position)});
            pickups_.push_back({id, p});
        }
    }
    if (saved) {
        std::vector<pickup::EntityId> removed;
        for (const auto& binding : pickups_)
            if (!saved->available.at(binding.placement.guid)) removed.push_back(binding.id);
        world_.restore(localPlayer, saved->inventory, saved->worldRevision, removed);
        eye_ = saved->eye;
        aim_ = saved->aim;
        world_.move(localPlayer, position(eye_));
        doorActivated_ = saved->doorActivated;
        doorStep_ = saved->doorStep;
        physics_.restore(saved->tick, doorStep_, eye_, saved->playerVelocity, saved->box, saved->boxRotation, saved->boxVelocity);
    }
}

void RoomHost::step(WalkInput input) {
    if (!std::isfinite(input.yaw) || !std::isfinite(input.pitch) ||
        !std::isfinite(input.forward) || !std::isfinite(input.right)) input = {};
    const float pitch = std::clamp(input.pitch, -1.50f, 1.50f);
    const float s = std::sin(input.yaw), c = std::cos(input.yaw);
    aim_ = {s * std::cos(pitch), std::sin(pitch), c * std::cos(pitch)};
    const float forward = std::clamp(input.forward, -1.0f, 1.0f);
    const float right = std::clamp(input.right, -1.0f, 1.0f);
    const float norm = std::max(1.0f, std::hypot(forward, right));
    physics_.walk({(s*forward + c*right)/norm, 0, (c*forward - s*right)/norm});
    if (doorActivated_ && doorStep_ < doorTravelTicks) ++doorStep_;
    physics_.step(doorStep_);
    eye_ = physics_.walkerEye();
    world_.move(localPlayer, position(eye_));
}

pickup::EntityId RoomHost::focus() const {
    if (physics_.ticks() == 0) return 0; // the first step registers the solid bodies
    pickup::EntityId target = 0;
    float nearest = physics_.solidDistance(eye_, aim_, pickup::pickupReach);
    for (const auto& binding : pickups_) {
        const auto& p = binding.placement;
        if (!world_.available(binding.id)) continue;
        const auto offset = XMLoadFloat3(&p.position) - XMLoadFloat3(&eye_);
        if (XMVectorGetX(XMVector3LengthSq(offset)) > pickup::pickupReach * pickup::pickupReach) continue;
        const BoundingOrientedBox box(p.position, p.half, p.rotation);
        float distance;
        if (box.Intersects(XMLoadFloat3(&eye_), XMLoadFloat3(&aim_), distance) && distance < nearest) {
            target = binding.id;
            nearest = distance;
        }
    }
    return target;
}

pickup::OpenConnection RoomHost::join() { return server_.connect(localPlayer); }

bool RoomHost::doorInReach() const {
    return physics_.ticks() && !doorActivated_ && !focus() && physics_.lookingAtDoor(eye_, aim_, pickup::pickupReach);
}

bool RoomHost::openDoor(pickup::ConnectionId peer) {
    const auto player = server_.playerFor(peer);
    if (!player || !world_.inventory(*player).count(pickup::ItemKind::Battery) || !doorInReach()) return false;
    doorActivated_ = true;
    return true;
}

RoomSave RoomHost::captureSave() {
    if (!ticks()) throw std::runtime_error("Room has not started yet");
    RoomSave s;
    s.doorGuid = doorGuid_; s.boxGuid = boxGuid_;
    s.tick = ticks(); s.doorStep = doorStep_; s.doorActivated = doorActivated_;
    s.eye = eye_; s.aim = aim_; s.playerVelocity = physics_.walkerVelocity();
    const auto pose = physics_.pose();
    s.box = pose.box; s.boxRotation = pose.boxRotation; s.boxVelocity = physics_.boxVelocity();
    s.inventory = world_.inventory(localPlayer);
    s.worldRevision = world_.view().revision;
    for (const auto& binding : pickups_) s.available.emplace(binding.placement.guid, world_.available(binding.id));
    return s;
}

pickup::Dispatch RoomHost::use(pickup::ConnectionId peer, pickup::PickupRequest request) {
    return server_.handle(peer, request, focus());
}
}
