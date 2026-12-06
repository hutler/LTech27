#include "room_host.h"
#include "client.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <fstream>
#include <iterator>
#include "wiHelper.h"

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
unsigned verifyPatrolCrossing(room::RoomHost& host,const room::RoomMap& map,bool checkReturn) {
    const auto& gate=map.first("Door");
    const auto& actor=map.first("PatrolNPC");
    const auto* npc=host.patrol();
    require(npc && npc->target==actor.route[0] && npc->mode==room::PatrolMode::WaitingForDoor,"NPC did not wait for door");
    const float waitingZ=npc->feet.z;
    unsigned release=0;
    bool crossed=false, reversed=false;
    for (unsigned i=0;i<620;++i) {
        const auto previous=host.pose().door;
        host.step(toward(host,gate.position,0));
        if (!release && npc->mode==room::PatrolMode::Walking) {
            release=host.doorStep();
            require(previous.x-gate.half.x >= npc->feet.x+0.30f-0.002f,"NPC moved before capsule fit");
            if (!checkReturn) return release;
        }
        if (!release) require(std::abs(npc->feet.z-waitingZ)<0.002f,"waiting NPC drifted");
        crossed |= release && npc->feet.z<gate.position.z-gate.half.z-0.30f;
        reversed |= crossed && npc->target==actor.route[1];
        if (reversed && npc->target==actor.route[0] && npc->feet.z>gate.position.z+1) {
            std::printf("PASS patrol resumed at door step %u; crossed and returned to rear waypoint\n",release);
            return release;
        }
    }
    throw std::runtime_error("Patrol failed to finish route through the open door");
}
}

void checkDoorSave(const room::RoomMap& map, const std::filesystem::path& path, bool load) {
    const auto door = map.first("Door").position;
    if (load) {
        const auto saved = room::readSave(path,map);
        room::RoomHost host(map,&saved);
        checkForty(host,map); // no simulation tick between creation and this broadphase check
        if (saved.patrol) {
            const auto* restored=host.patrol();
            const auto& n=*saved.patrol;
            require(restored && n.guid==restored->guid && n.target==restored->target && n.mode==restored->mode &&
                std::abs(n.yaw-restored->yaw)<0.0001f && DirectX::XMVector3NearEqual(DirectX::XMLoadFloat3(&n.feet),
                    DirectX::XMLoadFloat3(&restored->feet),DirectX::XMVectorReplicate(0.0001f)),
                "NPC pose, state or next waypoint changed on load");
        } else {
            const auto* npc=host.patrol();
            const auto& spawn=map.first("PatrolNPC");
            require(npc && npc->target==spawn.route[0] && std::abs(npc->feet.z-spawn.position.z)<0.0001f,
                "legacy save did not initialize new NPC at authored spawn");
        }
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
        if (saved.patrol) {
            const auto release=verifyPatrolCrossing(host,map,true);
            auto wider=map;
            for (auto& obj:wider.objects) if (obj.type=="Door") obj.half.x+=0.20f;
            room::RoomHost altered(wider,&saved);
            const auto delayed=verifyPatrolCrossing(altered,wider,false);
            require(delayed>=release+8,"wider panel did not delay capsule clearance");
            std::printf("PASS wider physical panel delayed release to step %u\n",delayed);
        }
        return;
    }
    room::RoomHost host(map);
    auto peer = host.join().id;
    for (unsigned i=0; i<300 && !host.doorInReach(); ++i) host.step(toward(host,door,1));
    require(host.doorInReach() && !host.openDoor(peer), "empty inventory opened the door or door unreachable");
    for (int i=0; i<250; ++i) host.step(toward(host,door,0));
    require(!host.doorActivated() && host.doorStep()==0 && host.rayHitsDoor(door.x), "door opened on a timer");
    require(host.patrol() && host.patrol()->mode==room::PatrolMode::WaitingForDoor &&
        host.patrol()->feet.z>door.z+0.46f,"patrol crossed closed panel");
    auto item = map.first("PickupItem").position;
    for (unsigned i=0; i<240 && !host.focus(); ++i) host.step(toward(host,item,1));
    require(host.use(peer,{1,host.focus()}).toRequester.status==pickup::PickupStatus::Collected, "failed to get battery");
    require(!host.openDoor(peer), "opened without aiming at door");
    for (unsigned i=0; i<240 && !host.doorInReach(); ++i) host.step(toward(host,door,1));
    require(!host.openDoor(peer+99) && host.openDoor(peer), "door authorization failed");
    for (unsigned i=0; i<room::doorCheckpointTick; ++i) host.step(toward(host,door,0));
    require(!host.openDoor(peer), "repeated E restarted opening");
    checkForty(host,map);
    require(!host.rayHitsDoor(door.x) && host.patrol()->mode==room::PatrolMode::WaitingForDoor,
        "40% opening should clear a center ray but still block the patrol capsule");
    room::writeSave(host.captureSave(),path);
    std::puts("PASS wrote authorized door at 48/120, x=0.96");
}

