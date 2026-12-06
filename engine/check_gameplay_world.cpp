#include "gameplay_world.h"
#include "room_host.h"
#include "json.hpp"
#include <fstream>

namespace fs=std::filesystem;
using Json=nlohmann::json;

namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
std::string read(const fs::path& p) {
    std::ifstream in(p,std::ios::binary);
    if (!in) throw std::runtime_error("Cannot read "+p.u8string());
    return {std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>()};
}
DirectX::XMFLOAT3 look(DirectX::XMFLOAT3 eye,gameplay::Position at,float lift=0) {
    using namespace DirectX;
    XMFLOAT3 dir;
    XMStoreFloat3(&dir,XMVector3Normalize(XMVectorSet(at[0]-eye.x,at[1]+lift-eye.y,at[2]-eye.z,0)));
    return dir;
}
}

void checkGameplayWorld(const room::RoomMap& map,const fs::path& scratch) {
    const auto bin=script::binaryDirectory();
    const auto layout=bin/"maps/test-room.gameplay.json";
    const auto scripts=scratch/"scripts";
    fs::create_directories(scripts);
    fs::copy(bin/"scripts/gameplay",scripts,fs::copy_options::recursive|fs::copy_options::overwrite_existing);
    const auto shotgun=scripts/"classes/shotgun.das";
    room::PhysicsRoom physics(map);
    gameplay::World world(physics,layout,{},scripts);
    physics.step(0);
    const auto initial=world.view(1);
    auto item=initial.placements.at(0), ogre=initial.placements.at(1);
    const auto eye=map.first("SpawnPoint").position;
    const auto grab=look(eye,item.origin), aim=look(eye,ogre.origin,1.15f);
    require(!world.use(1,item.guid,eye,aim),"Use without focus granted weapon");
    require(world.use(1,item.guid,eye,grab),"First use rejected");
    require(!world.use(2,item.guid,eye,grab) && !world.use(1,item.guid,eye,grab),"Repeated use granted weapon");
    world.fire(2,1,eye,aim);
    require(!world.view(2).shot[0],"Unarmed client fired");
    world.fire(1,2,eye,aim);
    world.fire(1,3,eye,aim);
    auto frame=world.view(1);
    require(frame.shot[0]==1 && frame.rounds==7 && frame.placements[1].hp==33,"Hit or cooldown failed");

    auto source=read(shotgun);
    source.replace(source.find("damage=8"),8,"damage=1");
    room::writeAtomic(shotgun,source);
    world.poll();
    require(world.view(1).rounds==7 && world.view(1).placements[1].hp==33,"Reload reset world state");
    world.fire(1,34,eye,aim);
    frame=world.view(1);
    require(frame.shot[3]==9 && frame.placements[1].hp==24,"New damage did not take effect");
    const auto pickup=scripts/"classes/shotgun_pickup.das";
    auto originalPickup=read(pickup);
    auto incompatible=originalPickup;
    incompatible.replace(incompatible.find("radius=0.46"),11,"radius=0.77");
    const auto priorState=world.save();
    room::writeAtomic(pickup,incompatible);
    world.poll();
    require(world.save()==priorState,"Incompatible collider replaced the live world");
    world.fire(1,66,eye,aim);
    frame=world.view(1);
    require(frame.placements[1].hp==15 && frame.rounds==5 && frame.shot[0]==3,"Failed migration damaged live world");
    room::writeAtomic(pickup,originalPickup);
    world.poll();

    auto reordered=Json::parse(read(layout));
    std::swap(reordered["entities"][0],reordered["entities"][1]);
    auto otherLayout=scratch/"second-layout.json";
    room::writeAtomic(otherLayout,reordered.dump());
    room::PhysicsRoom secondPhysics(map);
    gameplay::World fresh(secondPhysics,otherLayout,{},scripts);
    require(fresh.view(1).equipped.empty() && fresh.view(1).placements[0].hp==105,"World instances share state");
    const auto savePath=scratch/"gameplay-room.save.json";
    room::RoomHost host(map);
    host.step({});
    auto save=host.captureSave();
    save.gameplay=world.save();
    room::writeSave(save,savePath);
    auto disk=room::readSave(savePath,map);
    room::RoomHost restored(map,&disk,{},otherLayout);
    frame=restored.gameplayFrame(1);
    require(frame.shot[2]==frame.placements[0].id && frame.placements[0].guid==ogre.guid &&
            frame.placements[0].hp==15 && frame.placements[1].guid==item.guid && !frame.placements[1].visible &&
            frame.equipped=="Shotgun" && frame.rounds==5,"Checkpoint lost identity, inventory or hit");
    // Put the enemy on the far side of the actual sliding door.
    auto coverLayout=Json::parse(read(layout));
    coverLayout["entities"][1]["origin"]={0.f,0.f,3.8f};
    const auto covered=scratch/"sight-room.json";
    room::writeAtomic(covered,coverLayout.dump());
    room::PhysicsRoom sightPhysics(map);
    gameplay::World sight(sightPhysics,covered,{},scripts);
    const auto player=sightPhysics.addWalker({0,1.75f,.5f});
    sightPhysics.step(0);
    auto step=[&](unsigned tick) {
        sight.steerEnemies(tick,{{1,player,sightPhysics.walkerEye(player)}});
        sightPhysics.step(0);
        return sight.view(1).placements.at(1).enemy;
    };
    require(step(1).target==0,"Enemy saw through the closed door");
    sightPhysics.teleport(player,{0,0,4.95f});
    require(step(2).target==0,"Enemy acquired a player behind it");
    sightPhysics.teleport(player,{0,0,2.7f});
    require(step(3).mode==gameplay::Windup,"Visible close player did not trigger windup");
    sightPhysics.teleport(player,{0,0,.5f});
    for (unsigned t=4;t<30;++t) require(step(t).target==0,"Hidden target retained");
    require(sight.playerHealth(1)==100,"Cancelled swing dealt damage through a door");
    sightPhysics.teleport(player,{0,0,2.7f});
    for (unsigned t=30;t<=52;++t) step(t);
    require(sight.playerHealth(1)==86,"Contact did not apply one melee hit");
    const auto beforeReload=sight.save();
    const auto classPath=scripts/"classes/ogre.das";
    room::writeAtomic(classPath,read(classPath)+"\n// reload during recovery\n");
    sight.poll();
    require(sight.save()==beforeReload,"Enemy recovery or player HP changed on reload");
    room::PhysicsRoom resumedPhysics(map);
    gameplay::World resumed(resumedPhysics,covered,beforeReload,scripts);
    const auto resumedGuard=resumed.view(1).placements[1].enemy;
    require(resumedGuard.target==1 && resumedGuard.strikes==1 && resumedGuard.mode==gameplay::Recovery &&
        resumed.playerHealth(1)==86,"Saved enemy or victim did not resume");
    world.depart(1);
    require(world.view(1).equipped.empty(),"Departing player kept equipment");
    std::puts("PASS independent layouts, exclusive ownership, hits, cooldown, hot reload, migration rollback and GUID save/load");
}

