#include "world.h"
#include "script_rules.h"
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
    auto& rules = combatRules();
    const auto stats = enemyStats(v.kind);
    const auto decision = rules.think(target, best, stats.reach, int(world.tick_), this->target,
                                      int(windup), int(nextAttack), int(stats.windup), int(stats.recovery));
    const bool strike = decision[3] != int(nextAttack);
    v.intent = static_cast<Intent>(decision[0]);
    this->target = decision[1];
    windup = unsigned(decision[2]);
    nextAttack = unsigned(decision[3]);
    if (target) v.yaw = std::atan2(toward.x, toward.z);
    const bool pursue = v.intent == Intent::Pursue;
    const Vec walk = v.kind == Species::Wizard ? toward : Vec{toward.x, 0, toward.z};
    space.moveEnemy(v.id, pursue ? unit(walk) : Vec{}, pursue ? stats.speed : 0);
    if (!strike) return;
    const auto [missile, speed, effect, cue] = rules.attack(int(v.kind), best);
    if (missile >= 0) {
        if (world.shots_.size() >= 40 || missile > int(Missile::Rocket)) return;
        const auto arc = missile == int(Missile::Grenade) ? Vec{0, 4, 0} : Vec{};
        world.launch(Missile(missile), v.id, eye, unit(toward) * float(speed) + arc);
        world.effect(Effect(effect), eye, eye + unit(toward) * .3f, AttackCue(cue));
    } else {
        world.effect(Effect(effect), eye, eye + toward, AttackCue(cue));
        world.damage(space, target, v.id, stats.damage);
    }
}
} // namespace arena
