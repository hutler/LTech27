#pragma once
#include "check_enemy_client.h"
#include "lan.h"
#include "gameplay_wire.h"
#include "room_map.h"

struct GameplayCheck {
    std::filesystem::path directory;
    bool requested=false, attemptedShot=false, completed=false;
    int seenHp=0, seenTarget=0, seenPickup=0;
    unsigned confirmed=0;
    bool hitSeen=false;
    std::optional<EnemyPlaythrough> enemy;
    room::WalkInput drive(lan::Client& client) {
        room::WalkInput in{};
        const auto* f=client.frame();
        if (!f || !f->gameplay) return in;
        const auto& g=*f->gameplay;
        for (const auto& e:g.placements) {
            if (e.role==3 && !seenTarget) { seenTarget=e.id; seenHp=e.hp; }
            if (e.role==1 && e.visible) seenPickup=e.id;
        }
        const bool armedPhase=f->acknowledged!=0;
        for (const auto& e:g.placements) if (e.id==(armedPhase?seenTarget:seenPickup)) {
            const float dx=e.origin[0]-f->eye.x, dy=e.origin[1]+(armedPhase?(e.enemy.mode==gameplay::Dead?.25f:1.15f):0.f)-f->eye.y, dz=e.origin[2]-f->eye.z;
            in.yaw=std::atan2(dx,dz); in.pitch=std::atan2(dy,std::hypot(dx,dz));
            if (!armedPhase && !requested && !f->players.empty() && g.focus==e.guid) { client.interact(e.guid); requested=true; }
            const bool aligned=std::abs(std::atan2(f->aim.x,f->aim.z)-in.yaw)<.02f &&
                std::abs(std::asin(f->aim.y)-in.pitch)<.035f;
            if (armedPhase && enemy) enemy->fire(*f,e,aligned,in);
            else if (armedPhase && !g.shot[0] && aligned) attemptedShot=true;
        }
        if (!enemy) in.combat.press=attemptedShot?1:0;
        return in;
    }
    bool observe(const lan::Frame& f,const GameplayView& view,const wi::scene::Scene& scene,const std::wstring& hud) {
        if (enemy) return enemy->observe(f,view,scene,hud,directory);
        const auto& g=*f.gameplay;
        if (!g.shot[0] || !requested || !f.acknowledged) return false;
        const auto target=std::find_if(g.placements.begin(),g.placements.end(),[&](const auto& p){return p.id==seenTarget;});
        const bool winner=f.accepted;
        if((winner && !attemptedShot) || target==g.placements.end() || target->hp>=seenHp || target->hp<=0 || g.shot[0]!=1 ||
           g.shot[2]!=target->id || g.shot[3]!=seenHp-target->hp || (g.shot[1]==int(f.player))!=winner ||
           winner!=!g.equipped.empty() || g.rounds!=(winner?7:0) || view.shown(scene,seenPickup) ||
           !view.shown(scene,target->id) || hud.find(std::to_wstring(target->hp)+L" HP")==hud.npos)
        {
            room::writeAtomic(directory/"mismatch.json",nlohmann::json{{"player",f.player},{"winner",winner},{"frame",g},
                {"seenHp",seenHp},{"seenTarget",seenTarget},{"seenPickup",seenPickup},{"eye",{f.eye.x,f.eye.y,f.eye.z}},
                {"aim",{f.aim.x,f.aim.y,f.aim.z}},{"pickupShown",view.shown(scene,seenPickup)},{"actorShown",view.shown(scene,seenTarget)},
                {"hudHasHp",target!=g.placements.end() && hud.find(std::to_wstring(target->hp)+L" HP")!=hud.npos}}.dump(2));
            throw std::runtime_error("Inconsistent rendered combat result");
        }
        hitSeen|=view.showsHit(scene,seenTarget);
        if (!confirmed) confirmed=f.tick;
        if(f.tick-confirmed<36) return false;
        if (!hitSeen || view.showsEquipped(scene)!=winner) throw std::runtime_error("Missing hit reaction or incorrect held model");
        room::writeAtomic(directory/"result.json",nlohmann::json{{"player",f.player},{"winner",winner},{"weapon",g.equipped},
            {"rounds",g.rounds},{"shot",g.shot},{"ogre",target->guid},{"hpBefore",seenHp},{"hpAfter",target->hp},
            {"pickupHidden",true},{"ogreRendered",true},{"hitSeen",hitSeen},{"heldModel",view.showsEquipped(scene)},{"tick",f.tick}}.dump());
        return true;
    }
};

