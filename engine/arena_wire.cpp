#include "lan_wire.h"
#include <cmath>

namespace lan {
namespace {
Json compact(arena::Vec p) {
    return {std::lround(1000 * p.x), std::lround(1000 * p.y), std::lround(1000 * p.z)};
}
arena::Vec point(const Json& j) {
    auto v = j.get<std::array<int, 3>>();
    return {v[0] * .001f, v[1] * .001f, v[2] * .001f};
}
template <class T> T tag(const Json& j, int limit) {
    const int value = j.get<int>();
    if (value < 0 || value > limit)
        throw std::out_of_range("Bad arena packet enum");
    return static_cast<T>(value);
}
} // namespace
Json packArena(const arena::Frame& f) {
    const auto& p = f.self;
    Json enemies = Json::array(), shots = Json::array(), fx = Json::array();
    for (const auto& e : f.enemies) {
        enemies.push_back({e.id, int(e.kind), int(e.intent), compact(e.feet), std::lround(10000 * e.yaw),
                           e.hp, e.placementGuid});
        if (e.hit.tick)
            enemies.back().push_back({e.hit.tick, compact(e.hit.impulse)});
    }
    for (const auto& s : f.shots)
        shots.push_back({s.id, int(s.kind), compact(s.position)});
    for (const auto& e : f.effects) {
        fx.push_back({e.id, int(e.kind), compact(e.from), compact(e.to)});
        if (e.attack != arena::AttackCue::None) fx.back().push_back(int(e.attack));
    }
    return {{"wave", f.wave},
            {"self", {p.hp, p.frags, int(p.weapon), p.ammo, p.fired, p.hits, p.respawnIn}},
            {"living", f.alivePlayers},
            {"enemies", enemies},
            {"shots", shots},
            {"fx", fx}};
}
arena::Frame unpackArena(const Json& j) {
    arena::Frame f;
    f.wave = j.at("wave");
    const auto& p = j.at("self");
    f.self = {p.at(0), p.at(1), tag<arena::Weapon>(p.at(2), 3), p.at(3).get<std::array<int, 4>>(), p.at(4),
              p.at(5), p.at(6)};
    f.alivePlayers = j.at("living").get<std::vector<int>>();
    for (const auto& e : j.at("enemies")) {
        f.enemies.push_back({e.at(0), tag<arena::Species>(e.at(1), int(arena::Species::Zombie)), tag<arena::Intent>(e.at(2), 4),
                             point(e.at(3)), e.at(4).get<int>() * .0001f, e.at(5),
                             e.at(6).get<std::string>()});
        if (e.size() > 7) {
            const auto& hit = e.at(7);
            f.enemies.back().hit = {hit.at(0), point(hit.at(1))};
        }
    }
    for (const auto& s : j.at("shots"))
        f.shots.push_back({s.at(0), tag<arena::Missile>(s.at(1), 2), point(s.at(2))});
    for (const auto& e : j.at("fx")) {
        f.effects.push_back({e.at(0), tag<arena::Effect>(e.at(1), 3), point(e.at(2)), point(e.at(3))});
        if (e.size() > 4) f.effects.back().attack = tag<arena::AttackCue>(e.at(4), int(arena::AttackCue::BossThrow));
    }
    return f;
}
} // namespace lan
