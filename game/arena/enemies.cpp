#include "world.h"
#include <algorithm>
#include <cmath>

namespace arena {
void World::Enemy::think(World& world, Space& space) {
    auto& v = view;
    if (v.hp <= 0)
        return;
    v.feet = space.feet(v.id);
    const Vec eye = v.feet + Vec{0, enemyChest(v.kind), 0};
    Actor target = 0;
    float best = 100;
    Vec toward{};
    for (auto& [id, p] : world.players_)
        if (world.alive(id)) {
            Vec delta = space.feet(id) + Vec{0, 1.1f, 0} - eye;
            float d = length(delta);
            if (d >= best)
                continue;
            const auto wall = space.trace(eye, eye + delta);
            if (wall.solid && wall.actor != id)
                continue;
            best = d;
            target = id;
            toward = delta;
        }
    if (!target) {
        v.intent = Intent::Idle;
        windup = 0;
        space.moveEnemy(v.id, {}, 0);
        return;
    }
    v.yaw = std::atan2(toward.x, toward.z);
    const float reach = v.kind == Species::Grunt ? 13.f : v.kind == Species::Ogre ? 12.f : 11.f;
    if (best > reach) {
        v.intent = Intent::Pursue;
        windup = 0;
        space.moveEnemy(v.id, unit({toward.x, 0, toward.z}), v.kind == Species::Grunt ? 2.9f : 1.9f);
        return;
    }
    space.moveEnemy(v.id, {}, 0);
    if (world.tick_ < nextAttack) {
        v.intent = world.tick_ + 65 > nextAttack ? Intent::Idle : Intent::Attack;
        return;
    }
    if (!windup || this->target != target) {
        this->target = target;
        windup = world.tick_ + (v.kind == Species::Shambler ? 48u : v.kind == Species::Ogre ? 32u : 22u);
    }
    v.intent = Intent::Windup;
    if (world.tick_ < windup)
        return;
    windup = 0;
    v.intent = Intent::Attack;
    if (v.kind == Species::Ogre && best > 2.2f) {
        if (world.shots_.size() < 40)
            world.launch(Missile::Grenade, v.id, eye, unit(toward) * 11 + Vec{0, 4, 0});
    } else {
        world.effect(v.kind == Species::Shambler ? Effect::Lightning : Effect::Tracer, eye, eye + toward);
        world.damage(space, target, v.id,
                     v.kind == Species::Grunt      ? 7
                     : v.kind == Species::Shambler ? 23
                                                   : 17);
    }
    nextAttack = world.tick_ + (v.kind == Species::Grunt ? 76u : 96u);
}
} // namespace arena
