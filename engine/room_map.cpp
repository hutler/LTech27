#include "room_map.h"
#include "json.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <string_view>
#include <stdexcept>
#include <windows.h>

namespace room {
using json = nlohmann::json;
using namespace DirectX;

const Placement& RoomMap::first(const std::string& type) const {
    for (const auto& p : objects) if (p.type == type) return p;
    throw std::runtime_error("Missing placement of type " + type);
}

static bool canonicalGuid(const std::string& id) {
    if (id.size() != 36 || id == "00000000-0000-0000-0000-000000000000") return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (id[i] != '-') return false;
        } else if (std::string_view("0123456789abcdef").find(id[i]) == std::string_view::npos) return false;
    }
    return true;
}

void RoomMap::validate() const {
    std::map<std::string, std::string> ids;
    std::map<std::string, int> counts;
    for (const auto& p : objects) {
        auto fail = [&](const std::string& why) { throw std::runtime_error(p.name + " [" + p.guid + "]: " + why); };
        if (!canonicalGuid(p.guid)) fail("missing or invalid game.guid");
        auto [it, inserted] = ids.emplace(p.guid, p.name);
        if (!inserted) fail("duplicate GUID also used by " + it->second);
        ++counts[p.type];
        if (p.type != "SpawnPoint" && p.type != "PickupItem" && p.type != "Door" &&
            p.type != "StaticBox" && p.type != "DynamicBox" && p.type != "PatrolNPC" &&
            p.type != "PatrolPoint" && p.type!="EnemySpawn") fail("unknown game.type " + p.type);
        const auto shape = p.type == "SpawnPoint" || p.type == "PatrolPoint" || p.type=="EnemySpawn" ? "none" :
            p.type == "PatrolNPC" ? "character_capsule" : p.type == "PickupItem" ? "trigger_box" : "box";
        if (p.shape != shape) fail("invalid collision shape " + p.shape);
        if (p.type == "PickupItem" && p.definition != "battery.v1") fail("unknown pickup definition " + p.definition);
        if (p.type=="EnemySpawn" && p.definition!="grunt" && p.definition!="ogre" && p.definition!="shambler")
            fail("unknown enemy definition "+p.definition);
        if (p.type == "Door" && (!std::isfinite(p.travel) || p.travel <= 0)) fail("invalid door travel");
        if (!std::isfinite(p.position.x) || !std::isfinite(p.position.y) || !std::isfinite(p.position.z))
            fail("non-finite position");
        const float q = XMVectorGetX(XMVector4LengthSq(XMLoadFloat4(&p.rotation)));
        if (!std::isfinite(q) || std::abs(q - 1) > 0.0001f) fail("invalid rotation quaternion");
        if ((p.shape == "box" || p.shape == "trigger_box") && (!std::isfinite(p.half.x) || !std::isfinite(p.half.y) ||
            !std::isfinite(p.half.z) || p.half.x <= 0 || p.half.y <= 0 || p.half.z <= 0))
            fail("invalid box half extents");
    }
    for (const auto* type : {"SpawnPoint", "Door", "DynamicBox"})
        if (counts[type] != 1) throw std::runtime_error(std::string("Test room expects one ") + type);
    first("PickupItem");
    first("StaticBox");
    if (counts["PatrolNPC"] > 1) throw std::runtime_error("Test room supports one PatrolNPC");
    if (counts["PatrolNPC"]) {
        const auto& npc = first("PatrolNPC");
        if (npc.route[0] == npc.route[1]) throw std::runtime_error(npc.name + ": duplicate patrol waypoint");
        for (const auto& guid : npc.route) {
            if (std::none_of(objects.begin(), objects.end(), [&](const Placement& p) {
                return p.type == "PatrolPoint" && p.guid == guid;
            })) throw std::runtime_error(npc.name + ": missing patrol waypoint " + guid);
        }
    }
}

void readScene(wi::scene::Scene& scene, const std::filesystem::path& path) {
    wi::Archive archive(path.u8string(), true, false);
    if (!archive.IsOpen()) throw std::runtime_error("Cannot open scene: " + path.u8string());
    scene.Serialize(archive);
}

