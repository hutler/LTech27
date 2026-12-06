#include "episode_host.h"
#include "episode_view_rules.h"
#include "game_script.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>

namespace fs = std::filesystem;
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("Missing test script " + file.u8string());
    return {std::istreambuf_iterator<char>{in}, {}};
}
std::string replace(std::string source, const std::string& before, const std::string& after) {
    const auto at = source.find(before);
    require(at != source.npos, "Script test fixture changed");
    source.replace(at, before.size(), after);
    return source;
}
}
void verifyEpisodeScripts(const fs::path& content, const fs::path& scratch) {
    const auto source = fs::canonical(script::gameDirectory());
    for (auto parent = fs::weakly_canonical(fs::absolute(scratch)); ; parent = parent.parent_path()) {
        if (fs::exists(parent) && fs::equivalent(source, parent))
            throw std::runtime_error("Choose a test directory outside the live script tree");
        if (parent == parent.root_path()) break;
    }
    const auto run = scratch / std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    fs::create_directories(run);
    fs::copy(source, run, fs::copy_options::recursive);
    script::setGameDirectory(run);
    const auto weapons = run / "classes/nailgun.das";
    if (!fs::exists(weapons)) fs::copy_file(script::binaryDirectory()/"scripts/gameplay/classes/nailgun.das",weapons);
    const auto baseline = read(weapons);
    episode::ViewRules view;
    require(view.hud(80, 1, 41, 2, 1, true) == "HP 80     Nailgun  41     Frags 2     Silver key     Rune" &&
            view.crosshair(80,false,false) && !view.crosshair(80,true,false), "HUD or crosshair contract changed");
    episode::Campaign game(content, "e1m1");
    game.join(1);
    game.join(2);
    const auto epoch = game.view(1).generation;
    episode::Input input;
    input.walk.combat.weapon = arena::Weapon::Nailgun;
    input.walk.combat.fire = true;
    game.command(1, input);
    auto tick = [&](int count) { while (count-- > 0) game.step(); };
    tick(30);
    auto first = game.view(1).combat.self;
    require(first.fired == 6 && first.ammo[1] == 94, "Baseline nailgun rate or ammunition changed");
    const auto peer = game.view(2).combat.self;

    room::writeAtomic(weapons, baseline + "\ninvalid script syntax !\n");
    tick(30);
    first = game.view(1).combat.self;
    require(first.fired == 12 && first.ammo[1] == 88, "Bad import displaced live combat rules");
    const auto faster = replace(baseline, "interval=5", "interval=2");
    room::writeAtomic(weapons, replace(faster, "\"Nailgun\"", "\"Test nailgun\""));
    view.module.poll();
    require(view.hud(80, 1, 41, 2, 1, true).find("Test nailgun") != std::string::npos,
            "Client HUD did not reload its imported definition");
    tick(30);
    first = game.view(1).combat.self;
    require(first.fired == 27 && first.ammo[1] == 73, "Updated imported cooldown did not retain inventory");
    require(game.view(1).generation == epoch && game.view(2).generation == epoch &&
            game.view(2).combat.self.ammo == peer.ammo, "Reload changed peer state or replaced the level");

    const auto combat = run / "combat.das";
    const auto combatSource = read(combat);
    room::writeAtomic(combat, replace(combatSource, "if (ammo <= 0", "if (ammo > 0) { panic(\"QA fire error\") }\n    if (ammo <= 0"));
    tick(6);
    require(game.view(1).combat.self.fired == 30 && game.view(1).combat.self.ammo[1] == 70,
            "Runtime rollback dropped or duplicated a shot");
    room::writeAtomic(combat, combatSource);
    input.walk.combat.fire = false;
    game.command(1, input);
    std::vector<arena::Vec> shells;
    for (const auto& e : game.data().entities)
        if (e.get("classname") == "item_shells") shells.push_back(e.origin + arena::Vec{0, -.65f, 0});
    require(shells.size() >= 2, "Script check needs two shell pickups on the LibreQuake map");
    const int initial = game.view(1).combat.self.ammo[0];
    game.relocate(1, shells[0]); tick(1);
    require(game.view(1).combat.self.ammo[0] == initial + 10, "Default shell grant failed");
    const auto objects = run / "objects.das";
    room::writeAtomic(objects, replace(read(objects), "slot == 0 ? 10 : 5", "slot == 0 ? 17 : 5"));
    tick(6);
    game.relocate(1, shells[1]); tick(2);
    require(game.view(1).combat.self.ammo[0] == initial + 27, "Edited pickup did not grant exactly once");
    game.relocate(2, shells[1]); tick(1);
    require(game.view(2).combat.self.ammo[0] == peer.ammo[0], "Pickup was reissued to the second player");
    std::cout << "PASS live campaign: invalid import retained 5-tick fire rate, edited import switched to 2; "
                 "runtime rollback retained fire rate, HUD reloaded its import, shell grants 10 and 17, peer inventory and map generation preserved\n";
}

