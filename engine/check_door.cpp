#include "room_host.h"
#include "client.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
room::WalkInput toward(const room::RoomHost& host, DirectX::XMFLOAT3 point, float forward) {
    auto eye = host.eye();
    float x = point.x-eye.x, z = point.z-eye.z;
    return {forward,0,std::atan2(x,z),std::atan2(point.y-eye.y,std::hypot(x,z))};
}
void checkForty(room::RoomHost& host, const room::RoomMap& map) {
    const auto& d = map.first("Door");
    const float x = d.position.x + d.travel * 0.4f;
    require(host.doorStep() == room::doorCheckpointTick && host.doorActivated(), "wrong opening phase");
    require(std::abs(host.pose().door.x-x) < 0.0001f, "wrong door body position");
    for (float side : {-1.f,1.f}) {
        require(host.rayHitsDoor(x + side*(d.half.x-0.04f)), "ray missed the inside edge of the door");
        require(!host.rayHitsDoor(x + side*(d.half.x+0.04f)), "ray hit outside the expected door bounds");
    }
}
}

void checkDoorSave(const room::RoomMap& map, const std::filesystem::path& path, bool load) {
    const auto door = map.first("Door").position;
    if (load) {
        const auto saved = room::readSave(path,map);
        room::RoomHost host(map,&saved);
        checkForty(host,map); // no simulation tick between creation and this broadphase check
        const auto joined = host.join();
        pickup::Client client(joined.initial);
        require(client.hudCount(pickup::ItemKind::Battery) == 1 && client.sounds().empty(), "bad initial inventory or historical FX");
        const auto id = host.pickups().front().id;
        require(!client.visible(id) && host.use(joined.id,{1,id}).toRequester.status == pickup::PickupStatus::Unavailable,
                "collected battery reappeared");
        host.step(toward(host,door,0));
        require(host.doorStep() == room::doorCheckpointTick+1 &&
                std::abs(host.pose().door.x - (door.x + map.first("Door").travel*49/120)) < 0.0001f,
                "opening did not resume on the next tick");
        std::puts("PASS fresh process: 48/120, x=0.96, four edge rays, batteries=1, pickup absent, no FX; next step=49");
        return;
    }
    room::RoomHost host(map);
    auto peer = host.join().id;
    for (unsigned i=0; i<300 && !host.doorInReach(); ++i) host.step(toward(host,door,1));
    require(host.doorInReach() && !host.openDoor(peer), "empty inventory opened the door or door unreachable");
    for (int i=0; i<250; ++i) host.step(toward(host,door,0));
    require(!host.doorActivated() && host.doorStep()==0 && host.rayHitsDoor(door.x), "door opened on a timer");
    auto item = map.first("PickupItem").position;
    for (unsigned i=0; i<240 && !host.focus(); ++i) host.step(toward(host,item,1));
    require(host.use(peer,{1,host.focus()}).toRequester.status==pickup::PickupStatus::Collected, "failed to get battery");
    require(!host.openDoor(peer), "opened without aiming at door");
    for (unsigned i=0; i<240 && !host.doorInReach(); ++i) host.step(toward(host,door,1));
    require(!host.openDoor(peer+99) && host.openDoor(peer), "door authorization failed");
    for (unsigned i=0; i<room::doorCheckpointTick; ++i) host.step(toward(host,door,0));
    require(!host.openDoor(peer), "repeated E restarted opening");
    checkForty(host,map);
    room::writeSave(host.captureSave(),path);
    std::puts("PASS wrote authorized door at 48/120, x=0.96");
}
