#include "episode_host.h"
#include "episode_rules.h"
#include <algorithm>
#include <cmath>
#include <set>
#include "json.hpp"
#include <fstream>

namespace episode {
using arena::Vec;
namespace {
DirectX::XMFLOAT3 xyz(Vec p) {
    return {p.x, p.y, p.z};
}
Vec vec(DirectX::XMFLOAT3 p) {
    return {p.x, p.y, p.z};
}
constexpr float pi = 3.14159265f;
bool begins(const std::string& s, const char* prefix) {
    return s.rfind(prefix, 0) == 0;
}
bool enabled(const Entity& e) {
    return !(int(e.number("spawnflags")) & 512);
} // normal skill
Vec direction(float angle) {
    if (angle == -1)
        return {0, 1, 0};
    if (angle == -2)
        return {0, -1, 0};
    float r = angle * pi / 180;
    return {-std::sin(r), 0, std::cos(r)};
}
bool inside(const Brush& b, Vec offset, Vec feet, float pad) {
    auto p = feet - offset;
    return p.x >= b.mins.x - pad && p.x <= b.maxs.x + pad && p.z >= b.mins.z - pad && p.z <= b.maxs.z + pad &&
           p.y + 1.72f >= b.mins.y - pad && p.y <= b.maxs.y + pad;
}
bool adjacent(const Brush& a, const Brush& b) {
    return a.mins.x <= b.maxs.x + .03f && b.mins.x <= a.maxs.x + .03f && a.mins.y <= b.maxs.y + .03f &&
           b.mins.y <= a.maxs.y + .03f && a.mins.z <= b.maxs.z + .03f && b.mins.z <= a.maxs.z + .03f;
}
std::vector<arena::Spawn> enemySpawns(const Data& d, MapRules& rules) {
    std::vector<arena::Spawn> spawns;
    for (size_t i = 0; i < d.entities.size(); ++i) {
        const auto& e = d.entities[i];
        auto c = e.get("classname");
        if (!enabled(e) || !begins(c, "monster_") || c == "monster_boss")
            continue;
        const int species = rules.species(c.c_str());
        if (species < 0 || species > int(arena::Species::Zombie))
            throw std::runtime_error("Unknown scripted monster type: " + c);
        auto kind = static_cast<arena::Species>(species);
        spawns.push_back({kind, e.origin + Vec{0, -.7f, 0}, std::to_string(i)});
    }
    return spawns;
}
} // namespace
void PlacedPickup::apply(Data& data) const {
    if (model.empty() || model.size() > 96 || model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") != model.npos ||
        key.empty() || classname.empty() || !std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
        index >= 8192 || index > data.entities.size())
        throw std::runtime_error("Invalid scripted pickup descriptor");
    if (index == data.entities.size()) {
        Entity entity;
        entity.origin = origin;
        entity.fields["classname"] = classname;
        data.entities.push_back(std::move(entity));
    }
    auto& entity = data.entities.at(index);
    if (entity.brush >= 0 || entity.get("classname") != classname)
        throw std::runtime_error("Scripted pickup disagrees with map placement: " + key);
    entity.fields["ltech_pickup_model"] = model;
    entity.fields["ltech_placement"] = key;
}
struct Campaign::Level {
    Data map;
    MapRules rules;
    room::PhysicsRoom physics;
    room::ArenaHost combat;
    struct Object {
        std::string type;
        TouchKind touch = TouchKind::None;
        wi::ecs::Entity body{};
        Vec offset{}, rest{}, active{}, goal{}, corner{};
        bool on = false, spent = false, moving = false, shown = true;
        bool firstLeg = false, registeredPickup = false;
        int scriptState = 0;
        int next = 0, count = 0, train = -1;
        unsigned lastUse = 0;
    };
    struct Player {
        wi::ecs::Entity body{};
        Input input{};
        Vec feet{}, aim{0, 0, 1};
        ViewMotion motion;
        unsigned jump = 0, use = 0, turn = 0, teleportUntil = 0, swimSuit = 0, fired = 0;
        float yaw = 0, pitch = 0;
        struct Gait {
            wi::ecs::Entity body{};
            Vec last{};
            Surface liquid = Surface::Default;
            bool grounded = false;
            float distance = 0, fallSpeed = 0;
            unsigned steps = 0;
        } gait;
    };
    std::map<int, Player> players;
    std::vector<Object> objects;
    std::vector<PlacedPickup> pickups;
    std::map<std::string, std::vector<int>> targets;
    std::map<wi::ecs::Entity, int> byBody;
    struct Event {
        int tick, entity, player;
    };
    std::vector<Event> delayed;
    std::set<int> dead;
    std::vector<Footfall> footsteps;
    unsigned footSerial = 0;
    std::vector<WeaponImpact> impacts;
    unsigned impactSerial = 0;
    int stepNo = 0, keys = 0, boss = -1, bossHits = 0, messageUntil = 0;
    bool bossAwake = false;
    bool& rune;
    std::string message, change;
    void placePickups() {
        std::set<std::string> keys;
        auto bind = [&](PlacedPickup pickup) {
            if (!keys.insert(pickup.key).second) throw std::runtime_error("Duplicate pickup: " + pickup.key);
            pickup.apply(map);
            pickups.push_back(std::move(pickup));
        };
        for (size_t i = 0; i < map.entities.size(); ++i) {
            const auto& e = map.entities[i];
            if (e.brush >= 0) continue;
            const auto name = e.get("classname");
            const auto model = rules.model(name.c_str());
            if (!model.empty()) bind({i, "bsp/" + std::to_string(i), name, model, e.origin});
        }
        auto source = map.entities.front().get("ltech_source_map");
        if (source.empty()) source = map.name;
        if (source.empty() || source.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=source.npos)
            throw std::runtime_error("Invalid source map name");
        const auto layout=script::gameDirectory()/"maps"/(source+".json");
        if (std::filesystem::exists(layout)) {
            std::ifstream input(layout);
            const auto doc=nlohmann::json::parse(input);
            if (doc.at("version")!=1) throw std::runtime_error("Unsupported layout "+layout.string());
            for (const auto& entry:doc.at("entities")) {
                const auto classname=entry.at("class").get<std::string>();
                const auto pos=entry.at("origin").get<std::array<float,3>>();
                bind({map.entities.size(),entry.at("guid"),classname,rules.model(classname.c_str()),{pos[0],pos[1],pos[2]}});
            }
        }
        const int count = rules.placementCount();
        for (int i = 0; i < count; ++i) {
            if (rules.placementLevel(i) != source) continue;
            auto name = rules.placementClass(i);
            bind({map.entities.size(), rules.placementKey(i), name, rules.model(name.c_str()), rules.placementOrigin(i)});
        }
    }
    explicit Level(Data d, bool& r)
        : map(std::move(d)), combat(physics, enemySpawns(map, rules)), rune(r) {
        placePickups();
        objects.resize(map.entities.size());
        if (map.name == "e1m8")
            physics.setGravity(-3.125f);
        for (int i = 0; i < int(objects.size()); ++i) {
            const auto& e = map.entities[i];
            auto& o = objects[i];
            o.type = e.get("classname");
            o.spent = !enabled(e);
            o.shown = !o.spent;
            if (o.spent)
                continue;
            o.registeredPickup = !e.get("ltech_pickup_model").empty();
            if (o.registeredPickup) o.scriptState = rules.registeredSpawn(o.type.c_str(), e.get("ltech_placement").c_str());
            o.touch = o.registeredPickup ? TouchKind::Pickup : static_cast<TouchKind>(rules.spawnTouch(o.type.c_str(), e.brush >= 0,
                                                            !e.get("targetname").empty(), e.number("health")));
            if (map.name == "e1m1" && o.type == "light" && !e.get("targetname").empty() && (int(e.number("spawnflags")) & 1))
                o.shown = false;
            if (auto t = e.get("targetname"); !t.empty())
                targets[t].push_back(i);
            o.count = int(e.number("count", 2));
            if (o.type == "monster_boss") {
                boss = i;
                o.shown = false;
            }
            if (e.brush < 0)
                continue;
            auto& b = map.brushes.at(e.brush);
            const bool door = begins(o.type, "func_door"), plat = o.type == "func_plat";
            bool mover = rules.isMover(o.type.c_str());
            if (o.type == "worldspawn" || o.type == "func_wall" || mover || o.type == "func_bossgate") {
                o.body = physics.addBrush(b.triangles, mover);
                if (o.body)
                    byBody[o.body] = i;
            }
            if (begins(o.type, "trigger_"))
                o.shown = false;
            auto dir = direction(e.number("angle"));
            auto extent = b.maxs - b.mins;
            float travel =
                std::abs(dir.x) * extent.x + std::abs(dir.y) * extent.y + std::abs(dir.z) * extent.z;
            float lip = e.number("lip", o.type == "func_button" ? 4.f : 8.f) / 32;
            o.active = dir * std::max(.03f, travel - lip);
            if (o.type == "func_door_secret") {
                const int flags = int(e.number("spawnflags"));
                Vec side = (flags & 4) ? Vec{0, -1, 0} : Vec{dir.z, 0, -dir.x} * ((flags & 2) ? -1.f : 1.f);
                float width =
                    std::abs(side.x) * extent.x + std::abs(side.y) * extent.y + std::abs(side.z) * extent.z;
                o.corner = side * (e.number("t_width", width * 32) / 32);
                o.active = o.corner + dir * (e.number("t_length", travel * 32) / 32);
            }
            if (door && (int(e.number("spawnflags")) & 1) && o.type != "func_door_secret")
                std::swap(o.rest, o.active);
            if (plat) {
                o.rest = {0, -std::max(.1f, e.number("height", (extent.y * 32) - 8) / 32), 0};
                o.active = {};
            }
            o.offset = o.goal = o.rest;
            physics.setBrushOffset(o.body, o.offset);
        }
        for (int i = 0; i < int(objects.size()); ++i)
            if (objects[i].type == "func_train" && !objects[i].spent) {
                auto& o = objects[i];
                const auto& e = map.entities[i];
                auto f = targets.find(e.get("target"));
                if (f != targets.end()) {
                    o.train = f->second.front();
                    o.offset = o.goal = map.entities[o.train].origin - map.brushes[e.brush].mins;
                    physics.setBrushOffset(o.body, o.offset);
                    if (e.get("targetname").empty())
                        o.next = 2;
                }
            }
        if (map.name == "e1m1") {
            combat.onWeaponSegment = [this](int owner, arena::Weapon w, Vec a, Vec b, const arena::Hit& hit) {
                for (const auto& boundary : map.liquidBoundaries(a,b))
                    impacts.push_back({++impactSerial,unsigned(stepNo),owner,w,boundary.surface,boundary.point,boundary.normal});
                auto body = byBody.find(hit.collider);
                if (hit.actor || body == byBody.end()) return false;
                const int i = body->second;
                const auto& brush = map.brushes[map.entities[i].brush];
                const auto surface = brush.impactSurface(hit.point-objects[i].offset,hit.normal);
                if (surface == Surface::Default) return false;
                impacts.push_back({++impactSerial,unsigned(stepNo),owner,w,surface,hit.point,hit.normal});
                return true;
            };
        }
        physics.step(0);
    }
    void say(std::string text) {
        message = std::move(text);
        messageUntil = stepNo + 180;
    }
    void join(int id, const arena::PlayerView* saved = nullptr) {
        if (players.count(id))
            return;
        std::vector<const Entity*> coop;
        const Entity* start = nullptr;
        for (auto& e : map.entities) {
            auto c = e.get("classname");
            if (c == "info_player_start")
                start = &e;
            else if (c == "info_player_coop")
                coop.push_back(&e);
        }
        if (id > 1 && !coop.empty())
            start = coop[(id - 2) % coop.size()];
        if (!start)
            throw std::runtime_error("Missing player start");
        auto& p = players[id];
        p.feet = start->origin + Vec{0, -.70f, 0};
        if (id > 1 && coop.empty() && map.entities.front().get("ltech_source_map") == "lq_e0m1")
            p.feet.x += (id-1)*.86f;
        p.yaw = -start->number("angle") * pi / 180;
        p.aim = direction(start->number("angle"));
        p.input.walk.yaw = p.yaw;
        p.body = physics.addCharacter(xyz(p.feet));
        combat.connect(id, p.body, xyz(p.feet + Vec{0, 1.75f, 0}));
        if (saved) {
            combat.restorePlayer(id, *saved);
            p.input.walk.combat.weapon = saved->weapon;
        }
    }
    void leave(int id) {
        auto it = players.find(id);
        if (it == players.end())
            return;
        combat.forget(id);
        if (it->second.body)
            physics.removeWalker(it->second.body);
        players.erase(it);
    }
    void warp(int id, Vec feet) {
        auto& p = players.at(id);
        if (p.body) {
            physics.teleport(p.body, xyz(feet));
            p.feet = feet;
            p.gait = {};
        }
    }
    void move(int i, bool open) {
        auto& o = objects[i];
        o.on = open;
        o.firstLeg = o.type == "func_door_secret";
        o.goal = o.firstLeg ? o.corner : open ? o.active : o.rest;
        o.moving = true;
        o.next = 0;
    }
    void sendTargets(int i, int id, int depth) {
        if (depth > 32)
            return;
        auto& e = map.entities[i];
        auto kills = targets.find(e.get("killtarget"));
        if (kills != targets.end())
            for (int k : kills->second) {
                auto& o = objects[k];
                o.spent = true;
                o.shown = false;
                if (o.body) {
                    physics.removeWalker(o.body);
                    byBody.erase(o.body);
                    o.body = {};
                }
            }
        auto it = targets.find(e.get("target"));
        if (it != targets.end())
            for (int k : it->second)
                use(k, id, depth + 1);
        if (auto text = e.get("message"); !text.empty())
            say(text);
    }
    void fire(int i, int id, int depth) {
        float delay = map.entities[i].number("delay");
        if (delay > 0) {
            delayed.push_back({stepNo + int(delay * 60), i, id});
            return;
        }
        sendTargets(i, id, depth);
    }
    void use(int i, int id, int depth = 0) {
        auto& o = objects[i];
        const auto& e = map.entities[i];
        if (depth > 32 || o.spent || (o.lastUse && o.lastUse == unsigned(stepNo)))
            return;
        o.lastUse = stepNo;
        auto& c = o.type;
        const int flags = int(e.number("spawnflags"));
        if (map.name == "e1m1" && c == "light" && !e.get("targetname").empty()) {
            o.shown = !o.shown;
            return;
        }
        const auto trigger = rules.trigger(c.c_str(), o.count, o.next, stepNo, e.number("wait", .2f));
        const auto action = static_cast<TriggerUse>(trigger[0]);
        o.count = trigger[1];
        o.next = trigger[2];
        if (action == TriggerUse::ChangeLevel) {
            auto dest = e.get("map");
            if (!dest.empty() && dest == map.entities.front().get("ltech_demo_exit")) {
                change = dest;
                return;
            }
            if (!isLevel(dest)) {
                say("This gate leads outside Episode 1");
                return;
            }
            if (map.name == "e1m7" && bossHits < 3) {
                say("Chthon still lives");
                return;
            }
            change = dest;
            return;
        }
        if (c == "monster_boss") {
            bossAwake = true;
            o.shown = true;
            return;
        }
        if (c == "event_lightning") {
            if (!bossAwake || bossHits >= 3 || stepNo < o.next)
                return;
            // Both movable electrodes must be lowered from their initial positions.
            int electrodes = 0;
            for (size_t n = 0; n < objects.size(); ++n)
                if (map.entities[n].get("target") == "lightning" && objects[n].on && !objects[n].moving)
                    ++electrodes;
            if (electrodes < 2) {
                say("Lower both electrodes");
                return;
            }
            ++bossHits;
            o.next = stepNo + 90;
            for (int n = 0; n < int(objects.size()); ++n)
                if (map.entities[n].get("target") == "lightning")
                    move(n, false);
            if (bossHits == 3) {
                objects[boss].shown = false;
                fire(boss, id, depth);
                say("Chthon defeated");
            } else
                say("Chthon struck " + std::to_string(bossHits) + "/3");
            return;
        }
        if (rules.isMover(c.c_str())) {
            const auto response = static_cast<MoverUse>(rules.moverUse(c.c_str(), flags, keys, depth,
                                                                       o.on, o.firstLeg || o.moving));
            switch (response) {
                case MoverUse::Ignore: return;
                case MoverUse::GoldKey: say("Gold key required"); return;
                case MoverUse::SilverKey: say("Silver key required"); return;
                case MoverUse::Close: move(i, false); return;
                case MoverUse::StartTrain: o.next = stepNo + 1; return;
                case MoverUse::Open: case MoverUse::OpenLinked: break;
                default: return;
            }
            move(i, true);
            if (response == MoverUse::OpenLinked)
                for (int j = 0; j < int(objects.size()); ++j) {
                    if (j != i && objects[j].type == c && !objects[j].spent &&
                        adjacent(map.brushes[e.brush], map.brushes[map.entities[j].brush]))
                        move(j, true);
                }
            fire(i, id, depth);
            return;
        }
        if (action == TriggerUse::Teleport) {
            auto t = targets.find(e.get("target"));
            if (t == targets.end() || !players.count(id))
                return;
            auto& p = players.at(id);
            if (p.teleportUntil > unsigned(stepNo))
                return;
            const auto& dest = map.entities[t->second.front()];
            warp(id, dest.origin + Vec{0, -.45f, 0});
            ++p.turn;
            p.yaw = -dest.number("angle") * pi / 180;
            p.pitch = 0;
            p.input.walk.yaw = p.yaw;
            p.input.walk.pitch = 0;
            p.teleportUntil = stepNo + 30;
            return;
        }
        if (action == TriggerUse::ConsumeAndFire) o.spent = true;
        if (action == TriggerUse::Fire || action == TriggerUse::ConsumeAndFire)
            fire(i, id, depth);
    }
    void movers() {
        for (int i = 0; i < int(objects.size()); ++i) {
            auto& o = objects[i];
            if (o.spent)
                continue;
            const auto& e = map.entities[i];
            if (!o.moving && o.next > 0 && stepNo >= o.next) {
                if (o.firstLeg) {
                    o.firstLeg = false;
                    o.goal = o.on ? o.active : o.rest;
                    o.moving = true;
                    o.next = 0;
                } else if (o.type == "func_train" && o.train >= 0) {
                    auto it = targets.find(map.entities[o.train].get("target"));
                    o.next = 0;
                    if (it != targets.end()) {
                        o.train = it->second.front();
                        o.goal = map.entities[o.train].origin - map.brushes[e.brush].mins;
                        o.moving = true;
                    }
                } else if (o.type == "func_button" || begins(o.type, "func_door") || o.type == "func_plat")
                    move(i, false);
            }
            if (!o.moving)
                continue;
            const auto motion = rules.move(o.type.c_str(),o.offset, o.goal, e.number("speed", o.type == "func_plat" ? 150 : 100));
            o.offset = {motion[0], motion[1], motion[2]};
            physics.setBrushOffset(o.body, o.offset);
            if (!motion[3]) continue;
            o.moving = false;
            const float wait = o.type == "func_train" && o.train >= 0
                             ? map.entities[o.train].number("wait")
                             : e.number("wait", o.type == "func_door_secret" ? 5 : 3);
            const int delay = rules.wait(o.type.c_str(), int(e.number("spawnflags")), o.firstLeg, o.on, wait);
            if (delay > 0) o.next = stepNo + delay;
        }
    }
    void interact(int id, int i) {
        auto& o = objects[i];
        auto& e = map.entities[i];
        auto& p = players.at(id);
        auto& c = o.type;
        if (o.spent || !combat.alive(id))
            return;
        if (o.touch == TouchKind::None) return;
        if (o.touch == TouchKind::Mover || o.touch == TouchKind::Trigger) {
            const bool mover = o.touch == TouchKind::Mover;
            if (e.brush < 0 || !inside(map.brushes.at(e.brush), mover ? o.offset : Vec{}, p.feet, mover ? .34f : .06f)) return;
            const auto [action, amount] = rules.brushTouch(c.c_str(), int(o.touch), o.on, o.next, bool(p.body),
                                                           stepNo, e.number("speed", 1000), e.number("dmg", 10));
            switch (static_cast<TouchAction>(int(action))) {
                case TouchAction::Use: use(i, id); break;
                case TouchAction::PostponeClose: o.next = stepNo + int(amount); break;
                case TouchAction::Push:
                    if (p.body) physics.setWalkerVelocity(p.body, xyz(direction(e.number("angle")) * amount));
                    break;
                case TouchAction::Hurt: combat.harm(id, int(amount)); break;
                default: break;
            }
            return;
        }
        if (o.touch != TouchKind::Pickup) return;
        auto diff = p.feet + Vec{0, .65f, 0} - e.origin;
        const auto [reward, amount, slots, message] = o.registeredPickup ? rules.registeredTouch(c.c_str(), o.scriptState, diff)
                                                                        : rules.pickup(c.c_str(), diff);
        switch (static_cast<Reward>(reward)) {
            case Reward::Consume: break;
            case Reward::Key: keys |= amount; break;
            case Reward::Rune: rune = true; break;
            case Reward::Health: combat.supply(id, amount, -1, 0); break;
            case Reward::Armor: combat.armor(id, amount); break;
            case Reward::Suit: p.swimSuit = stepNo + amount; break;
            case Reward::Power: combat.empower(id, amount != 0); break;
            case Reward::Ammo:
                for (int slot = 0; slot < 4; ++slot)
                    if (slots & (1 << slot)) combat.supply(id, 0, slot, amount);
                break;
            default: return;
        }
        o.spent = true;
        o.shown = false;
        fire(i, id, 0);
        static constexpr const char* messages[]{"", "Silver key", "Gold key", "Rune of Earth Magic"};
        if (message > 0 && message < 4) say(messages[message]);
    }
    Surface floorMaterial(Vec point) const {
        float tolerance = .13f;
        Surface result = Surface::Default;
        for (const auto& [body, index] : byBody) {
            const auto& object = objects[index];
            if (object.body == body)
                map.brushes[map.entities[index].brush].surfaceAt(point-object.offset, tolerance, result);
        }
        return result;
    }
    Surface liquidAt(Vec point) const {
        const int c = map.contents(point);
        return c == -3 ? Surface::Water : c == -4 ? Surface::Slime : Surface::Default;
    }
    bool waterline(Vec& point, Surface liquid) const {
        float lo = point.y;
        for (int i = 1; i <= 10; ++i) {
            float hi = point.y + i*.20f;
            if (liquidAt({point.x,hi,point.z}) == liquid) { lo = hi; continue; }
            if (map.contents({point.x,hi,point.z}) != -1) return false;
            for (int j = 0; j < 6; ++j) {
                const float mid = (lo+hi)*.5f;
                if (liquidAt({point.x,mid,point.z}) == liquid) lo = mid; else hi = mid;
            }
            point.y = hi;
            return true;
        }
        return false;
    }
    void updateFootsteps(int id, Player& p) {
        auto& gait = p.gait;
        const Vec ankle = p.feet + Vec{0,.09f,0};
        const Surface wet = liquidAt(ankle);
        const bool grounded = p.motion.grounded;
        const Vec delta = p.feet - gait.last;
        auto emit = [&](Surface surface, FootAction action, Vec point) {
            footsteps.push_back({++footSerial,unsigned(stepNo),id,surface,action,point,gait.steps++ % 3});
        };
        if (gait.body != p.body || arena::length(delta) > 2.f) {
            gait = {};
            gait.body = p.body;
        } else if (wet != gait.liquid) {
            const bool entering = wet != Surface::Default;
            auto surface = entering ? wet : gait.liquid;
            Vec point = entering ? ankle : gait.last + Vec{0,.09f,0};
            if (waterline(point,surface)) emit(surface, entering ? FootAction::Enter : FootAction::Exit, point);
            gait.distance = 0;
        } else if (grounded && !gait.grounded && gait.fallSpeed > 2.4f && wet == Surface::Default) {
            const auto point = vec(physics.groundPoint(p.body));
            emit(floorMaterial(point),FootAction::Land,point);
            gait.distance = 0;
        } else if ((grounded || wet != Surface::Default) &&
                   (p.input.walk.forward || p.input.walk.right || (wet != Surface::Default && p.input.swimUp))) {
            const auto travel = grounded ? delta - vec(physics.groundVelocity(p.body)) * (1.f/60) : delta;
            gait.distance += wet != Surface::Default ? arena::length(travel) : std::hypot(travel.x,travel.z);
            const float stride = wet != Surface::Default ? 1.55f : 1.85f;
            if (gait.distance >= (gait.steps ? stride : .72f)) {
                gait.distance = 0;
                if (wet != Surface::Default) {
                    Vec point = ankle;
                    if (waterline(point,wet)) emit(wet, FootAction::Step, point);
                } else {
                    const auto point = vec(physics.groundPoint(p.body));
                    emit(floorMaterial(point),FootAction::Step,point);
                }
            }
        } else gait.distance = 0;
        gait.fallSpeed = grounded ? 0.f : std::max(gait.fallSpeed,-p.motion.verticalSpeed);
        gait.last = p.feet;
        gait.grounded = grounded;
        gait.liquid = wet;
    }
    void run() {
        combat.beginTick();
        if (stepNo % 6 == 0) rules.module.poll();
        ++stepNo;
        impacts.erase(std::remove_if(impacts.begin(),impacts.end(),[&](const WeaponImpact& e) {
            return unsigned(stepNo)-e.tick >= 18;
        }),impacts.end());
        footsteps.erase(std::remove_if(footsteps.begin(),footsteps.end(),[&](const Footfall& f) {
            return unsigned(stepNo)-f.tick >= 18;
        }),footsteps.end());
        movers();
        auto pending = std::move(delayed);
        delayed.clear();
        for (auto evt : pending) {
            if (evt.tick <= stepNo)
                sendTargets(evt.entity, evt.player, 0);
            else
                delayed.push_back(evt);
        }
        for (auto& [id, p] : players) {
            if (!p.body || !combat.alive(id))
                continue;
            auto w = p.input.walk;
            p.yaw = w.yaw;
            p.pitch = w.pitch;
            float s = std::sin(p.yaw), c = std::cos(p.yaw);
            Vec wish{c * w.right + s * w.forward, 0, c * w.forward - s * w.right};
            if (arena::length(wish) > 1)
                wish = arena::unit(wish);
            p.aim = {s * std::cos(p.pitch), std::sin(p.pitch), c * std::cos(p.pitch)};
            physics.climbStep(p.body, wish);
            bool jump = w.combat.jump != p.jump;
            bool lowJump = jump && map.name == "e1m8" && physics.grounded(p.body);
            combat.control(id, w.combat, xyz(p.aim), xyz(wish), jump);
            p.jump = w.combat.jump;
            if (lowJump) {
                auto v = physics.walkerVelocity(p.body);
                v.y = 8.4f;
                physics.setWalkerVelocity(p.body, v);
            }
            int contents = map.contents(p.feet + Vec{0, .72f, 0});
            const auto liquid = rules.liquid(contents, p.aim.y, w.forward, p.input.swimUp,
                                             p.swimSuit >= unsigned(stepNo), stepNo);
            if (liquid[0]) {
                auto velocity = physics.walkerVelocity(p.body);
                velocity.y = liquid[1];
                physics.setWalkerVelocity(p.body, velocity);
                if (liquid[2] > 0) combat.harm(id, int(liquid[2]));
            }
        }
        physics.step(0);
        combat.step();
        for (auto& [id, p] : players)
            if (p.body && combat.alive(id)) {
                p.feet = vec(physics.characterFeet(p.body));
                if (map.name == "e1m1") {
                    const int contents = map.contents(p.feet + Vec{0, .72f, 0});
                    p.motion.grounded = physics.grounded(p.body);
                    p.motion.swimming = contents >= -5 && contents <= -3;
                    p.motion.verticalSpeed = physics.walkerVelocity(p.body).y;
                    p.motion.aimDistance = physics.solidDistance(xyz(p.feet + Vec{0, 1.75f, 0}), xyz(p.aim), 52);
                    updateFootsteps(id,p);
                }
                bool useEdge = p.input.use != p.use;
                p.use = p.input.use;
                auto shots = combat.fired(id);
                bool fired = shots != p.fired;
                p.fired = shots;
                if (useEdge || fired) {
                    auto start = p.feet + Vec{0, 1.75f, 0};
                    auto hit = physics.trace(xyz(start), xyz(start + p.aim * (useEdge ? 2.2f : 55.f)));
                    auto it = byBody.find(hit.entity);
                    if (it != byBody.end()) {
                        int i = it->second;
                        auto& e = map.entities[i];
                        auto& c = objects[i].type;
                        const int flags = int(e.number("spawnflags"));
                        const bool direct = e.get("targetname").empty();
                        if (rules.directUse(c.c_str(), flags, direct, e.number("health")))
                            use(i, id);
                    }
                }
                for (int i = 0; i < int(objects.size()); ++i)
                    interact(id, i);
                if (bossAwake && bossHits < 3 && stepNo % 115 == 0) {
                    auto source = map.entities[boss].origin + Vec{0, 4, 0};
                    auto aim = arena::unit(p.feet + Vec{0, 1, 0} - source);
                    combat.hazardMissile(source, aim * 12);
                }
            }
        if (!players.empty()) {
            auto f = combat.view(players.begin()->first);
            for (auto& e : f.enemies)
                if (e.hp == 0 && dead.insert(e.id).second)
                    fire(std::stoi(e.placementGuid), players.begin()->first, 0);
        }
    }
};
Campaign::Campaign(std::filesystem::path content, std::string initial) : content_(std::move(content)) {
    level_ = std::make_unique<Level>(readLevel(content_, initial), rune_);
}
Campaign::~Campaign() = default;
void Campaign::join(int id) {
    level_->join(id);
}
void Campaign::leave(int id) {
    level_->leave(id);
}
void Campaign::command(int id, Input in) {
    auto it = level_->players.find(id);
    if (it == level_->players.end())
        return;
    auto& w = in.walk;
    if (!std::isfinite(w.forward) || !std::isfinite(w.right) || !std::isfinite(w.pitch) ||
        !std::isfinite(w.yaw))
        return;
    w.forward = std::clamp(w.forward, -1.f, 1.f);
    w.right = std::clamp(w.right, -1.f, 1.f);
    w.pitch = std::clamp(w.pitch, -1.5f, 1.5f);
    if (unsigned(w.combat.weapon) > 3)
        return;
    it->second.input = in;
}
void Campaign::step() {
    ++tick_;
    if (finished_)
        return;
    level_->run();
    if (level_->change.empty())
        return;
    if (level_->change == level_->map.entities.front().get("ltech_demo_exit")) {
        finished_ = true;
        level_->say("LibreQuake demo complete");
        return;
    }
    if (level_->map.name == "e1m7" && level_->change == "start") {
        finished_ = true;
        level_->say("Episode complete - The Dimension of the Doomed");
        return;
    }
    auto next = std::make_unique<Level>(readLevel(content_, level_->change), rune_);
    for (auto& [id, p] : level_->players) {
        auto state = level_->combat.view(id).self;
        next->join(id, &state);
    }
    level_ = std::move(next);
    ++generation_;
}
Frame Campaign::view(int id) const {
    const auto& l = *level_;
    const auto& p = l.players.at(id);
    Frame f{l.map.name, l.map.entities[0].get("message")};
    f.tick = tick_;
    f.generation = generation_;
    f.player = id;
    f.turn = p.turn;
    f.yaw = p.yaw;
    f.pitch = p.pitch;
    f.eye = p.feet + Vec{0, 1.75f, 0};
    f.motion = p.motion;
    f.footsteps = l.footsteps;
    f.impacts = l.impacts;
    f.pickups = l.pickups;
    f.combat = l.combat.view(id);
    f.rune = rune_;
    f.finished = finished_;
    f.keys = l.keys;
    f.bossHits = l.bossHits;
    for (auto& o : l.objects) {
        f.offsets.push_back(o.offset);
        f.visible.push_back(o.shown);
    }
    for (auto& [pid, peer] : l.players)
        if (pid != id && l.combat.alive(pid))
            f.peers[pid] = peer.feet;
    if (l.messageUntil > l.stepNo || finished_)
        f.message = l.message;
    return f;
}
const Data& Campaign::data() const {
    return level_->map;
}
const Input& Campaign::input(int player) const { return level_->players.at(player).input; }
bool Campaign::overlapsPickup(Vec feet, size_t index) const {
    const auto& object = level_->objects.at(index);
    const auto delta = feet + Vec{0,.65f,0} - level_->map.entities.at(index).origin;
    return object.registeredPickup && level_->rules.registeredTouch(object.type.c_str(), object.scriptState, delta)[0] != 0;
}
void Campaign::relocate(int id, Vec feet) {
    level_->warp(id, feet);
}
} // namespace episode
