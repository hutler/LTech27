#include "world.h"
#include <algorithm>
#include <cmath>

namespace arena {
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(Vec v) { return std::sqrt(dot(v, v)); }
Vec unit(Vec v) {
    float d = length(v);
    return d > 0.00001f ? v * (1.f / d) : Vec{};
}
static std::array<int, 4> loadout() {
    return {gun(Weapon::Shotgun).ammo, gun(Weapon::Nailgun).ammo, gun(Weapon::GrenadeLauncher).ammo,
            gun(Weapon::RocketLauncher).ammo};
}
static int health(Species s) { return s == Species::Grunt ? 55 : s == Species::Ogre ? 105 : 180; }
float enemyChest(Species s) { return s == Species::Grunt ? 1.15f : s == Species::Ogre ? 1.38f : 1.75f; }
World::World(const std::vector<Spawn>& spawns) {
    for (const auto& spawn : spawns) {
        Enemy enemy{};
        enemy.spawn = spawn.feet;
        enemy.view = {-int(enemies_.size() + 1), spawn.species, Intent::Idle, spawn.feet, 0,
                      health(spawn.species),     spawn.guid};
        enemies_.push_back(enemy);
    }
}
void World::connect(Actor id, Vec spawn) {
    auto [it, first] = players_.try_emplace(id);
    auto& p = it->second;
    if (first) {
        p.view.ammo = loadout();
        p.spawn = spawn;
        p.protection = tick_ + 90;
    }
    p.online = true;
    p.input.weapon = p.view.weapon;
    p.input.press = p.lastPress;
    p.input.fire = false;
}
void World::disconnect(Actor id) {
    auto it = players_.find(id);
    if (it != players_.end()) {
        it->second.online = false;
        it->second.input.fire = false;
    }
}
void World::forget(Actor id) {
    players_.erase(id);
    shots_.erase(
        std::remove_if(shots_.begin(), shots_.end(), [&](const Projectile& p) { return p.owner == id; }),
        shots_.end());
}
void World::command(Actor id, Command input, Vec aim) {
    auto it = players_.find(id);
    if (it == players_.end())
        return;
    if (unsigned(input.weapon) > 3)
        input.weapon = Weapon::Shotgun;
    it->second.input = input;
    it->second.aim = unit(aim);
}
bool World::alive(Actor id) const {
    auto it = players_.find(id);
    return it != players_.end() && it->second.online && it->second.view.hp > 0;
}
void World::effect(Effect kind, Vec from, Vec to) {
    if (effects_.size() >= 12)
        effects_.erase(effects_.begin());
    effects_.push_back({{++serial_, kind, from, to}, tick_ + (kind == Effect::Explosion ? 14u : 8u)});
}
void World::launch(Missile kind, Actor owner, Vec origin, Vec velocity) {
    shots_.push_back(
        {{++serial_, kind, origin}, owner, velocity, tick_ + (kind == Missile::Grenade ? 105u : 95u)});
}
void World::damage(Space& space, Actor id, Actor owner, int amount) {
    if (id == 0 || amount <= 0)
        return;
    if (id > 0) {
        if (!alive(id) || (owner > 0 && id != owner))
            return;
        auto& p = players_.at(id);
        if (tick_ < p.protection)
            return;
        p.view.hp = std::max(0, p.view.hp - amount);
        if (!p.view.hp) {
            p.respawnAt = tick_ + 120;
            space.remove(id);
        }
    } else {
        if (owner <= 0)
            return;
        auto& e = enemies_.at(size_t(-id - 1));
        if (e.view.hp <= 0)
            return;
        e.view.hp = std::max(0, e.view.hp - amount);
        auto it = players_.find(owner);
        if (it != players_.end())
            ++it->second.view.hits;
        if (!e.view.hp) {
            e.view.intent = Intent::Dead;
            space.remove(id);
            if (it != players_.end())
                ++it->second.view.frags;
        }
    }
}
void World::blast(Space& space, Actor owner, Vec origin) {
    effect(Effect::Explosion, origin, origin);
    auto splash = [&](Actor id, Vec center) {
        const float distance = length(center - origin);
        if (distance > 3.9f)
            return;
        const auto occlusion = space.trace(origin, center);
        if (!occlusion.solid || occlusion.actor == id)
            damage(space, id, owner, int(83.f * (1 - distance / 4.15f)));
    };
    for (auto& e : enemies_)
        if (e.view.hp > 0)
            splash(e.view.id, space.feet(e.view.id) + Vec{0, enemyChest(e.view.kind), 0});
    for (auto& [id, p] : players_)
        if (alive(id))
            splash(id, space.feet(id) + Vec{0, 1, 0});
}
void World::step(Space& space) {
    ++tick_;
    if (tick_ == 1)
        for (auto& e : enemies_)
            space.place(e.view.id, e.spawn, e.view.kind);
    effects_.erase(std::remove_if(effects_.begin(), effects_.end(),
                                  [&](const Transient& e) { return e.expires <= tick_; }),
                   effects_.end());
    for (auto& [id, p] : players_)
        if (p.online) {
            if (!p.view.hp) {
                if (tick_ < p.respawnAt)
                    continue;
                space.place(id, p.spawn, Species::Grunt);
                p.view.hp = 100;
                p.view.ammo = loadout();
                p.protection = tick_ + 90;
                p.lastPress = p.input.press;
                continue;
            }
            p.view.weapon = p.input.weapon;
            const bool pressed = p.input.press && p.lastPress != p.input.press;
            p.lastPress = p.input.press;
            if (p.input.fire || pressed)
                p.fire(*this, space, id);
        }
    for (auto& e : enemies_)
        e.think(*this, space);
    shots_.erase(std::remove_if(shots_.begin(), shots_.end(),
                                [&](Projectile& shot) { return !shot.advance(*this, space); }),
                 shots_.end());
    if (!enemies_.empty() &&
        std::all_of(enemies_.begin(), enemies_.end(), [](const Enemy& e) { return !e.view.hp; })) {
        if (!nextWave_)
            nextWave_ = tick_ + 180;
        if (tick_ >= nextWave_) {
            ++wave_;
            nextWave_ = 0;
            for (auto& e : enemies_) {
                e.view.hp = health(e.view.kind);
                e.view.feet = e.spawn;
                e.view.intent = Intent::Idle;
                e.nextAttack = tick_ + 90;
                e.windup = 0;
                space.place(e.view.id, e.spawn, e.view.kind);
            }
            for (auto& [id, p] : players_)
                p.view.ammo = loadout();
        }
    }
}
Frame World::view(Actor recipient) const {
    Frame f;
    f.wave = wave_;
    if (auto it = players_.find(recipient); it != players_.end()) {
        f.self = it->second.view;
        if (!f.self.hp && it->second.respawnAt > tick_)
            f.self.respawnIn = it->second.respawnAt - tick_;
    }
    for (const auto& [id, p] : players_)
        if (alive(id))
            f.alivePlayers.push_back(id);
    for (const auto& e : enemies_)
        f.enemies.push_back(e.view);
    for (const auto& p : shots_)
        f.shots.push_back(p.view);
    for (const auto& e : effects_)
        f.effects.push_back(e.view);
    return f;
}
} // namespace arena
