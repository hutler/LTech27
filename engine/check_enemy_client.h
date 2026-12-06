#pragma once
#include "gameplay_wire.h"
#include "gameplay_view.h"
#include "lan.h"
#include "room_map.h"

struct EnemyPlaythrough {
    nlohmann::json samples=nlohmann::json::array();
    int press=0, issuedOn=-1;
    unsigned lastSample=0;
    bool sawWindup=false, sawAttack=false, photographedChase=false;
    std::string capture;
    void fire(const lan::Frame& f,const gameplay::PlacementView& actor,bool aligned,room::WalkInput& input) {
        const auto& g=*f.gameplay;
        if (f.accepted && aligned && actor.hp>0 && actor.enemy.strikes>0 &&
            int(f.tick)-actor.enemy.strikeTick>=9 && g.shot[0]!=issuedOn) {
            // Held fire uses the same server-side cooldown as a human holding the button.
            ++press;
            issuedOn=g.shot[0];
        }
        input.combat.press=press;
        input.combat.fire=press && actor.hp>0;
    }
    bool observe(const lan::Frame& f,const GameplayView& view,const wi::scene::Scene& scene,
                 const std::wstring& hud,const std::filesystem::path& directory) {
        const auto& g=*f.gameplay;
        const auto it=std::find_if(g.placements.begin(),g.placements.end(),[](const auto& e){return e.role==3;});
        if (it==g.placements.end()) throw std::runtime_error("Missing placed enemy");
        const auto& e=*it;
        if (f.tick==lastSample) return false;
        lastSample=f.tick;
        const auto pos=view.location(scene,e.id);
        const gameplay::Position rendered{pos.x,pos.y,pos.z};
        for (size_t i=0;i<3;++i)
            if (std::abs(rendered[i]-e.origin[i])>.001f) throw std::runtime_error("Enemy mesh drifted from replicated feet");
        const char* clip=e.enemy.mode==gameplay::Dead?"death":e.enemy.mode==gameplay::Chase?"move":
            e.enemy.mode==gameplay::Idle?"idle":"attack";
        if (!view.shown(scene,e.id) || !view.showsClip(scene,e.id,clip)) throw std::runtime_error("Incorrect rendered enemy animation");
        if (e.enemy.target && hud.find(L"игрок "+std::to_wstring(e.enemy.target))==hud.npos)
            throw std::runtime_error("Target did not reach HUD");
        samples.push_back({{"tick",f.tick},{"state",e.enemy},{"pos",rendered},{"clip",clip},{"hp",e.hp}});
        const float dx=pos.x-f.eye.x, dy=pos.y+1.15f-f.eye.y, dz=pos.z-f.eye.z;
        const bool centered=f.aim.x*dx+f.aim.y*dy+f.aim.z*dz>.99f*std::sqrt(dx*dx+dy*dy+dz*dz);
        if (e.enemy.mode==gameplay::Chase && !photographedChase && f.acknowledged && centered) {
            capture="chase"; photographedChase=true;
        }
        if (e.enemy.mode==gameplay::Windup && !sawWindup) capture="attack";
        sawWindup|=e.enemy.mode==gameplay::Windup;
        sawAttack|=e.enemy.strikes>0 && e.enemy.mode==gameplay::Recovery;
        if (e.enemy.mode!=gameplay::Dead || f.tick<unsigned(e.enemy.since)+100) return false;
        if (e.hp || e.enemy.target || !sawWindup || !sawAttack || !view.showsClip(scene,e.id,"death",true) ||
            hud.find(L"повержен")==hud.npos || hud.find(L"HP "+std::to_wstring(g.playerHp)+L" ")==hud.npos)
            throw std::runtime_error("Enemy windup, attack or final death pose not presented");
        room::writeAtomic(directory/"result.json",nlohmann::json{{"player",f.player},{"winner",f.accepted},{"ogre",e.guid},
            {"hp",g.playerHp},{"deathTick",e.enemy.since},{"victim",e.enemy.victim},{"strikes",e.enemy.strikes},
            {"shot",g.shot},{"deathPose",true},{"samples",samples}}.dump());
        return true;
    }
};

