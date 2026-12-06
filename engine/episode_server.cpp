#include "episode_net.h"
#include "game_script.h"
#include "episode_step_check.h"
#include "episode_pickup_check.h"
#include "episode_impact_check.h"
#include "room_headless.h"
#include "wiHelper.h"
#include "wiPhysics.h"
#include <chrono>
#include <iostream>
#include <thread>

void verifyEpisodeScripts(const std::filesystem::path&, const std::filesystem::path&);

namespace {
using namespace episode;
arena::Vec middle(const Data& d, const Entity& e) {
    auto& b = d.brushes.at(e.brush);
    return (b.mins + b.maxs) * .5f - arena::Vec{0, .65f, 0};
}
void check(bool good, const std::string& why) {
    if (!good)
        throw std::runtime_error(why);
}
void verify(const std::filesystem::path& content) {
    const auto demo = readLevel(content,"e1m1");
    if (demo.entities.front().get("ltech_source_map") == "lq_e0m1") {
        Campaign game(content,"e1m1");
        game.join(1);
        game.join(2);
        const auto birth = game.view(1).eye;
        for (int i=0; i<180; ++i) game.step();
        const auto first = game.view(1), other = game.view(2);
        check(first.eye.y < birth.y-6 && (first.motion.swimming || first.motion.grounded) &&
              (other.motion.swimming || other.motion.grounded) && first.peers.count(2) &&
              arena::length(first.eye-other.eye) > .5f && !first.combat.enemies.empty(), "LibreQuake co-op spawn failed");
        auto gate = std::find_if(demo.entities.begin(),demo.entities.end(),[&](const Entity& e) {
            return e.get("classname") == "trigger_changelevel" && e.get("map") == demo.entities.front().get("ltech_demo_exit");
        });
        check(gate != demo.entities.end(), "Missing LibreQuake exit");
        game.relocate(1,middle(demo,*gate));
        game.step();
        check(game.view(1).finished && game.view(2).finished, "LibreQuake exit failed");
        std::cout << first.title << ": " << game.data().entities.size() << " entities, " << first.combat.enemies.size()
                  << " enemies, co-op spawns and shared exit verified\n";
        return;
    }
    for (int idx = 0; idx <= 8; ++idx) {
        const auto level = idx ? "e1m" + std::to_string(idx) : std::string("start");
        Campaign game(content, level);
        game.join(1);
        const auto spawn = game.view(1).eye;
        for (int i = 0; i < (level == "e1m8" ? 260 : 60); ++i)
            game.step();
        auto f = game.view(1);
        bool supported = level == "e1m8" ? std::abs(f.eye.y - (-23.75f + 1.75f)) < .25f
                                         : f.eye.y > spawn.y - 3 && f.eye.y < spawn.y + 2;
        check(f.level == level && supported,
              level + " failed spawn collision, delta=" + std::to_string(f.eye.y - spawn.y));
        std::cout << level << " colliders=" << game.data().brushes.size()
                  << " actors=" << f.combat.enemies.size() << " eyeY=" << f.eye.y << "\n";
        if (level == "e1m1") {
            Input input;
            input.walk.yaw = f.yaw;
            input.walk.forward = 1;
            auto start = f.eye;
            float peak = start.y;
            for (int t = 0; t < 70; ++t) {
                if (t == 0)
                    ++input.walk.combat.jump;
                game.command(1, input);
                game.step();
                peak = std::max(peak, game.view(1).eye.y);
            }
            auto end = game.view(1).eye;
            const float distance = std::hypot(end.x - start.x, end.z - start.z);
            std::cout << "E1M1 movement " << distance << " m, jump " << peak - start.y << " m\n";
            check(distance > 1.f && peak > start.y + .35f, "Walking or jumping failed at the E1M1 start");
            auto& entities = game.data().entities;
            auto panel = std::find_if(entities.begin(), entities.end(), [](const Entity& e) {
                return e.get("classname") == "func_door_secret" &&
                       e.get("message") == "Shoot this secret door...";
            });
            check(panel != entities.end(), "Missing E1M1 shootable secret");
            int index = int(panel - entities.begin());
            auto& brush = game.data().brushes.at(panel->brush);
            auto center = (brush.mins + brush.maxs) * .5f;
            for (float side : {-1.f, 1.f}) {
                Input shot;
                shot.walk.yaw = side < 0 ? 1.5707963f : -1.5707963f;
                game.relocate(1, center + arena::Vec{side * 1.5f, -1.75f, 0});
                shot.walk.combat.fire = true;
                game.command(1, shot);
                for (int t = 0; t < 75; ++t)
                    game.step();
                if (std::abs(game.view(1).offsets[index].x) > .25f)
                    break;
            }
            game.relocate(1, start - arena::Vec{0, 1.75f, 0});
            game.command(1, {});
            for (int t = 0; t < 440; ++t)
                game.step();
            auto secret = game.view(1).offsets[index];
            check(secret.x > .25f && secret.z > 1.7f, "E1M1 sliding secret did not open on both axes");
            std::cout << "E1M1 secret panel opened by firing and stayed open\n";
            Campaign lamps(content, level);
            lamps.join(1);
            lamps.join(2);
            const auto& d = lamps.data();
            auto lamp = std::find_if(d.entities.begin(), d.entities.end(), [](const Entity& e) {
                return e.get("classname") == "light" && e.get("targetname") == "t11";
            });
            auto trigger = std::find_if(d.entities.begin(), d.entities.end(), [](const Entity& e) {
                return e.get("classname") == "trigger_once" && e.get("target") == "t11";
            });
            check(lamp != d.entities.end() && trigger != d.entities.end(), "Missing E1M1 switched light");
            auto lampIndex = size_t(lamp - d.entities.begin());
            check(!lamps.view(1).visible[lampIndex] && !lamps.view(2).visible[lampIndex], "Lamp must start off");
            lamps.step();
            lamps.relocate(1, middle(d, *trigger));
            for (int i = 0; i < 10; ++i)
                lamps.step();
            check(lamps.view(1).visible[lampIndex] && lamps.view(2).visible[lampIndex], "Light switch failed");
            std::cout << "E1M1 light switch reached both players\n";
        }
        if (level == "e1m2") {
            const auto& d = game.data();
            int gate = -1, key = -1;
            for (int i = 0; i < int(d.entities.size()); ++i) {
                auto& e = d.entities[i];
                if (gate < 0 && e.get("classname") == "func_door" && (int(e.number("spawnflags")) & 16))
                    gate = i;
                if (e.get("classname") == "item_key1")
                    key = i;
            }
            check(key >= 0 && gate >= 0, "Missing silver key setup");
            auto contact = middle(d, d.entities[gate]);
            game.relocate(1, contact);
            game.step();
            check(game.view(1).keys == 0 && arena::length(game.view(1).offsets[gate]) == 0,
                  "Door opened without key");
            game.relocate(1, d.entities[key].origin);
            game.step();
            auto picked = game.view(1);
            check((picked.keys & 1) && !picked.visible[key], "Silver key pickup failed");
            game.relocate(1, contact);
            game.step();
            game.relocate(1, spawn - arena::Vec{0, 1.75f, 0});
            for (int t = 0; t < 90; ++t)
                game.step();
            check(arena::length(game.view(1).offsets[gate]) > .4f, "Silver door failed to move");
            std::cout << "E1M2 silver key and linked door passed\n";
        }
        std::vector<std::string> exits;
        for (const auto& e : game.data().entities)
            if (e.get("classname") == "trigger_changelevel" && isLevel(e.get("map")))
                exits.push_back(e.get("map"));
        for (const auto& dst : exits) {
            Campaign route(content, level);
            route.join(1);
            route.join(2);
            for (int i = 0; i < 4; ++i)
                route.step();
            if (level == "e1m7") {
                auto contact = [&](const std::string& type, const std::string& target) {
                    const auto& d = route.data();
                    for (auto& e : d.entities)
                        if (e.get("classname") == type && e.get("target") == target &&
                            !(int(e.number("spawnflags")) & 512)) {
                            auto at = e.brush < 0 ? e.origin : middle(d, e);
                            route.relocate(1, at);
                            route.step();
                            return;
                        }
                    throw std::runtime_error("Missing boss switch " + target);
                };
                contact("item_sigil", "t4");
                for (int shock = 0; shock < 3; ++shock) {
                    contact("func_button", "t12");
                    contact("func_button", "t13");
                    route.relocate(1, spawn - arena::Vec{0, 1.75f, 0});
                    for (int k = 0; k < 185; ++k)
                        route.step();
                    contact("func_button", "t14");
                    auto observed = route.view(1);
                    check(observed.bossHits == shock + 1,
                          "Boss circuit failed: strike " + std::to_string(shock + 1) +
                              " rune=" + std::to_string(observed.rune) + " hp=" +
                              std::to_string(observed.combat.self.hp) + " message=" + observed.message);
                    route.relocate(1, spawn - arena::Vec{0, 1.75f, 0});
                    for (int k = 0; k < 240; ++k)
                        route.step();
                }
            }
            auto& d = route.data();
            for (const auto& e : d.entities)
                if (e.get("classname") == "trigger_changelevel" && e.get("map") == dst) {
                    auto at = middle(d, e);
                    route.relocate(1, at);
                    break;
                }
            route.step();
            auto end = route.view(1);
            check(level == "e1m7" ? end.finished && end.rune : end.level == dst,
                  level + " failed exit to " + dst);
            check(route.view(2).generation == end.generation && route.view(2).finished == end.finished,
                  "Co-op transition split");
            std::cout << "transition " << level << " -> " << dst << " verified for both players\n";
        }
    }
}
} // namespace
int main(int argc, char** argv) {
    try {
        auto bin = std::filesystem::u8path(wi::helper::GetExecutablePath()).parent_path();
        std::filesystem::path content = bin / "content", stop, portFile, scriptCheck;
        std::string map = "e1m1", listen = "127.0.0.1:27888";
        episode::PickupRace race;
        bool verifyMode = false, verifySteps = false, impactRange = false;
        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "--impact-range") { impactRange = true; continue; }
            if (arg == "--verify-footsteps") { verifySteps = true; continue; }
            if (arg == "--verify") {
                verifyMode = true;
                continue;
            }
            if (++i >= argc)
                return 2;
            std::string val = argv[i];
            if (arg == "--content")
                content = val;
            else if (arg == "--verify-scripts")
                scriptCheck = std::filesystem::u8path(val);
            else if (arg == "--scripts")
                script::setGameDirectory(std::filesystem::u8path(val));
            else if (arg == "--race-pickup") race.key = val;
            else if (arg == "--race-dir") race.directory = std::filesystem::u8path(val);
            else if (arg == "--map")
                map = val;
            else if (arg == "--listen")
                listen = val;
            else if (arg == "--stop-file")
                stop = val;
            else if (arg == "--port-file")
                portFile = val;
            else
                return 2;
        }
        wi::jobsystem::Initialize(4);
        wi::physics::Initialize();
        wi::physics::SetFrameRate(room::tickRate);
        wi::physics::SetInterpolationEnabled(false);
        if (!scriptCheck.empty()) verifyEpisodeScripts(content, scriptCheck);
        else if (verifySteps) {
            episode::verifySupportLookup();
            episode::Campaign game(content,"e1m1");
            game.join(1);
            game.join(2);
            episode::StepRoute route;
            while (route.tick < route.endTick) route.advance(game);
            route.verify();
            std::cout << route.trace.str() << "Footstep route passed\n";
        } else if (verifyMode)
            verify(content);
        else {
            if (race.key.empty() != race.directory.empty()) return 2;
            if (impactRange && map != "e1m1") return 2;
            if (impactRange) episode::verifyImpactGeometry();
            episode::ImpactRange range;
            episode::Campaign campaign(content, map);
            episode::Server server(campaign, listen);
            if (!portFile.empty())
                room::writeAtomic(portFile, std::to_string(server.port()));
            std::cout << "LTech27 | " << campaign.data().entities.front().get("message") << " | " << map
                      << " | UDP " << server.port() << " | 60 Hz\n"
                      << std::flush;
            auto start = std::chrono::steady_clock::now();
            uint64_t t = 0;
            while (stop.empty() || !std::filesystem::exists(stop)) {
                server.step();
                if (!race.key.empty() && server.clients() == 2) race.update(campaign);
                if (impactRange && server.clients() == 2) range.update(campaign);
                ++t;
                if (t % 60 == 0 && !room::headless(true))
                    throw std::runtime_error("Dedicated server initialized graphics");
                std::this_thread::sleep_until(start + std::chrono::microseconds(t * 1000000 / 60));
            }
        }
        bool ok = room::headless(true);
        wi::jobsystem::ShutDown();
        return ok ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
