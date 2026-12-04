#include "check_arena_client.h"
#include "room_map.h"
#include <cmath>
#include <sstream>
room::WalkInput ArenaPlaythrough::drive(const lan::Frame* f) {
    room::WalkInput input;
    if (!f || !f->arena)
        return input;
    const auto& frame = *f->arena;
    if (!first_) {
        if (!f->tick || f->players.size() < (role_ == "solo" ? 1u : 2u))
            return input;
        first_ = switchAt_ = f->tick;
        initialAmmo_ = frame.self.ammo;
        startY_ = maxY_ = f->eye.y;
    }
    const auto age = f->tick - first_;
    maxY_ = std::max(maxY_, f->eye.y);
    input.combat.weapon = static_cast<arena::Weapon>(std::min(3u, slot_));
    input.combat.fire = age > 15;
    input.combat.jump = age > 6 ? 1 : 0;
    input.right = age < 22 ? (f->player % 2 ? 1.f : -1.f) : 0.f;
    float best = 1e6f;
    for (const auto& e : frame.enemies)
        if (e.hp > 0) {
            const arena::Vec d{e.feet.x - f->eye.x, e.feet.y + 1.25f - f->eye.y, e.feet.z - f->eye.z};
            const float dist = std::hypot(d.x, d.y, d.z);
            if (dist >= best)
                continue;
            best = dist;
            input.yaw = std::atan2(d.x, d.z);
            input.pitch = std::atan2(d.y, std::hypot(d.x, d.z));
        }
    if (slot_ < 4 && frame.self.weapon == input.combat.weapon && f->tick > switchAt_ + 28 &&
        frame.self.ammo[slot_] < initialAmmo_[slot_]) {
        ++slot_;
        switchAt_ = f->tick;
    }
    return input;
}
bool ArenaPlaythrough::presented(const lan::Frame& f, bool models, const std::wstring& hud) {
    if (!first_ || !f.arena)
        return false;
    const auto& a = *f.arena;
    const auto healthText = L"HP " + std::to_wstring(a.self.hp) + L"    ";
    const auto ammoText = L"  " + std::to_wstring(a.self.ammo.at(static_cast<size_t>(a.self.weapon))) + L"    ";
    if (!models || a.enemies.size() != 3 || hud.find(healthText) != 0 || hud.find(ammoText) == hud.npos)
        throw std::runtime_error("Arena render or HUD disagrees with snapshot");
    std::ostringstream line;
    line << a.wave;
    for (const auto& e : a.enemies) {
        if (e.placementGuid.size() != 36)
            throw std::runtime_error("Enemy lost its map GUID");
        line << ' ' << e.id << ' ' << e.placementGuid << ' ' << e.hp << ' ' << int(e.intent) << ' '
             << std::lround(1000 * e.feet.x) << ' ' << std::lround(1000 * e.feet.z);
    }
    trace_.emplace(f.tick, line.str());
    sawShots_ |= !a.shots.empty();
    sawEffects_ |= !a.effects.empty();
    sawDamage_ |= a.self.hits > 0;
    if (slot_ < 4 || f.tick < switchAt_ + 32)
        return false;
    if (maxY_ < startY_ + .25f || !sawShots_ || !sawEffects_ || !sawDamage_)
        throw std::runtime_error("Missing jump, projectile, effect or confirmed damage");
    std::ostringstream trace;
    for (auto& [tick, state] : trace_)
        trace << tick << ' ' << state << '\n';
    room::writeAtomic(dir_ / (role_ + ".arena"), trace.str());
    room::writeAtomic(dir_ / (role_ + ".passed"),
                      "id=" + std::to_string(f.player) + " guns=4 hits=" + std::to_string(a.self.hits) +
                          " shots=" + std::to_string(a.self.fired) +
                          " jumpHeight=" + std::to_string(maxY_ - startY_) + " species=3");
    passed = true;
    return true;
}
