#include "episode_data.h"
#include <iostream>
int main(int argc, char** argv) {
    const bool libre = argc == 4 && std::string(argv[3]) == "--librequake";
    if (argc != 3 && !libre) {
        std::cerr << "quake_cook <pak> <content-directory> [--librequake]\n";
        return 2;
    }
    try {
        episode::Pak pak(argv[1]);
        auto root = std::filesystem::path(argv[2]);
        std::filesystem::create_directories(root / "server");
        for (int i = libre ? 1 : 0; i <= (libre ? 1 : 8); ++i) {
            auto n = i ? "e1m" + std::to_string(i) : std::string("start");
            auto d = episode::loadLevel(pak, n);
            if (libre) {
                d.entities.front().fields["ltech_source_map"] = "lq_e0m1";
                d.entities.front().fields["ltech_demo_exit"] = "lq_e0m2";
            }
            episode::writeLevel(d, root / "server" / (n + ".lvl"));
            auto result = episode::readLevel(root, n);
            size_t spawns = 0, exits = 0;
            for (auto& e : result.entities) {
                spawns += e.get("classname") == "info_player_start";
                exits += e.get("classname") == "trigger_changelevel";
            }
            if (!spawns || !exits || result.brushes.front().triangles.empty())
                throw std::runtime_error("Incomplete level: " + n);
            std::cout << n << " entities=" << result.entities.size()
                      << " worldTriangles=" << result.brushes.front().triangles.size() / 3
                      << " exits=" << exits << "\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
