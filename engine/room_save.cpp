#include "room_save.h"
#include "world.hpp"
#include "json.hpp"
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace room {
using json = nlohmann::json;
using namespace DirectX;
namespace {
json vec(XMFLOAT3 v) { return {v.x,v.y,v.z}; }
json quat(XMFLOAT4 q) { return {q.x,q.y,q.z,q.w}; }
template<size_t N> std::array<float,N> numbers(const json& j) {
    if (!j.is_array() || j.size() != N) throw std::runtime_error("Invalid vector in save");
    auto a = j.get<std::array<float,N>>();
    for (float v : a) if (!std::isfinite(v)) throw std::runtime_error("Non-finite save coordinate");
    return a;
}
XMFLOAT3 xyz(const json& j) { const auto a = numbers<3>(j); return {a[0],a[1],a[2]}; }
uint64_t integer(const json& j, uint64_t limit) {
    if (!j.is_number_unsigned() || j.get<uint64_t>() > limit) throw std::runtime_error("Invalid save counter");
    return j.get<uint64_t>();
}
}

void writeSave(const RoomSave& s, const std::filesystem::path& path) {
    json doc = {
        {"format","ltech.room.save"}, {"version",2}, {"map","test-room"}, {"tick",s.tick},
        {"door",{{"guid",s.doorGuid},{"activated",s.doorActivated},{"step",static_cast<unsigned>(s.doorStep)}}},
        {"crate",{{"guid",s.boxGuid},{"position",vec(s.box)},{"rotation",quat(s.boxRotation)},{"velocity",vec(s.boxVelocity)}}},
        {"player",{{"eye",vec(s.eye)},{"aim",vec(s.aim)},{"velocity",vec(s.playerVelocity)}}},
        {"inventory",{{"battery",s.inventory.count(pickup::ItemKind::Battery)},{"keycard",s.inventory.count(pickup::ItemKind::Keycard)},
                      {"revision",s.inventory.revision}}},
        {"worldRevision",s.worldRevision}, {"availablePickups",s.available}
    };
    if (!s.gameplay.empty()) doc["gameplay"] = json::parse(s.gameplay);
    const float fraction = s.doorStep - std::floor(s.doorStep);
    if (fraction) doc["door"]["fraction"] = fraction;
    doc["patrol"]=nullptr;
    if (s.patrol) {
        const auto& npc=*s.patrol;
        doc["patrol"]={{"guid",npc.guid},{"target",npc.target},{"feet",vec(npc.feet)},{"yaw",npc.yaw},
            {"mode",npc.mode==PatrolMode::Walking ? "Walking" : "WaitingForDoor"},{"velocity",vec(s.patrolVelocity)}};
    }
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
    writeAtomic(path, doc.dump(2) + "\n");
}

RoomSave readSave(const std::filesystem::path& path, const RoomMap& map) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("Cannot open save: " + path.u8string());
    const json j = json::parse(file);
    if (j.at("format") != "ltech.room.save" || (j.at("version") != 1 && j.at("version") != 2) || j.at("map") != "test-room")
        throw std::runtime_error("Unsupported save or map");
    RoomSave s;
    if (j.contains("gameplay")) s.gameplay=j.at("gameplay").dump();
    if (j.at("version")==2) {
        const auto& obj=j.at("patrol");
        const auto it=std::find_if(map.objects.begin(),map.objects.end(),[](const Placement& p){return p.type=="PatrolNPC";});
        if (obj.is_null() != (it==map.objects.end())) throw std::runtime_error("Patrol does not match map");
        if (!obj.is_null()) {
            PatrolView npc;
            npc.guid=obj.at("guid"); npc.target=obj.at("target"); npc.feet=xyz(obj.at("feet"));
            npc.yaw=obj.at("yaw").get<float>();
            if (npc.guid!=it->guid || (npc.target!=it->route[0] && npc.target!=it->route[1]) || !std::isfinite(npc.yaw))
                throw std::runtime_error("Invalid patrol identity, target or orientation");
            if (obj.at("mode")=="Walking") npc.mode=PatrolMode::Walking;
            else if (obj.at("mode")=="WaitingForDoor") npc.mode=PatrolMode::WaitingForDoor;
            else throw std::runtime_error("Invalid patrol mode");
            s.patrol=std::move(npc);
            s.patrolVelocity=xyz(obj.at("velocity"));
        }
    }
    s.tick = unsigned(integer(j.at("tick"), std::numeric_limits<unsigned>::max()-1));
    if (s.tick == 0) throw std::runtime_error("Save predates the first room tick");
    const auto& d = j.at("door"); const auto& b = j.at("crate"); const auto& p = j.at("player");
    s.doorGuid = d.at("guid"); s.boxGuid = b.at("guid");
    if (s.doorGuid != map.first("Door").guid || s.boxGuid != map.first("DynamicBox").guid)
        throw std::runtime_error("Door or crate GUID does not match map");
    s.doorStep = static_cast<float>(integer(d.at("step"), doorTravelTicks));
    const auto fraction = d.value("fraction", 0.f);
    if (!std::isfinite(fraction) || fraction < 0 || fraction >= 1 || s.doorStep + fraction > doorTravelTicks)
        throw std::runtime_error("Invalid fractional door position in save");
    s.doorStep += fraction;
    s.doorActivated = d.at("activated").get<bool>();
    if (!s.doorActivated && s.doorStep) throw std::runtime_error("Invalid closed door phase");
    s.eye = xyz(p.at("eye")); s.aim = xyz(p.at("aim")); s.playerVelocity = xyz(p.at("velocity"));
    s.box = xyz(b.at("position")); s.boxVelocity = xyz(b.at("velocity"));
    const auto q = numbers<4>(b.at("rotation"));
    s.boxRotation = {q[0],q[1],q[2],q[3]};
    if (std::abs(XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&s.aim))) - 1) > 0.0001f ||
        std::abs(XMVectorGetX(XMVector4LengthSq(XMLoadFloat4(&s.boxRotation))) - 1) > 0.0001f)
        throw std::runtime_error("Invalid saved orientation");
    const auto& inv = j.at("inventory");
    s.inventory.stacks = {unsigned(integer(inv.at("battery"),pickup::Inventory::stackLimit)),
                          unsigned(integer(inv.at("keycard"),pickup::Inventory::stackLimit))};
    s.inventory.revision = integer(inv.at("revision"), UINT64_MAX-1);
    s.worldRevision = integer(j.at("worldRevision"), UINT64_MAX-1);
    const auto& pickups = j.at("availablePickups");
    if (!pickups.is_object()) throw std::runtime_error("Expected GUID-indexed pickups");
    for (const auto& obj : map.objects) if (obj.type == "PickupItem")
        s.available.emplace(obj.guid, pickups.at(obj.guid).get<bool>());
    if (pickups.size() != s.available.size()) throw std::runtime_error("Pickup GUIDs do not match map");
    return s;
}
}
