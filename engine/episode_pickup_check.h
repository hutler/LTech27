#pragma once
#include "episode_host.h"
#include "json.hpp"
#include <algorithm>
#include <optional>

namespace episode {
inline const PlacedPickup& testPickup(const Frame& frame, const std::string& key) {
    auto it = std::find_if(frame.pickups.begin(), frame.pickups.end(), [&](const auto& p) { return p.key == key; });
    if (it == frame.pickups.end()) throw std::runtime_error("Missing test pickup: " + key);
    return *it;
}

// Both peers hold forward through the normal UDP input path. Only their starting positions are staged.
struct PickupRace {
    std::string key;
    std::filesystem::path directory;
    unsigned start = 0, collected = 0;
    bool complete = false;
    using Ammo = std::array<int,4>;
    std::array<Ammo,2> before{}, after{};
    void update(Campaign& game) {
        if (complete || key.empty() || !std::filesystem::exists(directory / "start")) return;
        const auto first = game.view(1), other = game.view(2);
        const auto& p = testPickup(first,key);
        const std::array<Ammo,2> ammo{first.combat.self.ammo, other.combat.self.ammo};
        if (!start) {
            for (int id : {1,2}) {
                const auto& walk = game.input(id).walk;
                if (walk.forward < .99f || std::abs(walk.yaw) > .001f) return;
            }
            if (!first.visible.at(p.index)) throw std::runtime_error("Pickup missing before the race");
            before = ammo;
            for (int id : {1,2}) {
                const auto lane = id == 1 ? -.45f : .45f;
                const auto feet = p.origin + arena::Vec{lane,-.35f,0};
                float inside = 0, outside = 4;
                auto overlap = [&](float distance) { return game.overlapsPickup(feet - arena::Vec{0,0,distance}, p.index); };
                if (!overlap(inside) || overlap(outside)) throw std::runtime_error("Unable to bracket the pickup boundary");
                while (outside - inside > .0002f) {
                    const float mid = (inside + outside) * .5f;
                    if (overlap(mid)) inside = mid; else outside = mid;
                }
                game.relocate(id, feet - arena::Vec{0,0,outside + .0005f});
            }
            start = first.tick;
        } else if (!collected) {
            if (first.visible.at(p.index)) {
                if (first.tick - start > 100) throw std::runtime_error("Two clients did not walk into pickup");
                return;
            }
            const auto eyeHeight = arena::Vec{0,1.75f,0};
            if (!game.overlapsPickup(first.eye-eyeHeight,p.index) || !game.overlapsPickup(other.eye-eyeHeight,p.index))
                throw std::runtime_error("Players reached the pickup on different ticks");
            collected = first.tick;
            after = ammo;
            if ((after[0] != before[0]) + (after[1] != before[1]) != 1)
                throw std::runtime_error("Expected exactly one changed inventory");
        } else {
            if (ammo != after || first.visible.at(p.index)) throw std::runtime_error("Repeated pickup grant");
            if (first.tick - collected >= 24) {
                room::writeAtomic(directory / "server.json", nlohmann::json{
                    {"key",key},{"index",p.index},{"start",start},{"tick",collected},{"overlaps",2},
                    {"before",before},{"after",after},{"heldThrough",first.tick}}.dump());
                complete = true;
            }
        }
    }
};

struct PickupWitness {
    std::string key;
    std::optional<PickupRace::Ammo> before, after;
    unsigned hiddenAt = 0;
    bool observe(const Frame& f, bool rendered, const std::filesystem::path& out) {
        const auto& p = testPickup(f,key);
        const bool shown = f.visible.at(p.index);
        if (rendered != shown) throw std::runtime_error("Pickup visibility differs from the Wicked mesh");
        if (!before) {
            if (!shown) throw std::runtime_error("Client missed the live pickup");
            before = f.combat.self.ammo;
            room::writeAtomic(out / "ready", std::to_string(f.player));
        }
        if (shown) {
            if (after || f.combat.self.ammo != *before) throw std::runtime_error("Pickup state changed before touch or reappeared");
            return false;
        }
        if (!after) { after = f.combat.self.ammo; hiddenAt = f.tick; }
        if (*after != f.combat.self.ammo) throw std::runtime_error("Client inventory changed twice");
        if (f.tick - hiddenAt < 32) return false;
        room::writeAtomic(out / "pickup.json", nlohmann::json{
            {"player",f.player},{"key",key},{"index",p.index},{"before",*before},{"after",*after},
            {"firstHidden",hiddenAt},{"heldThrough",f.tick},{"rendered",rendered}}.dump());
        return true;
    }
};
}

