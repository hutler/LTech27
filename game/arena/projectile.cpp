#include "world.h"
#include "script_rules.h"
#include <algorithm>
#include <cmath>

namespace arena {
bool World::Projectile::advance(World& world, Space& space) {
    auto& rules = combatRules();
    const bool expired = world.tick_ >= expires;
    velocity = rules.integrate(int(view.kind), velocity);
    const Vec start = view.position, end = start + velocity * (1.f / 60);
    const auto hit = space.trace(start, end);
    const bool contact = hit.solid && hit.actor != owner;
    const bool materialHit = !expired && owner > 0 && view.kind == Missile::Nail &&
        space.weaponSegment(owner, Weapon::Nailgun, start, contact ? hit.point : end, contact ? hit : Hit{});
    const auto response = rules.contact(int(view.kind), expired, contact, hit.actor);
    if (response == 1 || response == 2) {
        view.position = hit.point + hit.normal * .035f;
        if (response == 1) {
            velocity = rules.bounce(velocity, hit.normal);
        } else {
            const auto profile = rules.hit(int(view.kind) + 1);
            world.damage(space, hit.actor, owner, int(profile[0]), unit(velocity) * profile[1]);
            if (view.kind == Missile::Nail && !materialHit) world.effect(Effect::Impact, hit.point, hit.point);
        }
    } else if (response == 0)
        view.position = end;
    const bool done = response >= 2;
    if (done) {
        if (view.kind != Missile::Nail)
            world.blast(space, owner, view.position);
    }
    return !done;
}
} // namespace arena
