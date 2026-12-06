#include "lan_wire.h"
#include "gameplay_wire.h"
#include "types.hpp"
#include <utility>

namespace lan {
struct Client::Impl {
    Address server;
    bool impaired;
    bool arenaMode, gameplayMode;
    std::string worldId;
    std::unique_ptr<Socket> socket;
    std::string hello, session, resume, epoch, pending;
    unsigned player = 0, seq = 0, action = 0;
    pickup::Revision lastEffect = 0;
    std::optional<Frame> frame;
    std::vector<DirectX::XMFLOAT3> sounds;
    Clock::time_point lastSent{}, lastReceived{}, lastHello{};

    Impl(const std::string& endpoint, bool loss,bool arena,bool gameplay,std::string world) : server(address(endpoint)), impaired(loss),arenaMode(arena),gameplayMode(gameplay),worldId(std::move(world)) { reconnect(); }
    void reconnect() {
        socket = std::make_unique<Socket>(address("0.0.0.0:0"), impaired);
        hello = nonce();
        session.clear();
        pending.clear();
        frame.reset();
        sounds.clear();
        seq = action = 0;
        lastEffect = 0;
        lastSent = lastHello = lastReceived = {};
    }
    void receive(const Json& j) {
        if (j.at("type") == "welcome") {
            if (j.at("hello") != hello)
                return;
            if (j.at("map") != (worldId.empty() ? (arenaMode?"arena":gameplayMode?"gameplay-room":"test-room") : worldId)) throw std::runtime_error("Server map differs from selected client mode");
            const auto next = j.at("session").get<std::string>();
            if (!session.empty())
                return;
            session = next;
            epoch = j.at("epoch");
            resume = j.at("resume");
            player = j.at("player");
            frame.reset();
            sounds.clear();
            lastEffect = 0;
            seq = action = 0;
            pending.clear();
            lastReceived = Clock::now();
            return;
        }
        if (session.empty() || j.at("type") != "state" || j.at("epoch") != epoch || j.at("session") != session)
            return;
        const auto tick = j.at("tick").get<unsigned>();
        if (frame && tick <= frame->tick)
            return;
        Frame f;
        if (!worldId.empty()) f.submaps=j.at("submaps").get<decltype(f.submaps)>();
        f.tick = tick;
        f.player = player;
        f.doorStep = j.at("step");
        f.batteries = j.at("battery");
        f.acknowledged = j.at("ack");
        f.accepted = j.at("accepted");
        f.doorFocused = j.at("doorFocus");
        f.focus = j.at("focus");
        f.available = j.at("available").get<std::set<std::string>>();
        f.eye = vector(j.at("eye"));
        f.aim = vector(j.at("aim"));
        f.pose = {vector(j.at("box")), vector(j.at("door")), rotation(j.at("boxQ")), rotation(j.at("doorQ"))};
        if(gameplayMode) f.gameplay=j.at("gameplay").get<gameplay::Frame>();
        if(arenaMode) f.arena=unpackArena(j.at("arena"));
        if (auto it=j.find("patrol"); it!=j.end() && !it->is_null()) {
            room::PatrolView npc;
            npc.guid=it->at("guid"); npc.target=it->at("target");
            npc.feet=vector(it->at("feet")); npc.yaw=it->at("yaw");
            const auto& mode=it->at("mode");
            if (mode=="WaitingForDoor") npc.mode=room::PatrolMode::WaitingForDoor;
            else if (mode!="Walking") return;
            f.patrol=std::move(npc);
        }
        for (const auto& entry : j.at("players"))
            f.players.emplace(entry.at(0).get<unsigned>(), vector(entry.at(1)));
        for (const auto& entry : j.at("fx")) {
            const auto rev = entry.at(0).get<pickup::Revision>();
            if (rev <= lastEffect)
                continue;
            sounds.push_back(vector(entry.at(1)));
            lastEffect = rev;
        }
        if (f.acknowledged == action)
            pending.clear();
        frame = std::move(f);
        lastReceived = Clock::now();
    }
    void update(room::WalkInput input) {
        const bool hadFrame = frame.has_value();
        socket->receive([&](Address from, const Json& j) {
            if (from == server)
                receive(j);
        });
        const auto now = Clock::now();
        if (!session.empty() && now - lastReceived > std::chrono::seconds(3))
            reconnect();
        if (session.empty()) {
            if (now - lastHello >= std::chrono::milliseconds(200)) {
                socket->send(server, {{"type", "hello"}, {"hello", hello}, {"resume", resume}, {"epoch", epoch}});
                lastHello = now;
            }
        }
        if (!hadFrame || !frame || now - lastSent < std::chrono::milliseconds(16))
            return;
        socket->send(server, {{"type", "input"},{"combat",{int(input.combat.weapon),input.combat.fire,input.combat.press,input.combat.jump}},
                              {"player", player},
                              {"session", session},
                              {"epoch", epoch},
                              {"seq", ++seq},
                              {"walk", {input.forward, input.right, input.yaw, input.pitch}},
                              {"action", action},
                              {"target", pending}});
        lastSent = now;
    }
};
Client::Client(const std::string& addr, bool impaired,bool arenaMode,bool gameplayMode,std::string worldId) : impl_(std::make_unique<Impl>(addr, impaired,arenaMode,gameplayMode,std::move(worldId))) {}
Client::~Client() = default;
void Client::update(room::WalkInput input) { impl_->update(input); }
void Client::interact(const std::string& guid) {
    if (!impl_->frame || guid.empty() || !impl_->pending.empty())
        return;
    ++impl_->action;
    impl_->pending = guid;
}
void Client::reconnect() { impl_->reconnect(); }
const Frame* Client::frame() const { return impl_->frame ? &*impl_->frame : nullptr; }
std::vector<DirectX::XMFLOAT3> Client::takeSounds() { return std::exchange(impl_->sounds, {}); }
const std::string& Client::epoch() const { return impl_->epoch; }
} // namespace lan
