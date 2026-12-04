#include "arena_host.h"
namespace room {
namespace {
using DirectX::XMFLOAT3;
arena::Vec vec(XMFLOAT3 p) { return {p.x, p.y, p.z}; }
XMFLOAT3 pos(arena::Vec p) { return {p.x, p.y, p.z}; }
std::vector<arena::Spawn> spawns(const RoomMap& map) {
    std::vector<arena::Spawn> list;
    for (const auto& p : map.objects)
        if (p.type == "EnemySpawn") {
            auto kind = p.definition == "grunt"  ? arena::Species::Grunt
                        : p.definition == "ogre" ? arena::Species::Ogre
                                                 : arena::Species::Shambler;
            list.push_back({kind, vec(p.position), p.guid});
        }
    return list;
}
} // namespace
ArenaHost::ArenaHost(PhysicsRoom& physics, const RoomMap& map) : physics_(physics), world_(spawns(map)) {}
void ArenaHost::connect(int id, wi::ecs::Entity& handle, XMFLOAT3 spawn) {
    players_[id] = &handle;
    spawn.y -= 1.75f;
    world_.connect(id, vec(spawn));
    if (!world_.alive(id))
        remove(id);
}
void ArenaHost::detach(int id) {
    world_.disconnect(id);
    players_.erase(id);
}
void ArenaHost::forget(int id) {
    world_.forget(id);
    players_.erase(id);
}
wi::ecs::Entity ArenaHost::body(int id) const { return id > 0 ? *players_.at(id) : enemies_.at(id); }
arena::Vec ArenaHost::feet(int id) { return vec(physics_.characterFeet(body(id))); }
arena::Hit ArenaHost::trace(arena::Vec from, arena::Vec to) {
    const auto hit = physics_.trace(pos(from), pos(to));
    int actor = 0;
    if (hit.entity) {
        for (const auto& [id, ptr] : players_)
            if (*ptr == hit.entity)
                actor = id;
        for (const auto& [id, e] : enemies_)
            if (e == hit.entity)
                actor = id;
    }
    return {bool(hit.entity), actor, vec(hit.point), vec(hit.normal)};
}
void ArenaHost::moveEnemy(int id, arena::Vec direction, float speed) {
    physics_.walk(body(id), pos(direction), speed);
}
void ArenaHost::place(int id, arena::Vec spawn, arena::Species kind) {
    if (id > 0)
        *players_.at(id) = physics_.addCharacter(pos(spawn));
    else {
        const float radius = kind == arena::Species::Grunt  ? .34f
                             : kind == arena::Species::Ogre ? .49f
                                                            : .64f;
        const float height = kind == arena::Species::Shambler ? .87f : .63f;
        enemies_[id] = physics_.addCharacter(pos(spawn), radius, height);
    }
}
void ArenaHost::remove(int id) {
    auto handle = body(id);
    if (handle)
        physics_.removeWalker(handle);
    if (id > 0)
        *players_.at(id) = wi::ecs::INVALID_ENTITY;
    else
        enemies_.erase(id);
}
void ArenaHost::control(int id, const arena::Command& cmd, XMFLOAT3 aim, XMFLOAT3 wish, bool jump) {
    if (!world_.alive(id))
        return;
    world_.command(id, cmd, vec(aim));
    const auto handle = body(id);
    const auto velocity = arena::PlayerController::velocity(vec(physics_.walkerVelocity(handle)), vec(wish),
                                                            physics_.grounded(handle), jump);
    physics_.setWalkerVelocity(handle, pos(velocity));
}
} // namespace room
