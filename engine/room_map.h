#pragma once
#include "wiScene.h"
#include <filesystem>
#include <array>
#include <map>
#include <string>
#include <vector>

namespace room {
struct Placement {
    std::string guid, name, type, shape, definition;
    DirectX::XMFLOAT3 position{}, half{};
    DirectX::XMFLOAT4 rotation{0, 0, 0, 1};
    float travel = 0;
    std::array<std::string,2> route{};
};

struct RoomMap {
    std::vector<Placement> objects;
    const Placement& first(const std::string& type) const;
    void validate() const;
};

struct SceneMap {
    RoomMap map;
    std::map<std::string, wi::ecs::Entity> entities;
};

SceneMap inspectScene(const wi::scene::Scene& scene);
void readScene(wi::scene::Scene& scene, const std::filesystem::path& path);
RoomMap readManifest(const std::filesystem::path& path);
void writeManifest(const RoomMap& map, const std::filesystem::path& path);
void writeAtomic(const std::filesystem::path& path, const std::string& data);
}
