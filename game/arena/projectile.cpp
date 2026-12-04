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
    if (!done && hit.solid && hit.actor != owner) {
        view.position = hit.point + hit.normal * .035f;
        if (grenade && !hit.actor) {
            velocity = (velocity - hit.normal * (2 * dot(velocity, hit.normal))) * .57f;
            if (length(velocity) < .55f)
                velocity = {};
        } else {
            if (view.kind == Missile::Nail) {
                world.damage(space, hit.actor, owner, 16);
                world.effect(Effect::Impact, hit.point, hit.point);
            } else if (hit.actor)
                world.damage(space, hit.actor, owner, 16);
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
