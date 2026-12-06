#include "gameplay_world.h"
#include "json.hpp"
#include <fstream>
#include <set>
#include <cmath>

namespace gameplay {
using Json = nlohmann::json;
using DirectX::XMFLOAT3;
World::World(room::PhysicsRoom& physics, const std::filesystem::path& layout, const std::string& checkpoint,
             const std::filesystem::path& scripts)
    : physics_(physics), module_(scripts/"world.das",
        {&spawn_,&count_,&name_,&title_,&model_,&shape_,&state_,&active_,&leave_,&equipped_,
         &use_,&hit_,&begin_,&ray_,&shot_,&restoreShot_,&restoreEntity_,
         &isEnemy_,&beginSense_,&observe_,&steer_,&die_,&brain_,&timing_,&restoreBrain_,&playerHp_,&woundCount_,&wound_,&restoreHp_},"Gameplay","classes") {
    std::ifstream input(layout);
    if (!input) throw std::runtime_error("Missing gameplay layout " + layout.u8string());
    const auto doc = Json::parse(input);
    if (doc.at("version") != 1) throw std::runtime_error("Unsupported gameplay layout");
    std::set<std::string> seen;
    for (const auto& row : doc.at("entities")) {
        Placement p{row.at("guid"), row.at("class"), row.at("origin"), row.value("yaw",0.f), 0};
        if (p.guid.empty() || p.guid.size() > 36 || !seen.insert(p.guid).second || !std::isfinite(p.yaw) ||
            !std::all_of(p.origin.begin(),p.origin.end(),[](float v){return std::isfinite(v);}))
            throw std::runtime_error("Invalid gameplay placement " + p.guid);
        p.id = spawn_(p.classname.c_str());
        p.enemy=isEnemy_(p.id);
        placements_.push_back(std::move(p));
    }
    if (!checkpoint.empty()) restore(checkpoint,true);
    for (auto& p : placements_) {
        const auto shape = shape_(p.id);
        if (int(shape[0]) == 3 && active_(p.id))
            p.body = physics_.addCharacter({p.origin[0],p.origin[1],p.origin[2]},shape[1],shape[2]);
    }
}
std::string World::focus(XMFLOAT3 eye, XMFLOAT3 aim) const {
    using namespace DirectX;
    float nearest = std::numeric_limits<float>::max();
    std::string result;
    for (const auto& p : placements_) {
        const auto shape = shape_(p.id);
        if (int(shape[0]) != 1 || !active_(p.id)) continue;
        BoundingSphere sphere({p.origin[0],p.origin[1],p.origin[2]},shape[1]);
        float distance;
        if (sphere.Intersects(XMLoadFloat3(&eye),XMLoadFloat3(&aim),distance) && distance < nearest &&
            distance < physics_.solidDistance(eye,aim,shape[3])) {
            nearest = distance;
            result = p.guid;
        }
    }
    return result;
}
bool World::use(int player,const std::string& guid,XMFLOAT3 eye,XMFLOAT3 aim) {
    if (guid.empty() || focus(eye,aim) != guid) return false;
    for (const auto& p : placements_) if (p.guid == guid) return use_(player,p.id);
    return false;
}
void World::steerEnemies(unsigned tick,const std::vector<PlayerBody>& players) {
    if (!physics_.ticks()) return;
    for (auto& p:placements_) {
        if (!p.enemy || !p.body) continue;
        const auto feet=physics_.characterFeet(p.body);
        const auto shape=shape_(p.id);
        const XMFLOAT3 eye{feet.x,feet.y+shape[1]+shape[2],feet.z};
        beginSense_(p.id);
        for (const auto& player:players) {
            const auto obstruction=physics_.trace(eye,player.eye);
            if (obstruction.entity && obstruction.entity!=player.body) continue;
            const auto& at=player.eye;
            observe_(p.id,player.id,{at.x-eye.x,at.y-eye.y,at.z-eye.z},{std::sin(p.yaw),std::cos(p.yaw)});
        }
        const auto velocity=steer_(p.id,int(tick));
        const float speed=std::hypot(velocity[0],velocity[2]);
        physics_.walk(p.body,speed>0 ? XMFLOAT3{velocity[0]/speed,0,velocity[2]/speed} : XMFLOAT3{},speed);
        const int target=brain_(p.id)[0];
        for (const auto& player:players) if (player.id==target) {
            p.yaw=std::atan2(player.eye.x-feet.x,player.eye.z-feet.z);
            break;
        }
    }
}
void World::fire(int player,unsigned tick,XMFLOAT3 eye,XMFLOAT3 aim) {
    const auto [weapon,pellets] = begin_(player,int(tick));
    for (int i=0; i<pellets; ++i) {
        const auto d = ray_(weapon,i,{aim.x,aim.y,aim.z});
        const auto hit = physics_.trace(eye,{eye.x+d[0],eye.y+d[1],eye.z+d[2]});
        if (!hit.entity) continue;
        for (auto& p : placements_) if (p.body == hit.entity) {
            if (!hit_(weapon,p.id)) {
                const auto feet=physics_.characterFeet(p.body);
                p.origin={feet.x,feet.y,feet.z};
                if (p.enemy) die_(p.id,int(tick));
                physics_.removeWalker(p.body);
                p.body={};
            }
            break;
        }
    }
}
Frame World::view(int player) const {
    Frame f;
    f.shot = shot_();
    f.playerHp=playerHp_(player);
    if (int weapon = equipped_(player)) {
        f.equipped=title_(weapon); f.rounds=state_(weapon)[2]; f.weaponModel=model_(weapon);
    }
    for (const auto& p : placements_) {
        auto at = p.origin;
        if (p.body) { const auto v=physics_.characterFeet(p.body); at={v.x,v.y,v.z}; }
        const auto brain=brain_(p.id);
        const auto times=timing_(p.id);
        EnemyView enemy{brain[0],brain[1],brain[2],brain[3],times[1],times[2]};
        f.placements.push_back({p.id,int(shape_(p.id)[0]),state_(p.id)[0],p.enemy || active_(p.id),
            p.guid,p.classname,model_(p.id),title_(p.id),at,p.yaw,enemy});
    }
    return f;
}
std::string World::save() const {
    Json rows=Json::array();
    for (int id=1; id<=count_(); ++id) {
        const auto key = size_t(id)<=placements_.size()?placements_[id-1].guid:std::string{};
        const auto shape=shape_(id);
        rows.push_back({key,name_(id),state_(id),active_(id),{shape[0],shape[1],shape[2]}});
        if (size_t(id)<=placements_.size() && placements_[id-1].enemy) {
            const auto& p=placements_[id-1];
            auto at=p.origin;
            if (p.body) { const auto v=physics_.characterFeet(p.body); at={v.x,v.y,v.z}; }
            rows.back().push_back({brain_(id),timing_(id),at,p.yaw});
        }
    }
    Json hp=Json::array();
    for (int i=0;i<woundCount_();++i) hp.push_back(wound_(i));
    return Json{{"version",2},{"entities",rows},{"shot",shot_()},{"playerHP",hp}}.dump();
}
void World::restore(const std::string& bytes,bool loadPose) {
    const auto j=Json::parse(bytes);
    const auto& rows=j.at("entities");
    const int version=j.at("version");
    if ((version!=1 && version!=2) || !rows.is_array() || rows.size()<placements_.size())
        throw std::runtime_error("Incompatible gameplay checkpoint");
    // Match authored objects by GUID even when the map author has reordered the layout.
    std::map<std::string,int> ids;
    for (const auto& p : placements_) ids.emplace(p.guid,p.id);
    std::vector<int> handles(1,0);
    for (const auto& row : rows) {
        const auto key=row.at(0).get<std::string>(), type=row.at(1).get<std::string>();
        int id;
        if (key.empty()) id=spawn_(type.c_str());
        else { id=ids.at(key); ids.erase(key); if (name_(id)!=type) throw std::runtime_error("Changed class of " + key); }
        const auto shape=shape_(id);
        if (row.at(4)!=Json::array({shape[0],shape[1],shape[2]}))
            throw std::runtime_error("Incompatible gameplay role or collider for " + type);
        if (!restoreEntity_(id,row.at(2).get<script::Int4>(),row.at(3).get<bool>())) throw std::runtime_error("Invalid gameplay state");
        if (version==2 && (row.size()==6)!=isEnemy_(id)) throw std::runtime_error("Changed enemy class contract for "+type);
        if (row.size()==6) {
            const auto& ai=row.at(5);
            const auto brain=ai.at(0).get<script::Int4>();
            if ((brain[1]==Dead)==active_(id) || !restoreBrain_(id,brain,ai.at(1).get<script::Int3>()))
                throw std::runtime_error("Invalid enemy checkpoint");
            if (loadPose) {
                auto& p=placements_.at(id-1);
                p.origin=ai.at(2).get<Position>();
                p.yaw=ai.at(3).get<float>();
                if (!std::isfinite(p.yaw) || !std::all_of(p.origin.begin(),p.origin.end(),[](float v){return std::isfinite(v);}))
                    throw std::runtime_error("Invalid enemy pose");
            }
        } else if (isEnemy_(id) && !active_(id)) die_(id,0);
        handles.push_back(id);
    }
    if (version==2) for (const auto& row:j.at("playerHP"))
        if (!restoreHp_(row.at(0).get<int>(),row.at(1).get<int>())) throw std::runtime_error("Invalid player HP");
    if (!ids.empty()) throw std::runtime_error("Missing placement in checkpoint");
    auto event=j.at("shot").get<script::Int4>(); event[2]=handles.at(event[2]); restoreShot_(event);
}
void World::poll() {
    module_.poll([this] {
        auto bytes=save();
        return [this,bytes=std::move(bytes)] {
            for (const auto& p:placements_) spawn_(p.classname.c_str());
            restore(bytes,false);
        };
    });
}
}

