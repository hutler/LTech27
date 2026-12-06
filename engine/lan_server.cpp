#include "lan_wire.h"
#include "gameplay_wire.h"
#include "room_host.h"
#include "room_headless.h"
#include "wiPhysics.h"
#include "wiHelper.h"
#include <algorithm>
#include <cmath>
#include <thread>

namespace {
using namespace lan;
using namespace room;
struct Peer {
    pickup::PlayerId player{};
    pickup::ConnectionId connection{};
    Address address;
    std::string hello, session, resume;
    unsigned seq = 0, ack = 0, lastSeen = 0;
    pickup::Revision baseline = 0;
    std::string pending;
    bool accepted = false, sleeping = false;
};
class Dedicated {
  public:
    Dedicated(const RoomMap& map, Address bindTo, bool impaired, const std::filesystem::path& script, const std::filesystem::path& layout, bool syncUses,
              const RoomSave* checkpoint)
        : host(map, checkpoint, script, layout), socket(bindTo, impaired), syncUses_(syncUses), auditGameplay_(syncUses) {
        host.suspendPlayer(1);
    }
    RoomHost host;
    Socket socket;
    const std::string epoch = nonce();

    void receive() {
        socket.receive([&](Address from, const Json& j) {
            const auto type = j.at("type").get<std::string>();
            if (type == "hello") {
                join(from, j);
                return;
            }
            if (type != "input" || j.at("epoch") != epoch)
                return;
            auto it = peers.find(j.at("player").get<unsigned>());
            if (it == peers.end())
                return;
            auto& p = it->second;
            if (p.sleeping || !(p.address == from) || j.at("session") != p.session)
                return;
            const auto seq = j.at("seq").get<unsigned>();
            if (seq <= p.seq)
                return;
            const auto input = j.at("walk").get<std::array<float, 4>>();
            const auto number = j.at("action").get<unsigned>();
            const auto target = j.at("target").get<std::string>();
            if (target.size() > 36)
                return;
            room::WalkInput walk{input[0],input[1],input[2],input[3]};
            if(host.isArena() || host.hasGameplay()){
                const auto& combat=j.at("combat");
                const int weapon=combat.at(0).get<int>();
                if(weapon<0 || weapon>3)return;
                walk.combat={static_cast<arena::Weapon>(weapon),combat.at(1),combat.at(2),combat.at(3)};
            }
            host.setInput(p.player,walk);
            p.seq = seq;
            p.lastSeen = host.ticks();
            if (number == p.ack + 1 && p.pending.empty() && !target.empty())
                p.pending = target;
        });
    }