void checkMovingDoorReload(const room::RoomMap& map, const std::filesystem::path& scratch) {
    namespace fs = std::filesystem;
    fs::create_directories(scratch);
    const auto bin = fs::u8path(wi::helper::GetExecutablePath()).parent_path();
    const auto script = scratch / "objects.das";
    fs::copy_file(bin / "scripts/objects.das", script, fs::copy_options::overwrite_existing);
    fs::create_directories(scratch/"classes");
    fs::copy_file(bin/"scripts/gameplay/classes/sliding_door.das",scratch/"classes/sliding_door.das",fs::copy_options::overwrite_existing);
    room::RoomHost host(map, nullptr, script);
    const auto peer = host.join().id;
    const auto item = map.first("PickupItem").position;
    const auto& door = map.first("Door");
    for (unsigned i = 0; i < 300 && !host.focus(); ++i) host.step(toward(host, item, 1));
    const auto id = host.focus();
    require(id && host.use(peer, {1, id}).toObservers.has_value(), "pickup did not commit");
    for (unsigned i = 0; i < 300 && !host.doorInReach(); ++i) host.step(toward(host, door.position, 1));
    while (host.ticks() % 6) host.step(toward(host, door.position, 0));
    require(host.openDoor(peer), "could not start moving the door");
    for (unsigned i = 0; i < room::doorCheckpointTick; ++i) host.step(toward(host, door.position, 0));
    checkForty(host, map);

    const auto classFile=scratch/"classes/sliding_door.das";
    std::ifstream input(classFile, std::ios::binary);
    std::string source(std::istreambuf_iterator<char>{input}, {});
    input.close();
    const std::string speed = "let speed_scale = 1.0";
    const auto at = source.find(speed);
    require(at != std::string::npos, "missing default door speed");
    source.replace(at, speed.size(), "let speed_scale = 2.5");
    room::writeAtomic(classFile, source);
    host.step(toward(host, door.position, 0)); // first live tick after the file edit
    require(host.doorStep() == 50.5f, "reload reset or stalled the moving door");
    const auto verify = [&](room::RoomHost& world) {
        const float x = door.position.x + door.travel * 50.5f / room::doorTravelTicks;
        require(std::abs(world.pose().door.x - x) < .0002f, "fractional door transform lost");
        for (float side : {-1.f, 1.f}) {
            require(world.rayHitsDoor(x + side * (door.half.x - .04f)) &&
                    !world.rayHitsDoor(x + side * (door.half.x + .04f)), "fractional collision lost");
        }
        require(world.inventory(1).count(pickup::ItemKind::Battery) == 1 && world.snapshot().items.empty(),
                "script reload changed the inventory or resurrected the pickup");
    };
    verify(host);
    const auto save = scratch / "moving.json";
    room::writeSave(host.captureSave(), save);
    const auto restored = room::readSave(save, map);
    room::RoomHost loaded(map, &restored, script);
    verify(loaded);
    std::puts("PASS moving reload: 47 -> 48 -> 50.5 on consecutive ticks, four edge rays, fractional save restored");
}
