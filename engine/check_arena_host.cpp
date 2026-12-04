#include "room_host.h"
#include <algorithm>
#include <cstdio>

void checkArena(const room::RoomMap& arenaMap) {
    // Isolate each authored enemy in the same clear lane, with the real Jolt floor and player capsule.
    for (const auto& spawn : arenaMap.objects) {
        if (spawn.type != "EnemySpawn") continue;
        auto map = arenaMap;
        map.objects.erase(std::remove_if(map.objects.begin(), map.objects.end(), [&](const room::Placement& p) {
            return p.type == "EnemySpawn" && p.guid != spawn.guid;
        }), map.objects.end());
        const auto start = map.first("SpawnPoint").position;
        for (auto& marker : map.objects)
            if (marker.guid == spawn.guid) marker.position = {start.x, 0, start.z + 4};
        room::RoomHost host(map);
        host.join();
        bool attacked = false, died = false, respawned = false;
        for (int tick = 0; tick < 2400 && !respawned; ++tick) {
            host.step({});
            const auto view = host.arenaFrame();
            if (spawn.definition == "ogre")
                attacked |= std::any_of(view.shots.begin(), view.shots.end(),
                    [](const auto& shot) { return shot.kind == arena::Missile::Grenade; });
            else {
                const auto expected = spawn.definition == "grunt" ? arena::Effect::Tracer : arena::Effect::Lightning;
                attacked |= std::any_of(view.effects.begin(), view.effects.end(),
                    [&](const auto& fx) { return fx.kind == expected; });
            }
            if (view.self.hp == 0) {
                died = true;
                if (!view.self.respawnIn || host.focus() || host.doorInReach())
                    throw std::runtime_error("Invalid state of dead player");
            }
            respawned = died && view.self.hp == 100;
        }
        std::printf("%s attack=%d death=%d respawn=%d ticks=%u\n", spawn.definition.c_str(),
            attacked, died, respawned, host.ticks());
        if (!attacked || !respawned) throw std::runtime_error("Headless enemy combat failed: " + spawn.definition);
    }
}