    void step() {
        for (auto it = peers.begin(); it != peers.end();) {
            auto& p = it->second;
            const auto idle = host.ticks() - p.lastSeen;
            if (idle >= room::tickRate * 300) {
                host.disconnect(p.connection);
                host.removePlayer(p.player);
                it = peers.erase(it);
                continue;
            }
            if (!p.sleeping && idle >= room::tickRate * 5) {
                host.suspendPlayer(p.player);
                p.sleeping = true;
            }
            ++it;
        }
        for (auto it = retiredHellos.begin(); it != retiredHellos.end();) {
            if (host.ticks() - it->second >= room::tickRate * 300)
                it = retiredHellos.erase(it);
            else
                ++it;
        }
        for (auto& [id, p] : peers)
            if (host.ticks() - p.lastSeen == 20) host.stopInput(id);
        host.simulate();
        // The LAN acceptance test delivers the two real queued use commands on one simulation tick.
        bool process = true;
        if (syncUses_) {
            process = peers.size()==2 && std::all_of(peers.begin(),peers.end(),[](const auto& entry){return !entry.second.pending.empty();});
            if (process) syncUses_=false;
        }
        for (auto& [id, p] : peers) {
            if (!process || p.pending.empty())
                continue;
            ++p.ack;
            p.accepted = false;
            if (p.pending == "door")
                p.accepted = host.openDoor(p.connection);
            else if (host.hasGameplay() && host.useGameplay(id,p.pending)) p.accepted=true;
            else {
                for (const auto& item : host.pickups())
                    if (item.placement.guid == p.pending) {
                        const auto reply = host.use(p.connection, {p.ack, item.id});
                        p.accepted = reply.toRequester.status == pickup::PickupStatus::Collected;
                        if (reply.toObservers)
                            events.push_back(*reply.toObservers);
                        break;
                    }
            }
            if (auditGameplay_) std::printf("use tick=%u player=%u target=%s accepted=%d\n",host.ticks(),id,p.pending.c_str(),int(p.accepted));
            p.pending.clear();
        }
        if (auditGameplay_ && !peers.empty()) {
            const auto frame=host.gameplayFrame(peers.begin()->first);
            if (host.ticks()%3==0) for (const auto& e:frame.placements) if (e.role==3) {
                Json sample={{"tick",host.ticks()},{"guid",e.guid},{"pos",e.origin},{"state",e.enemy},{"hp",e.hp}};
                std::printf("actor %s\n",sample.dump().c_str());
            }
            if (frame.shot[0]!=reportedShot_) {
                reportedShot_=frame.shot[0];
                for (const auto& actor:frame.placements) if (actor.id==frame.shot[2])
                    std::printf("shot serial=%d player=%d target=%s damage=%d hp=%d\n",
                        reportedShot_,frame.shot[1],actor.guid.c_str(),frame.shot[3],actor.hp);
            }
        }
        if (host.ticks() % 3 == 0)
            for (const auto& [id, p] : peers)
                if (host.ticks() - p.lastSeen < 300)
                    state(p);
    }

  private:
    bool syncUses_, auditGameplay_;
    int reportedShot_=0;
    std::map<unsigned, Peer> peers;
    std::vector<pickup::PickupEvent> events;
    std::map<std::string, unsigned> retiredHellos;

    void join(Address from, const Json& j) {
        const auto hello = j.at("hello").get<std::string>(), token = j.at("resume").get<std::string>();
        if (hello.size() != 36 || token.size() > 36 || retiredHellos.count(hello))
            return;
        auto found =
            std::find_if(peers.begin(), peers.end(), [&](const auto& kv) { return kv.second.hello == hello; });
        if (found != peers.end()) {
            auto& peer = found->second;
            if (peer.address == from) {
                if (peer.sleeping) {
                    host.disconnect(peer.connection);
                    peer.connection = host.join(peer.player).id;
                    peer.sleeping = false;
                }
                peer.lastSeen = host.ticks();
                welcome(peer);
            }
            return;
        }
        const bool sameWorld = j.at("epoch") == epoch;
        unsigned id = 0;
        if (!token.empty() && sameWorld) {
            for (const auto& kv : peers)
                if (kv.second.resume == token)
                    id = kv.first;
            if (!id)
                return;
        } else {
            if (peers.size() >= 16)
                return;
            for (id = 1; peers.count(id); ++id) {
            }
        }
        auto& p = peers[id];
        if (p.connection) {
            retiredHellos.emplace(p.hello, host.ticks());
            host.disconnect(p.connection);
        }
        const auto joined = host.join(id);
        p = {};
        p.player = id;
        p.connection = joined.id;
        p.address = from;
        p.hello = hello;
        p.session = nonce();
        p.resume = nonce();
        p.baseline = joined.initial.world.revision;
        p.lastSeen = host.ticks();
        welcome(p);
    }
    void welcome(const Peer& p) {
        socket.send(p.address, {{"type", "welcome"},
                                {"hello", p.hello},
                                {"session", p.session},
                                {"resume", p.resume},
                                {"epoch", epoch},
                                {"player", p.player},
                       {"map", host.stream()?host.stream()->world.id():host.isArena()?"arena":host.hasGameplay()?"gameplay-room":"test-room"}});
    }
    void state(const Peer& p) {
        const auto pose = host.pose();
        Json available = Json::array(), fx = Json::array(), players = Json::array();
        std::string focused;
        const auto focus = host.focus(p.player);
        const auto world = host.snapshot();
        for (const auto& item : host.pickups()) {
            if (world.items.count(item.id))
                available.push_back(item.placement.guid);
            if (focus == item.id)
                focused = item.placement.guid;
        }
        for (const auto& event : events)
            if (event.revision > p.baseline) {
                auto pos = event.item.position;
                fx.push_back({event.revision, {pos.x, pos.y, pos.z}});
            }
        for (const auto& [id, peer] : peers)
            if (host.ticks() - peer.lastSeen < 300)
                players.push_back({id, vector(host.eye(id))});
        Json patrol=nullptr;
        if (const auto* npc=host.patrol())
            patrol={{"guid",npc->guid},{"target",npc->target},{"feet",vector(npc->feet)},{"yaw",npc->yaw},
                    {"mode",npc->mode==room::PatrolMode::Walking ? "Walking" : "WaitingForDoor"}};
        Json packet={{"type", "state"},{"arena",host.isArena()?packArena(host.arenaFrame(p.player)):Json(nullptr)},
                                {"patrol",patrol},{"gameplay",host.hasGameplay()?Json(host.gameplayFrame(p.player)):Json(nullptr)},
                                {"epoch", epoch},
                                {"session", p.session},
                                {"tick", host.ticks()},
                                {"available", available},
                                {"players", players},
                                {"fx", fx},
                                {"focus", focused},
                                {"doorFocus", host.doorInReach(p.player)},
                                {"step", host.doorStep()},
                                {"box", vector(pose.box)},
                                {"boxQ", rotation(pose.boxRotation)},
                                {"door", vector(pose.door)},
                                {"doorQ", rotation(pose.doorRotation)},
                                {"eye", vector(host.eye(p.player))},
                                {"aim", vector(host.aim(p.player))},
                                {"battery", host.inventory(p.player).count(pickup::ItemKind::Battery)},
                                {"ack", p.ack},
                                {"accepted", p.accepted}};
        if (host.stream()) packet["submaps"]=host.stream()->world.ready();
        socket.send(p.address,packet);
    }
};
} // namespace

