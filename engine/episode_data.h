#pragma once
#include "arena/world.h"
#include <cstdint>
#include <filesystem>
#include <string>
#include <map>
#include <utility>
#include <vector>

namespace episode {
class Pak {
  public:
    explicit Pak(const std::filesystem::path&);
    std::vector<uint8_t> read(std::string name) const;
    bool contains(const std::string& name) const { return entries_.count(name) != 0; }

  private:
    std::vector<uint8_t> bytes_;
    std::map<std::string, std::pair<size_t, size_t>> entries_;
};
struct Entity {
    std::map<std::string, std::string> fields;
    std::string get(const std::string& key) const;
    arena::Vec origin;
    int brush = -1;
    float number(const std::string& key, float fallback = 0) const;
};
enum class Surface : uint8_t { Default, Metal, Stone, Wood, Water, Slime };
struct Brush {
    arena::Vec mins, maxs;
    std::vector<arena::Vec> triangles;
    std::vector<Surface> materials;
    // Match a Jolt support point in brush-local space, independent of cooked Jolt subshape ordering.
    bool surfaceAt(arena::Vec local, float& tolerance, Surface& surface) const;
    Surface impactSurface(arena::Vec local, arena::Vec normal) const;
};
struct LiquidBoundary { Surface surface; arena::Vec point, normal; };
struct Data {
    struct Node {
        int plane, front, back;
    };
    struct Plane {
        arena::Vec normal;
        float distance;
    };
    std::string name;
    std::vector<Entity> entities;
    std::vector<Brush> brushes;
    std::vector<Node> nodes;
    std::vector<Plane> planes;
    std::vector<int> contentsByLeaf;
    int root = 0;
    int contents(arena::Vec point) const;
    std::vector<LiquidBoundary> liquidBoundaries(arena::Vec from, arena::Vec to) const;
};
bool isLevel(const std::string& name);
Data loadLevel(const Pak&, const std::string& name);
void writeLevel(const Data&, const std::filesystem::path&);
Data readLevel(const std::filesystem::path& content, const std::string& name);
} // namespace episode
