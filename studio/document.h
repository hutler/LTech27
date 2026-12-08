#pragma once
#include "json.hpp"
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <array>

namespace studio {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Point3 = std::array<double,3>;
struct PrefabTransform {
    Point3 position{};
    std::array<double,4> rotation{0,0,0,1}; // Unit quaternion (x, y, z, w).
    Point3 scale{1,1,1};
    static PrefabTransform read(const Json& record);
};

struct Level {
    std::string id, name;
    Json records;
    fs::path file;
    std::string original;
    Json savedRecords;
};

struct Map {
    fs::path file;
    Json manifest;
    std::vector<Level> levels;
    std::string activeLevel,selectedObject; // Session state, separate from the startup sublevel.
    std::string placePrefab(const std::string& asset,const std::string& label,const std::array<double,3>& position);
    bool movePrefab(const std::string& id,const std::array<double,3>& position);
    bool transformPrefab(const std::string& id,const PrefabTransform& transform);
    bool canUndo() const { return cursor!=0; }
    bool canRedo() const { return cursor<history.size(); }
    bool undo();
    bool redo();
    bool dirty() const;
    std::string name() const;
    void setName(const std::string& name);
    void save();
private:
    struct ObjectEdit {std::string level,id; Json before,after;};
    std::vector<ObjectEdit> history;
    size_t cursor=0;
    void edit(Level& level,const std::string& id,Json before,Json after);
    bool replay(bool forward);
    std::string original;
    Json saved;
    friend Map readMap(const fs::path&);
};

std::string newId();
bool validAssetId(std::string_view id);
fs::path createProject(const fs::path& file);
fs::path openProject(const fs::path& file);
Map createMap(const fs::path& project, const fs::path& file);
Map openMap(const fs::path& project, const fs::path& file);
void writeFile(const fs::path& file, const std::string& bytes, bool replace);
std::string readFile(const fs::path& file);
}
