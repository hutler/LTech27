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
    const auto& stats=enemyStats(v.kind);
    if (best > stats.reach) {
        v.intent = Intent::Pursue;
        windup = 0;
        space.moveEnemy(v.id, v.kind==Species::Wizard?unit(toward):unit({toward.x, 0, toward.z}), stats.speed);
        return;
    }
    space.moveEnemy(v.id, {}, 0);
    if (world.tick_ < nextAttack) {
        v.intent = world.tick_ + 65 > nextAttack ? Intent::Idle : Intent::Attack;
        return;
    }
    if (!windup || this->target != target) {
        this->target = target;
        windup = world.tick_ + stats.windup;
    }
    v.intent = Intent::Windup;
    if (world.tick_ < windup)
        return;
    windup = 0;
    v.intent = Intent::Attack;
    if (v.kind == Species::Ogre && best > 2.2f) {
        if (world.shots_.size() < 40) {
            world.launch(Missile::Grenade, v.id, eye, unit(toward) * 11 + Vec{0, 4, 0});
            world.effect(Effect::Impact, eye, eye + unit(toward) * .3f, AttackCue::OgreGrenade);
        }
    } else if(stats.attack==Attack::Throw || stats.attack==Attack::Spike){
        if (world.shots_.size() < 40) {
            world.launch(Missile::Nail,v.id,eye,unit(toward)*(stats.attack==Attack::Throw?9.f:16.f));
            world.effect(Effect::Impact, eye, eye + unit(toward) * .3f,
                         stats.attack == Attack::Throw ? AttackCue::ZombieThrow : AttackCue::WizardSpike);
        }
    } else {
        const auto effect=stats.attack==Attack::Lightning?Effect::Lightning:stats.attack==Attack::Shot?Effect::Tracer:Effect::Impact;
        static constexpr AttackCue cues[] = {AttackCue::GruntShot, AttackCue::OgreSaw, AttackCue::ShamblerBolt,
            AttackCue::Bite, AttackCue::KnightSlash, AttackCue::WizardSpike, AttackCue::FiendClaw, AttackCue::ZombieThrow};
        world.effect(effect, eye, eye+toward, cues[size_t(v.kind)]);
        world.damage(space,target,v.id,stats.damage);
    }
    nextAttack = world.tick_+stats.recovery;
}
} // namespace arena
