#include "world.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
namespace {
using namespace arena;
void require(bool ok, const char* why) {
    if (!ok)
        throw std::runtime_error(why);
}
// Simple collision fixture for deterministic gameplay rules. The arena LAN test runs real Jolt bodies.
class TestSpace : public Space {
  public:
    std::map<int, Vec> positions;
    std::map<int, Species> kinds;
    bool wall = false;
    int respawns = 0;
    Vec feet(int id) override { return positions.at(id); }
    void place(int id, Vec v, Species s) override {
        positions[id] = v;
        kinds[id] = s;
        if (id > 0)
            ++respawns;
    }
    void remove(int id) override { positions.erase(id); }
    void moveEnemy(int id, Vec dir, float speed) override {
        positions.at(id) = positions.at(id) + dir * (speed / 60);
    }
    Hit trace(Vec a, Vec b) override {
        const Vec d = b - a;
        const float len = length(d);
        if (len < .00001f)
            return {};
        const Vec u = unit(d);
        float nearest = len;
        Hit h{};
        auto consider = [&](float t, int id, Vec n) {
            if (t >= 0 && t <= nearest) {
                nearest = t;
                h = {true, id, a + u * t, n};
            }
        };
        if (u.y < 0)
            consider(-a.y / u.y, 0, {0, 1, 0});
        if (wall && std::abs(u.z) > .0001f)
            consider((2.f - a.z) / u.z, 0, {0, 0, u.z > 0 ? -1.f : 1.f});
        for (auto [id, p] : positions) {
            Vec center = p + Vec{0, id > 0 ? 1.1f : enemyChest(kinds[id]), 0};
            Vec m = a - center;
            float b0 = dot(m, u), c = dot(m, m) - .80f * .80f, disc = b0 * b0 - c;
            if (disc < 0 || c <= 0)
                continue;
            float t = -b0 - std::sqrt(disc);
            consider(t, id, unit(a + u * t - center));
        }
        return h;
    }
};
void guns() {
    for (int slot = 0; slot < 4; ++slot) {
        World w({{Species::Ogre, {0, 0, 6}}});
        TestSpace space;
        space.place(1, {}, Species::Grunt);
        w.connect(1, {});
        w.step(space);
        Weapon gunId = static_cast<Weapon>(slot);
        Vec aim = unit({0, slot == 2 ? -.21f : -.06f, 1});
        for (int i = 0; i < 115; ++i) {
            w.command(1, {gunId, false, 1, 0}, aim);
            w.step(space);
        }
        auto f = w.view(1);
        require(f.self.fired == 1 && f.self.ammo[slot] == gun(gunId).ammo - 1,
                "duplicate input consumed extra ammunition");
        require(f.self.hits > 0 && f.enemies.front().hp < 105, "weapon did not damage target");
    }
    World w({});
    TestSpace s;
    s.place(1, {}, Species::Grunt);
    w.connect(1, {});
    bool rose = false, exploded = false;
    float last = 99;
    for (int i = 0; i < 125; ++i) {
        w.command(1, {Weapon::GrenadeLauncher, false, 1, 0}, unit({0, -1, .1f}));
        w.step(s);
        auto f = w.view(1);
        if (!f.shots.empty()) {
            float y = f.shots.front().position.y;
            rose |= y > last + .01f;
            last = y;
        }
        for (const auto& e : f.effects)
            exploded |= e.kind == Effect::Explosion;
    }
    require(rose && exploded && w.view(1).shots.empty(), "grenade failed to rebound or expire");
}
void enemies() {
    for (auto kind : {Species::Grunt, Species::Ogre, Species::Shambler}) {
        World w({{kind, {0, 0, 4}}});
        TestSpace s;
        s.place(1, {}, Species::Grunt);
        w.connect(1, {});
        bool charge = false, attack = false, hurt = false;
        for (int i = 0; i < 450; ++i) {
            w.step(s);
            auto f = w.view(1);
            charge |= f.enemies[0].intent == Intent::Windup;
            hurt |= f.self.hp < 100;
            for (const auto& e : f.effects)
                attack |= (kind == Species::Grunt && e.kind == Effect::Tracer) ||
                          (kind == Species::Shambler && e.kind == Effect::Lightning);
            for (const auto& p : f.shots)
                attack |= kind == Species::Ogre && p.kind == Missile::Grenade;
        }
        require(charge && attack && hurt, "enemy attack, windup or damage missing");
    }
    World w({{Species::Shambler, {0, 0, 4}}});
    TestSpace s;
    s.place(1, {}, Species::Grunt);
    w.connect(1, {});
    s.wall = true;
    for (int i = 0; i < 400; ++i)
        w.step(s);
    require(w.view(1).self.hp == 100, "damage passed through wall");
    s.wall = false;
    bool dead = false, returned = false;
    for (int i = 0; i < 1200 && !returned; ++i) {
        w.step(s);
        auto f = w.view(1);
        dead |= f.self.hp == 0 && f.self.respawnIn > 0;
        returned = dead && f.self.hp == 100;
    }
    require(dead && returned && s.respawns == 2, "player did not die and respawn exactly once");
}
void waves() {
    World w({{Species::Grunt, {0, 0, 4}}});
    TestSpace s;
    s.place(1, {}, Species::Grunt);
    w.connect(1, {});
    s.place(2, {1, 0, 0}, Species::Grunt);
    w.connect(2, {1, 0, 0});
    w.step(s);
    for (int i = 0; i < 80; i++) {
        w.command(1, {Weapon::Shotgun, true, 0, 0}, unit({0, -.14f, 1}));
        w.step(s);
    }
    require(w.view(1).self.frags == 1 && w.view(2).self.frags == 0, "incorrect kill attribution");
    for (int i = 0; i < 185; ++i) {
        w.command(1, {}, {});
        w.step(s);
    }
    require(w.view(2).wave == 2 && w.view(2).enemies[0].hp == 55, "cooperative wave did not restart");
}
void cooperativeFireAndReconnect() {
    World world({});
    TestSpace space;
    for (int id : {1, 2}) {
        Vec start{0, 0, float((id - 1) * 4)};
        world.connect(id, start);
        space.place(id, start, Species::Grunt);
    }
    for (int i = 0; i < 100; ++i) world.step(space);
    const Command singleShot{Weapon::Nailgun, false, 1, 0};
    world.command(1, singleShot, unit({0, -.15f, 1}));
    for (int i = 0; i < 20; ++i) world.step(space);
    require(world.view(2).self.hp == 100 && world.view(1).self.fired == 1, "friendly fire or shot count");
    const auto ammo = world.view(1).self.ammo;
    world.disconnect(1);
    world.connect(1, {});
    world.step(space);
    world.command(1, singleShot, {0, 0, 1});
    world.step(space);
    const auto after = world.view(1).self;
    require(after.weapon == Weapon::Nailgun && after.fired == 1 && after.ammo == ammo,
            "reconnecting replayed a press or reset the loadout");
}
} // namespace
int main() {
    try {
        auto ground = arena::PlayerController::velocity({2, 0, 0}, {0, 0, 1}, true, true);
        auto air = arena::PlayerController::velocity(ground, {1, 0, 0}, false, true);
        require(ground.y > 6 && air.y == ground.y && air.x > ground.x, "jump or air strafe incorrect");
        guns();
        enemies();
        waves();
        cooperativeFireAndReconnect();
        std::puts("PASS four weapons, repeat input, grenade bounce/fuse, enemy attacks and cover, respawn, "
                  "frags and wave");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
