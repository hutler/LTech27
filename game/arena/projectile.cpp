#include "world.h"
#include <algorithm>
#include <cmath>

namespace arena {
bool World::Projectile::advance(World& world, Space& space) {
    bool done = world.tick_ >= expires;
    const bool grenade = view.kind == Missile::Grenade;
    if (grenade)
        velocity.y -= 13.f / 60;
    const Vec start = view.position, end = start + velocity * (1.f / 60);
    const auto hit = space.trace(start, end);
    const bool contact = hit.solid && hit.actor != owner;
    const bool materialHit = !done && owner > 0 && view.kind == Missile::Nail &&
        space.weaponSegment(owner, Weapon::Nailgun, start, contact ? hit.point : end, contact ? hit : Hit{});
    if (!done && contact) {
        view.position = hit.point + hit.normal * .035f;
        if (grenade && !hit.actor) {
            velocity = (velocity - hit.normal * (2 * dot(velocity, hit.normal))) * .57f;
            if (length(velocity) < .55f)
                velocity = {};
        } else {
            if (view.kind == Missile::Nail) {
                world.damage(space, hit.actor, owner, 16, unit(velocity) * .75f);
                if (!materialHit) world.effect(Effect::Impact, hit.point, hit.point);
            } else if (hit.actor)
                world.damage(space, hit.actor, owner, 16, unit(velocity) * 2.4f);
            done = true;
        }
    } else if (!done)
        view.position = end;
    if (done) {
        if (view.kind != Missile::Nail)
            world.blast(space, owner, view.position);
    }
    return !done;
}
} // namespace arena
