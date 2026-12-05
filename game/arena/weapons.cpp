#include "world.h"
#include <algorithm>
#include <cmath>

namespace arena {
const Gun& gun(Weapon w) {
    static constexpr std::array<Gun, 4> guns{{{32, 24}, {5, 100}, {43, 12}, {38, 12}}};
    return guns.at(static_cast<size_t>(w));
}
void World::Player::fire(World& world, Space& space, Actor id) {
    const Weapon w = view.weapon;
    auto& ammo = view.ammo.at(static_cast<size_t>(w));
    if (!ammo || nextFire > world.tick_ || (w != Weapon::Shotgun && world.shots_.size() >= 40))
        return;
    --ammo;
    nextFire = world.tick_ + gun(w).cooldown;
    ++view.fired;
    const Vec eye = space.feet(id) + Vec{0, 1.75f, 0}, dir = aim;
    if (w == Weapon::Shotgun) {
        Vec side = unit(cross({0, 1, 0}, dir)), up = unit(cross(dir, side));
        for (int i = 0; i < 9; ++i) {
            const float a = 0.78539816f * (i - 1);
            Vec ray = i ? unit(dir + side * (.053f * std::cos(a)) + up * (.053f * std::sin(a))) : dir;
            Vec end = eye + ray * 52;
            const auto hit = space.trace(eye, end);
            const bool materialHit = space.weaponSegment(id, w, eye, hit.solid ? hit.point : end, hit);
            if (i % 3 == 0 && !materialHit)
                world.effect(Effect::Tracer, eye + ray * .5f, hit.solid ? hit.point : end);
            if (hit.solid)
                world.damage(space, hit.actor, id, 8, dir * 1.6f);
        }
    } else {
        const auto kind = w == Weapon::Nailgun           ? Missile::Nail
                          : w == Weapon::GrenadeLauncher ? Missile::Grenade
                                                         : Missile::Rocket;
        const auto velocity = kind == Missile::Nail     ? dir * 30
                              : kind == Missile::Rocket ? dir * 17
                                                        : dir * 12 + Vec{0, 4.2f, 0};
        world.launch(kind, id, eye, velocity);
    }
}
} // namespace arena
