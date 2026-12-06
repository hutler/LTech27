#include "room_physics.h"
#include "room_headless.h"
#include "wiPhysics.h"
#include "wiHelper.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

using room::headless;

void checkGameplayWorld(const room::RoomMap&, const std::filesystem::path&);
void checkPickup(const room::RoomMap& map);
void checkMovingDoorReload(const room::RoomMap& map, const std::filesystem::path& scratch);
void checkArena(const room::RoomMap& map);
void checkDoorSave(const room::RoomMap&, const std::filesystem::path&, bool load);

int main(int argc, char** argv) {
    if (!headless()) return 1;
    const bool gameplay = argc > 1 && std::string(argv[1]) == "--verify-pickup";
    const bool arena = argc > 1 && std::string(argv[1]) == "--verify-arena";
    const bool loadDoor = argc > 1 && std::string(argv[1]) == "--load-door";
    const bool door = loadDoor || (argc > 1 && std::string(argv[1]) == "--save-door");
    const bool reload = argc > 1 && std::string(argv[1]) == "--verify-script";
    const bool core = argc > 1 && std::string(argv[1]) == "--verify-gameplay-core";
    if ((door || reload || core) && argc < 3) return 2;
    const int pathIndex = (door || reload || core) ? 3 : (gameplay || arena) ? 2 : 1;
    if (argc > pathIndex + 1) return 2;
    namespace fs = std::filesystem;
    room::RoomMap map;
    try {
        const auto bin = fs::u8path(wi::helper::GetExecutablePath()).parent_path();
        map = room::readManifest(argc > pathIndex ? fs::u8path(argv[pathIndex]) :
            bin / (arena ? "maps/arena.server.json" : "maps/test-room.server.json"));
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
    wi::jobsystem::Initialize(4);
    wi::physics::Initialize();
    wi::physics::SetFrameRate(room::tickRate);
    wi::physics::SetInterpolationEnabled(false);

    bool ok = true;
    if (gameplay || door || arena || reload || core) {
        try {
            if (core) checkGameplayWorld(map,fs::u8path(argv[2]));
            else if (door) checkDoorSave(map, fs::u8path(argv[2]), loadDoor);
            else if (reload) checkMovingDoorReload(map, fs::u8path(argv[2]));
            else if (arena) checkArena(map);
            else checkPickup(map);
        } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); ok = false; }
        wi::jobsystem::ShutDown();
        return ok && headless() ? 0 : 1;
    }
    {
        room::PhysicsRoom world(map);
        const auto& spawn = map.first("SpawnPoint");
        const auto& item = map.first("PickupItem");
        std::printf("map objects=%zu spawn=%s pickup=%s center=(%.2f,%.2f,%.2f) definition=%s\n",
            map.objects.size(), spawn.guid.c_str(), item.guid.c_str(), item.position.x, item.position.y,
            item.position.z, item.definition.c_str());
        ok &= world.pickupAt(item.position) == item.guid && world.pickupAt(spawn.position).empty();
        for (int i = 1; i <= room::probeTicks; ++i) {
            world.step(unsigned(std::clamp(i - 120, 0, int(room::doorTravelTicks)))); // scripted adapter test
            ok &= headless();
            if (i == 1 || i == 30 || i == 120 || i == 180 || i == 240 || i == room::probeTicks) {
                const auto p = world.pose();
                const bool atOrigin = world.rayHitsDoor(0);
                const bool atEnd = world.rayHitsDoor(2.4f);
                std::printf("tick=%d boxY=%.6f doorX=%.6f rayClosed=%d rayOpen=%d\n",
                    i, p.box.y, p.door.x, atOrigin, atEnd);
                ok &= std::isfinite(p.box.y) && std::isfinite(p.door.x);
                if (i == 1) ok &= p.box.y > 3.9f && atOrigin && !atEnd;
                if (i == 30) ok &= p.box.y < 3.6f && p.box.y > 1.5f;
                if (i >= 120) ok &= std::abs(p.box.y - 0.5f) < 0.05f;
                if (i == 180) ok &= std::abs(p.door.x - 1.2f) < 0.03f;
                if (i >= 240) ok &= std::abs(p.door.x - 2.4f) < 0.03f && !atOrigin && atEnd;
            }
        }
        ok &= world.ticks() == room::probeTicks;
    }
    wi::jobsystem::ShutDown();
    ok &= headless();
    std::printf("%s: checked window, graphics device, D3D12/Vulkan runtime and physics for %d ticks\n",
        ok ? "PASS" : "FAIL", room::probeTicks);
    return ok ? 0 : 1;
}