SceneMap inspectScene(const wi::scene::Scene& scene) {
    SceneMap result;
    for (size_t i = 0; i < scene.metadatas.GetCount(); ++i) {
        const auto id = scene.metadatas.GetEntity(i);
        const auto& meta = scene.metadatas[i];
        using Preset = wi::scene::MetadataComponent::Preset;
        if (!meta.string_values.has("game.type") && !meta.string_values.has("game.guid") &&
            meta.preset != Preset::Player && meta.preset != Preset::Pickup) continue;
        Placement p;
        const auto* name = scene.names.GetComponent(id);
        p.name = name ? name->name : "<unnamed>";
        p.guid = meta.string_values.get("game.guid");
        p.type = meta.string_values.get("game.type");
        p.shape = meta.string_values.get("game.collider");
        p.definition = meta.string_values.get("game.definition");
        p.travel = meta.float_values.get("game.travel");
        if (p.type == "PatrolNPC")
            p.route = {meta.string_values.get("game.route0"), meta.string_values.get("game.route1")};
        auto fail = [&](const char* why) { throw std::runtime_error(p.name + ": " + why); };
        if (!canonicalGuid(p.guid)) fail("missing or invalid game.guid");
        if (!scene.transforms.Contains(id)) fail("missing transform");
        std::set<wi::ecs::Entity> ancestors{id};
        for (auto entity = id; const auto* h = scene.hierarchy.GetComponent(entity);) {
            entity = h->parentID;
            if (!ancestors.insert(entity).second || !scene.transforms.Contains(entity)) fail("invalid parent reference");
        }
        const XMMATRIX world = scene.ComputeEntityMatrixRecursive(id);
        XMVECTOR scale, rotation, pos;
        if (!XMMatrixDecompose(&scale, &rotation, &pos, world) || XMVectorGetX(scale) <= 0 ||
            XMVectorGetY(scale) <= 0 || XMVectorGetZ(scale) <= 0)
            fail("invalid or mirrored world transform");
        const XMMATRIX composed = XMMatrixAffineTransformation(scale, XMVectorZero(), rotation, pos);
        for (unsigned r = 0; r < 3; ++r)
            if (!XMVector3NearEqual(world.r[r], composed.r[r], XMVectorReplicate(0.0001f))) fail("sheared box");
        XMStoreFloat3(&p.position, pos);
        XMStoreFloat4(&p.rotation, rotation);
        if (p.shape == "box" || p.shape == "trigger_box") {
            XMStoreFloat3(&p.half, scale); // map convention: the local box spans [-1,1]
            const auto* object = scene.objects.GetComponent(id);
            if (!object || !scene.meshes.Contains(object->meshID)) fail("broken visual mesh reference");
            for (const auto& subset : scene.meshes.GetComponent(object->meshID)->subsets)
                if (!scene.materials.Contains(subset.materialID)) fail("broken material reference");
        }
        result.entities.emplace(p.guid, id);
        result.map.objects.push_back(std::move(p));
    }
    result.map.validate();
    std::sort(result.map.objects.begin(), result.map.objects.end(),
        [](const auto& a, const auto& b) { return a.guid < b.guid; });
    return result;
}

static XMFLOAT3 vec3(const json& j) {
    const auto a = j.get<std::vector<float>>();
    if (a.size() != 3) throw std::runtime_error("expected a three-component vector");
    return {a[0], a[1], a[2]};
}

RoomMap readManifest(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Cannot open server map: " + path.u8string());
    const json doc = json::parse(input);
    if (doc.at("format") != "ltech.room" || doc.at("version") != 1 || !doc.at("objects").is_array())
        throw std::runtime_error("Unsupported server map format");
    RoomMap map;
    for (const auto& j : doc.at("objects")) {
        Placement p;
        p.name = j.at("name");
        try {
            p.guid = j.at("guid"); p.type = j.at("type");
            p.position = vec3(j.at("position"));
            const auto q = j.at("rotation").get<std::vector<float>>();
            if (q.size() != 4) throw std::runtime_error("expected a quaternion");
            p.rotation = {q[0], q[1], q[2], q[3]};
            const auto& collision = j.at("collision");
            p.shape = collision.at("shape");
            if (p.shape == "box" || p.shape == "trigger_box") p.half = vec3(collision.at("halfExtents"));
            if (p.type == "PatrolNPC") {
                const auto& route = j.at("route");
                if (!route.is_array() || route.size()!=2) throw std::runtime_error("expected two patrol waypoints");
                p.route = route.get<std::array<std::string,2>>();
            }
            if (p.type == "PickupItem" || p.type=="EnemySpawn") p.definition = j.at("definition");
            if (p.type == "Door") p.travel = j.at("travelX");
        } catch (const std::exception& e) { throw std::runtime_error(p.name + ": " + e.what()); }
        map.objects.push_back(std::move(p));
    }
    map.validate();
    return map;
}

void writeManifest(const RoomMap& map, const std::filesystem::path& path) {
    map.validate();
    json doc = {{"format","ltech.room"},{"version",1},{"objects",json::array()}};
    for (const auto& p : map.objects) {
        json j = {{"guid",p.guid},{"name",p.name},{"type",p.type},
            {"position",{p.position.x,p.position.y,p.position.z}},
            {"rotation",{p.rotation.x,p.rotation.y,p.rotation.z,p.rotation.w}},
            {"collision",{{"shape",p.shape}}}};
        if (p.shape == "box" || p.shape == "trigger_box") j["collision"]["halfExtents"] = {p.half.x,p.half.y,p.half.z};
        if (p.type == "PatrolNPC") j["route"] = p.route;
        if (p.type == "PickupItem" || p.type=="EnemySpawn") j["definition"] = p.definition;
        if (p.type == "Door") j["travelX"] = p.travel;
        doc["objects"].push_back(std::move(j));
    }
    writeAtomic(path, doc.dump(2) + "\n");
}

void writeAtomic(const std::filesystem::path& path, const std::string& data) {
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetCurrentThreadId()) + L".tmp";
    try {
        std::ofstream out(temp, std::ios::binary);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << data;
        out.close();
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace file: " + path.u8string());
    } catch (...) { std::error_code ec; std::filesystem::remove(temp, ec); throw; }
}
}
