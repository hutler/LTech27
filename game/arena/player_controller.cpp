#include "world.h"
#include <algorithm>
#include <cmath>

namespace arena {
Vec PlayerController::velocity(Vec v, Vec wish, bool ground, bool jump) {
    constexpr float dt = 1.f / 60.f;
    float speed = std::hypot(v.x, v.z);
    if (ground && !jump && speed > 0) {
        float factor = std::max(0.f, speed - std::max(2.f, speed) * 7.f * dt) / speed;
        v.x *= factor;
        v.z *= factor;
    }
    const float magnitude = std::min(1.f, length(wish));
    Vec dir = unit(wish);
    float cap = (ground ? 7.4f : 2.6f) * magnitude;
    float change = std::clamp(cap - dot(v, dir), 0.f, (ground ? 80.f : 19.f) * dt * magnitude);
    v = v + dir * change;
    if (ground && jump)
        v.y = 6.4f;
    return v;
}
} // namespace arena
