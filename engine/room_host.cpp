#include "room_host.h"
#include <algorithm>
#include <cmath>

namespace room {
using namespace DirectX;
namespace {
constexpr pickup::PlayerId localPlayer = 1;
pickup::Position position(XMFLOAT3 p) { return {p.x, p.y, p.z}; }
}

RoomHost::RoomHost(const RoomMap& map, const RoomSave* saved, std::filesystem::path script, std::filesystem::path gameplayLayout)
    : physics_(map), rules_(std::move(script)), world_({{localPlayer, {position(map.first("SpawnPoint").position)}}}, &rules_),
      server_(world_), doorGuid_(map.first("Door").guid), boxGuid_(map.first("DynamicBox").guid),
      spawn_(map.first("SpawnPoint")) {
    if (!gameplayLayout.empty()) gameplay_.emplace(physics_,gameplayLayout,saved ? saved->gameplay : std::string{});
    addPlayer(localPlayer);
    if(std::any_of(map.objects.begin(),map.objects.end(),[](const Placement& p){return p.type=="EnemySpawn";}))
        arena_.emplace(physics_,map);
    for (const auto& p : map.objects) {
        if (p.type == "PickupItem") {
            const auto id = world_.spawn({pickup::ItemKind::Battery, position(p.position)});
            pickups_.push_back({id, p});
        } else if (p.type=="PatrolNPC")
            patrol_.emplace(physics_,map,p,saved && saved->patrol ? &*saved->patrol : nullptr);
    }
    if (saved) {
        std::vector<pickup::EntityId> removed;
        for (const auto& binding : pickups_)
            if (!saved->available.at(binding.placement.guid)) removed.push_back(binding.id);
        world_.restore(localPlayer, saved->inventory, saved->worldRevision, removed);
        auto& walker = walkers_.at(localPlayer);
        walker.eye = saved->eye;
        walker.aim = saved->aim;
        world_.move(localPlayer, position(walker.eye));
        doorActivated_ = saved->doorActivated;
        doorStep_ = saved->doorStep;
        physics_.restore(saved->tick, doorStep_, walker.entity, walker.eye, saved->playerVelocity, saved->box, saved->boxRotation, saved->boxVelocity);
        if (patrol_) {
            patrol_->sample(physics_);
            physics_.setWalkerVelocity(patrol_->body,saved->patrolVelocity);
        }
    }
}

void RoomHost::addPlayer(pickup::PlayerId player) {
    auto existing = walkers_.find(player);
    if (existing != walkers_.end()) {
        auto& walker = existing->second;
        if (!walker.entity) walker.entity = physics_.addWalker(walker.eye);
        return;
    }
    auto spawn = spawn_.position;
    spawn.x -= float((player-1) % 4) * 0.8f;
    spawn.z += float((player-1) / 4) * 0.8f;
    XMFLOAT3 look;
    XMStoreFloat3(&look, XMVector3Rotate(XMVectorSet(0,0,1,0), XMLoadFloat4(&spawn_.rotation)));
    walkers_.emplace(player, Walker{physics_.addWalker(spawn), spawn, look,
        {0,0,std::atan2(look.x,look.z),std::asin(std::clamp(look.y,-1.f,1.f))}});
    world_.addPlayer(player, position(spawn));
}

void RoomHost::suspendPlayer(pickup::PlayerId player) {
    if (stream_) stream_->depart(player);
    if(arena_)arena_->detach(int(player));
    auto& w = walkers_.at(player);
    if (w.entity) physics_.removeWalker(w.entity);
    w.entity = wi::ecs::INVALID_ENTITY;
    stopInput(player);
}

void RoomHost::removePlayer(pickup::PlayerId player) {
    suspendPlayer(player);
    walkers_.erase(player);
    world_.removePlayer(player);
    if (gameplay_) gameplay_->depart(int(player));
    if(arena_)arena_->forget(int(player));
}

void RoomHost::setInput(pickup::PlayerId player, WalkInput input) {
    if (!std::isfinite(input.yaw) || !std::isfinite(input.pitch) ||
        !std::isfinite(input.forward) || !std::isfinite(input.right)) input = {};
    walkers_.at(player).input = input;
}

void RoomHost::stopInput(pickup::PlayerId player) {
    auto& input = walkers_.at(player).input;
    input.forward = input.right = 0;
    input.combat.fire = false;
}

void RoomHost::simulate() {
    if (stream_) stream_->tick();
    if (arena_) arena_->beginTick();
    if (ticks() % 6 == 0) { rules_.poll(); if (gameplay_) gameplay_->poll(); }
    for (auto& [id, walker] : walkers_) {
        if (!walker.entity) continue;
        const auto input = walker.input;
        const float pitch = std::clamp(input.pitch, -1.50f, 1.50f);
        const float s = std::sin(input.yaw), c = std::cos(input.yaw);
        walker.aim = {s * std::cos(pitch), std::sin(pitch), c * std::cos(pitch)};
        const float forward = std::clamp(input.forward, -1.0f, 1.0f);
        const float right = std::clamp(input.right, -1.0f, 1.0f);
        const float norm = std::max(1.0f, std::hypot(forward, right));
        XMFLOAT3 wish{(s*forward+c*right)/norm,0,(c*forward-s*right)/norm};
        if(arena_) {
            arena_->control(int(id),input.combat,walker.aim,wish,input.combat.jump && input.combat.jump!=walker.lastJump);
            walker.lastJump=input.combat.jump;
        } else physics_.walk(walker.entity,gameplay_ && !gameplay_->playerHealth(int(id)) ? XMFLOAT3{} : wish);
    }
    if (gameplay_) {
        std::vector<gameplay::World::PlayerBody> players;
        for (const auto& [id,w]:walkers_) if (w.entity) players.push_back({int(id),w.entity,w.eye});
        gameplay_->steerEnemies(ticks()+1,players);
    }
    if (patrol_) patrol_->steer(physics_);
    doorStep_ = rules_.doorTick(doorActivated_, doorStep_, doorTravelTicks);
    physics_.step(doorStep_);
    if (patrol_) patrol_->sample(physics_);
    if(arena_) arena_->step();
    for (auto& [id, walker] : walkers_) {
        if (!walker.entity) continue;
        walker.eye = physics_.walkerEye(walker.entity);
        if (stream_) stream_->player(id,physics_.characterFeet(walker.entity));
        world_.move(id, position(walker.eye));
        const auto& combat=walker.input.combat;
        if (gameplay_ && (combat.fire || combat.press!=walker.lastFirePress))
            gameplay_->fire(int(id),ticks(),walker.eye,walker.aim);
        walker.lastFirePress=combat.press;
    }
}

void RoomHost::step(WalkInput input) { setInput(localPlayer,input); simulate(); }

pickup::EntityId RoomHost::focus(pickup::PlayerId player) const {
    if(arena_ && !arena_->alive(int(player)))return 0;
    if (physics_.ticks() == 0) return 0; // the first step registers the solid bodies
    pickup::EntityId target = 0;
    const auto eye_ = eye(player), aim_ = aim(player);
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

pickup::OpenConnection RoomHost::join(pickup::PlayerId player) {
    addPlayer(player);
    if(arena_) {
        auto spawn=spawn_.position;
        spawn.x-=float((player-1)%4)*0.8f; spawn.z+=float((player-1)/4)*0.8f;
        auto& w=walkers_.at(player);
        arena_->connect(int(player),w.entity,spawn);
        stopInput(player);
    }
    return server_.connect(player);
}

bool RoomHost::doorInReach(pickup::PlayerId player) const {
    if(arena_ && !arena_->alive(int(player)))return false;
    return physics_.ticks() && !doorActivated_ && !focus(player) && physics_.lookingAtDoor(eye(player), aim(player), pickup::pickupReach);
}

bool RoomHost::openDoor(pickup::ConnectionId peer) {
    const auto player = server_.playerFor(peer);
    if (!player || !rules_.doorUse(doorActivated_, doorInReach(*player),
                                  world_.inventory(*player).count(pickup::ItemKind::Battery))) return false;
    doorActivated_ = true;
    return true;
}

RoomSave RoomHost::captureSave() {
    if (arena_) throw std::runtime_error("RoomSave supports the test room only");
    if (!ticks()) throw std::runtime_error("Room has not started yet");
    RoomSave s;
    if (gameplay_) s.gameplay=gameplay_->save();
    s.doorGuid = doorGuid_; s.boxGuid = boxGuid_;
    s.tick = ticks(); s.doorStep = doorStep_; s.doorActivated = doorActivated_;
    s.eye = eye(); s.aim = aim(); s.playerVelocity = physics_.walkerVelocity(walkers_.at(localPlayer).entity);
    const auto pose = physics_.pose();
    s.box = pose.box; s.boxRotation = pose.boxRotation; s.boxVelocity = physics_.boxVelocity();
    s.inventory = world_.inventory(localPlayer);
    s.worldRevision = world_.view().revision;
    if (patrol_) {
        s.patrol=patrol_->state;
        s.patrolVelocity=physics_.walkerVelocity(patrol_->body);
    }
    for (const auto& binding : pickups_) s.available.emplace(binding.placement.guid, world_.available(binding.id));
    return s;
}

pickup::Dispatch RoomHost::use(pickup::ConnectionId peer, pickup::PickupRequest request) {
    return server_.handle(peer, request, focus(server_.playerFor(peer).value()));
}
}
