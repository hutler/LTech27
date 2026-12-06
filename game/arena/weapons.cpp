#include "world.h"
#include "script_rules.h"

namespace arena {
Gun gun(Weapon weapon) {
    const auto profile = combatRules().gun(int(weapon));
    return {unsigned(profile[0]), profile[1]};
}
void World::Player::fire(World& world, Space& space, Actor id) {
    const auto w = view.weapon;
    auto& ammo = view.ammo.at(static_cast<size_t>(w));
    auto& rules = combatRules();
    const auto [cooldown, pellets, missile] = rules.fire(int(w), ammo, world.tick_, nextFire, int(world.shots_.size()));
    if (cooldown <= 0 || !ammo || pellets < 0 || pellets > 64 ||
        (!pellets && (missile < 0 || missile > int(Missile::Rocket)))) return;
    --ammo;
    nextFire = world.tick_ + cooldown;
    ++view.fired;
    const Vec eye = space.feet(id) + Vec{0, 1.75f, 0};
    if (!pellets) {
        world.launch(Missile(missile), id, eye, rules.launch(missile, aim));
        return;
    }
    const auto hitRule = rules.hit(int(w));
    for (int i = 0; i < pellets; ++i) {
        const Vec ray = rules.pellet(aim, i);
        const auto end = eye + ray * hitRule[2];
        const auto hit = space.trace(eye, end);
        const auto point = hit.solid ? hit.point : end;
        const bool materialHit = space.weaponSegment(id, w, eye, point, hit);
        if (i % 3 == 0 && !materialHit) world.effect(Effect::Tracer, eye + ray * .5f, point);
        if (hit.solid) world.damage(space, hit.actor, id, int(hitRule[0]), aim * hitRule[1]);
    }
}
}
