#include "room_physics.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
template<class Fn>
void expectError(Fn action, const std::string& object, const std::string& detail) {
    try { action(); } catch (const std::exception& e) {
        const std::string msg = e.what();
        if (msg.find(object) != msg.npos && msg.find(detail) != msg.npos) return;
        throw;
    }
    throw std::runtime_error("Expected validation error for " + object);
}

void compareExports(const room::RoomMap& before, const room::RoomMap& after) {
    using namespace DirectX;
    std::map<std::string, const room::Placement*> ids;
    for (const auto& p : after.objects) ids.emplace(p.guid, &p);
    if (ids.size() != before.objects.size()) throw std::runtime_error("Placement count changed");
    const auto epsilon = XMVectorReplicate(0.00001f);
    for (const auto& p : before.objects) {
        auto it = ids.find(p.guid);
        if (it == ids.end()) throw std::runtime_error(p.name + ": GUID lost");
        const auto& other = *it->second;
        const auto q = XMLoadFloat4(&p.rotation), r = XMLoadFloat4(&other.rotation);
        if (p.type != other.type || p.name != other.name || p.definition != other.definition ||
            p.shape != other.shape || p.travel != other.travel || p.route != other.route ||
            !XMVector3NearEqual(XMLoadFloat3(&p.position), XMLoadFloat3(&other.position), epsilon) ||
            !XMVector3NearEqual(XMLoadFloat3(&p.half), XMLoadFloat3(&other.half), epsilon) ||
            !(XMVector4NearEqual(q, r, epsilon) || XMVector4NearEqual(q, XMVectorNegate(r), epsilon)))
            throw std::runtime_error(p.name + ": placement changed after editor save");
    }
    std::printf("PASS: %zu GUIDs and definitions match exactly; world poses and boxes within 1e-5\n", ids.size());
}
}

int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) return 2;
    try {
        auto map = room::readManifest(argv[1]);
        if (argc == 3) { compareExports(map, room::readManifest(argv[2])); return 0; }
        const auto& item = map.first("PickupItem");
        const auto& p = item.position;
        room::PhysicsRoom world(map);
        if (std::abs(p.x - 1.55f) > 0.0001f || std::abs(p.y - 0.42f) > 0.0001f ||
            std::abs(p.z + 1.0f) > 0.0001f || world.pickupAt({p.x + 0.25f,p.y,p.z}) != item.guid ||
            !world.pickupAt({p.x,p.y,p.z + 0.25f}).empty())
            throw std::runtime_error("Unexpected world pose or orientation of the child pickup volume");

        auto duplicate = item;
        duplicate.name = "Cloned battery";
        map.objects.push_back(duplicate);
        expectError([&] { map.validate(); }, "Cloned battery", "Battery pickup");
        map.objects.pop_back();
        auto badRoute=map;
        for (auto& obj:badRoute.objects) if (obj.type=="PatrolNPC") obj.route[0]=item.guid;
        expectError([&] { badRoute.validate(); },map.first("PatrolNPC").name,"missing patrol waypoint");
        for (auto& obj : map.objects) if (obj.type == "PickupItem") obj.definition = "missing.v9";
        expectError([&] { map.validate(); }, "Battery pickup", "missing.v9");

        wi::scene::Scene broken;
        const auto id = wi::ecs::CreateEntity();
        broken.names.Create(id).name = "Gate with missing mesh";
        broken.transforms.Create(id);
        auto& meta = broken.metadatas.Create(id);
        meta.string_values.set("game.type", "Door");
        meta.string_values.set("game.guid", duplicate.guid);
        meta.string_values.set("game.collider", "box");
        broken.objects.Create(id);
        expectError([&] { room::inspectScene(broken); }, "Gate with missing mesh", "mesh reference");
        std::puts("PASS: parent transform, oriented trigger, duplicate GUID, missing definition and broken mesh");
        return 0;
    } catch (const std::exception& e) { std::fprintf(stderr, "%s\n", e.what()); return 1; }
}