int main(int argc, char** argv) {
    try {
        std::string listen = "127.0.0.1:27888";
        std::filesystem::path portFile, stopFile, script, layout, savePath, worldFile;
        bool verifyStream=false;
        bool syncUses=false;
        auto map =
            std::filesystem::u8path(wi::helper::GetExecutablePath()).parent_path() / "maps/test-room.server.json";
        bool impaired = false, strictHeadless = false, verifyDoorBounds = false;
        for (int i = 1; i < argc; ++i) {
            const std::string flag = argv[i];
            if (flag == "--gameplay-room") layout=map.parent_path()/"test-room.gameplay.json";
            else if (flag == "--brush-room") worldFile=script::binaryDirectory()/"maps/BrushRoom/BrushRoom.ltmap";
            else if (flag == "--check-stream-collision") verifyStream=true;
            else if (flag == "--sync-gameplay-uses") syncUses=true;
            else if (flag == "--impaired")
                impaired = true;
            else if(flag=="--arena") map=map.parent_path()/"arena.server.json";
            else if (flag == "--check-door-bounds")
                verifyDoorBounds = true;
            else if (flag == "--check-headless")
                strictHeadless = true;
            else if (i + 1 == argc)
                return 2;
            else if (flag == "--listen")
                listen = argv[++i];
            else if (flag == "--world") worldFile=std::filesystem::absolute(std::filesystem::u8path(argv[++i]));
            else if (flag == "--load-room-save")
                savePath = std::filesystem::u8path(argv[++i]);
            else if (flag == "--room-script")
                script = std::filesystem::u8path(argv[++i]);
            else if (flag == "--map")
                map = std::filesystem::u8path(argv[++i]);
            else if (flag == "--port-file")
                portFile = std::filesystem::u8path(argv[++i]);
            else if (flag == "--stop-file")
                stopFile = std::filesystem::u8path(argv[++i]);
            else
                return 2;
        }
        wi::jobsystem::Initialize(4);
        wi::physics::Initialize();
        wi::physics::SetFrameRate(room::tickRate);
        wi::physics::SetInterpolationEnabled(false);
        {
            const auto roomMap = room::readManifest(map);
            std::optional<room::RoomSave> checkpoint;
            if (!savePath.empty()) {
                checkpoint = room::readSave(savePath, roomMap);
                if (!checkpoint->gameplay.empty() && layout.empty())
                    layout = map.parent_path() / "test-room.gameplay.json";
            }
            Dedicated server(roomMap, lan::address(listen), impaired, script, layout, syncUses,
                             checkpoint ? &*checkpoint : nullptr);
            if (!worldFile.empty()) server.host.streamWorld(worldFile);
            if (verifyStream && !server.host.stream()) throw std::runtime_error("Streaming check needs a world");
            bool missedBefore=false,hitAfter=false;
            const auto initialTick = server.host.ticks();
            unsigned checkedAtForty = 0, checkedAfter = 0;
            if (!portFile.empty())
                room::writeAtomic(portFile, std::to_string(server.socket.port()));
            std::printf("LTech27 UDP port %u, simulation 60 Hz, snapshots 20 Hz\n", server.socket.port());
            std::fflush(stdout);
            auto start = lan::Clock::now();
            while (stopFile.empty() || !std::filesystem::exists(stopFile)) {
                server.receive();
                server.step();
                if (verifyStream) {
                    const auto& stream=*server.host.stream();
                    const auto hit=stream.ray({1.5f,2.7f,-2.f},{1.5f,1.55f,-2.f});
                    if (stream.world.state("West")==0 && stream.world.state("Main")==2) {
                        if (hit.hit) throw std::runtime_error("Unexpected collider before trigger");
                        missedBefore=true;
                    }
                    if (stream.world.state("West")==2 && !hitAfter) {
                        const float top=hit.point.y;
                        if (!missedBefore || hit.guid!="e67ca9c8-4cf5-4851-a2a9-52108518c423" || std::abs(top-2.25f)>.005f ||
                            stream.ray({2.1f,2.7f,-2.f},{2.1f,1.55f,-2.f}).hit)
                            throw std::runtime_error("Stream collider disagrees with authored bounds");
                        std::printf("stream collision miss-before hit-after guid=%s y=%.3f tick=%u\n",hit.guid.c_str(),top,server.host.ticks());
                        hitAfter=true;
                    }
                }
                if (verifyDoorBounds) {
                    const float phase = server.host.doorStep();
                    if (phase >= room::doorCheckpointTick && phase <= room::doorCheckpointTick + 5) {
                        const auto& door = roomMap.first("Door");
                        const float center = door.position.x + door.travel * phase / room::doorTravelTicks;
                        if (std::abs(server.host.pose().door.x - center) > .0002f)
                            throw std::runtime_error("Door pose differs from authoritative phase");
                        for (float side : {-1.f, 1.f}) {
                            if (!server.host.rayHitsDoor(center + side * (door.half.x - .04f)) ||
                                server.host.rayHitsDoor(center + side * (door.half.x + .04f)))
                                throw std::runtime_error("Door collision differs from authoritative phase");
                        }
                        if (phase == room::doorCheckpointTick) ++checkedAtForty;
                        else ++checkedAfter;
                    }
                }
                if (!room::headless(!strictHeadless))
                    throw std::runtime_error("Dedicated server created a window or graphics device");
                std::this_thread::sleep_until(
                    start + std::chrono::microseconds(uint64_t(server.host.ticks() - initialTick) * 1000000 / room::tickRate));
            }
            if (verifyDoorBounds) {
                if (!checkedAtForty || !checkedAfter) throw std::runtime_error("Door collision check missed transition");
                std::printf("Door edge rays passed: checkpoint=%u ticks, moving=%u ticks\n", checkedAtForty, checkedAfter);
            }
            if (verifyStream && !hitAfter) throw std::runtime_error("No streamed collider observed");
            std::printf("ticks=%u dropped=%u duplicated=%u reordered=%u\n", server.host.ticks(),
                        server.socket.drops, server.socket.duplicates, server.socket.reordered);
        }
        wi::jobsystem::ShutDown();
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
