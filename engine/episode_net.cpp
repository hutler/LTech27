#include "lan_wire.h"
#include "episode_net.h"
#include <algorithm>
namespace episode {
namespace {
using lan::Json;
Json point(arena::Vec p) { return {p.x, p.y, p.z}; }
arena::Vec point(const Json& j) {
    auto a = j.get<std::array<float, 3>>();
    return {a[0], a[1], a[2]};
}
Json pack(const Frame& f) {
    Json offsets = Json::array(), hidden = Json::array(), others = Json::array(), steps = Json::array();
    for (size_t i = 0; i < f.visible.size(); ++i) {
        if (!f.visible[i])
            hidden.push_back(i);
        auto v = f.offsets[i];
        if (v.x || v.y || v.z)
            offsets.push_back({i, point(v)});
    }
    for (auto& [id, feet] : f.peers)
        others.push_back({id, point(feet)});
    for (const auto& s : f.footsteps)
        steps.push_back({s.id,s.tick,s.player,int(s.surface),int(s.action),point(s.point),s.variant});
    Json impacts = Json::array();
    for (const auto& e : f.impacts)
        impacts.push_back({e.id,e.tick,e.player,int(e.weapon),int(e.surface),point(e.point),point(e.normal)});
    Json pickups = Json::array();
    for (const auto& p : f.pickups) pickups.push_back({p.index,p.key,p.classname,p.model,point(p.origin)});
    return {f.level,          f.title, f.message,  f.tick,       f.generation,
            f.turn,           f.yaw,   f.pitch,    f.player,     f.keys,
            f.bossHits,       f.rune,  f.finished, point(f.eye), lan::packArena(f.combat),
            f.visible.size(), offsets, hidden,     others,
            {f.motion.grounded, f.motion.swimming, f.motion.verticalSpeed, f.motion.aimDistance}, steps, impacts, pickups};
}
Frame unpack(const Json& j) {
    Frame f;
    f.level = j.at(0);
    if (!isLevel(f.level))
        throw std::out_of_range("level");
    f.title = j.at(1);
    f.message = j.at(2);
    f.tick = j.at(3);
    f.generation = j.at(4);
    f.turn = j.at(5);
    f.yaw = j.at(6);
    f.pitch = j.at(7);
    f.player = j.at(8);
    f.keys = j.at(9);
    f.bossHits = j.at(10);
    f.rune = j.at(11);
    f.finished = j.at(12);
    f.eye = point(j.at(13));
    f.combat = lan::unpackArena(j.at(14));
    auto n = j.at(15).get<size_t>();
    if (n > 8192)
        throw std::out_of_range("entity count");
    f.visible.assign(n, true);
    f.offsets.resize(n);
    for (auto& item : j.at(16))
        f.offsets.at(item.at(0).get<size_t>()) = point(item.at(1));
    for (auto& item : j.at(17))
        f.visible.at(item.get<size_t>()) = false;
    for (auto& item : j.at(18))
        f.peers.emplace(item.at(0).get<int>(), point(item.at(1)));
    if (j.size() > 19) {
        const auto& m = j.at(19);
        f.motion = {m.at(0), m.at(1), m.at(2), m.at(3)};
    }
    if (j.size() > 20) {
        const auto& steps = j.at(20);
        if (steps.size() > 128) throw std::out_of_range("footstep count");
        for (const auto& s : steps) {
            const auto material = s.at(3).get<unsigned>(), action = s.at(4).get<unsigned>(), variant = s.at(6).get<unsigned>();
            if (material > unsigned(Surface::Slime) || action > unsigned(FootAction::Exit) || variant >= 3)
                throw std::out_of_range("footstep");
            f.footsteps.push_back({s.at(0),s.at(1),s.at(2),Surface(material),FootAction(action),point(s.at(5)),variant});
        }
    }
    if (j.size() > 21) {
        const auto& impacts = j.at(21);
        if (impacts.size() > 1024) throw std::out_of_range("impact count");
        for (const auto& e : impacts) {
            const auto weapon = e.at(3).get<unsigned>(), surface = e.at(4).get<unsigned>();
            if (weapon > unsigned(arena::Weapon::Nailgun) || surface == 0 || surface > unsigned(Surface::Slime))
                throw std::out_of_range("weapon impact");
            f.impacts.push_back({e.at(0),e.at(1),e.at(2),arena::Weapon(weapon),Surface(surface),point(e.at(5)),point(e.at(6))});
        }
    }
    if (j.size() > 22) {
        const auto& pickups = j.at(22);
        if (!pickups.is_array() || pickups.size() > n) throw std::out_of_range("pickup count");
        for (const auto& p : pickups) {
            const auto index = p.at(0).get<size_t>();
            if (index >= n || (!f.pickups.empty() && index <= f.pickups.back().index)) throw std::out_of_range("pickup index");
            f.pickups.push_back({index,p.at(1),p.at(2),p.at(3),point(p.at(4))});
        }
    }
    return f;
}
} // namespace
struct Server::Impl {
    Campaign& game;
    lan::Socket sock;
    unsigned tick = 0;
    struct Peer {
        lan::Address address;
        std::string hello, token;
        unsigned seq = 0, seen = 0;
        Input input{};
    };
    std::map<int, Peer> peers;
    Impl(Campaign& c, const std::string& a) : game(c), sock(lan::address(a), false) {}
    void receive(lan::Address from, const Json& j) {
        if (j.value("game", std::string{}) != "ltech.e1")
            return;
        if (j.at("type") == "hello") {
            auto h = j.at("id").get<std::string>();
            if (h.size() != 36)
                return;
            int id = 0;
            for (auto& [i, p] : peers)
                if (p.hello == h && p.address == from) {
                    id = i;
                    break;
                }
            if (!id) {
                if (peers.size() >= 4)
                    return;
                for (id = 1; peers.count(id); ++id) {
                }
                game.join(id);
                peers[id] = {from, h, lan::nonce()};
            }
            auto& p = peers.at(id);
            p.seen = tick;
            sock.send(
                from,
                {{"game", "ltech.e1"}, {"type", "welcome"}, {"hello", h}, {"id", id}, {"token", p.token}});
            return;
        }
        if (j.at("type") != "input")
            return;
        int id = j.at("id");
        auto it = peers.find(id);
        if (it == peers.end())
            return;
        auto& p = it->second;
        if (!(p.address == from) || j.at("token") != p.token)
            return;
        unsigned seq = j.at("seq");
        if (seq <= p.seq)
            return;
        auto& w = j.at("walk");
        auto& a = j.at("combat");
        Input in;
        in.walk = {w.at(0),
                   w.at(1),
                   w.at(2),
                   w.at(3),
                   {static_cast<arena::Weapon>(a.at(0).get<int>()), a.at(1), a.at(2), a.at(3)}};
        in.use = a.at(4);
        in.swimUp = a.at(5);
        p.seen = tick;
        p.seq = seq;
        const auto frame = game.view(id);
        if (j.at("gen") == frame.generation && j.at("turn") == frame.turn) {
            p.input = in;
            game.command(id, in);
        }
    }
    void step() {
        ++tick;
        sock.receive([&](lan::Address a, const Json& j) { receive(a, j); });
        for (auto it = peers.begin(); it != peers.end();) {
            auto& p = it->second;
            if (tick - p.seen > 600) {
                game.leave(it->first);
                it = peers.erase(it);
                continue;
            }
            if (tick - p.seen == 24) {
                p.input.walk.forward = p.input.walk.right = 0;
                p.input.walk.combat.fire = false;
                p.input.swimUp = false;
                game.command(it->first, p.input);
            }
            ++it;
        }
        game.step();
        if (tick % 3)
            return;
        for (auto& [id, p] : peers) {
            auto f = game.view(id);
            auto bytes = pack(f).dump();
            constexpr size_t chunk = 960;
            auto total = (bytes.size() + chunk - 1) / chunk;
            for (size_t n = 0; n < total; ++n)
                sock.send(p.address, {{"game", "ltech.e1"},
                                      {"type", "frame"},
                                      {"token", p.token},
                                      {"t", tick},
                                      {"i", n},
                                      {"n", total},
                                      {"d", bytes.substr(n * chunk, chunk)}});
        }
    }
};
Server::Server(Campaign& c, const std::string& a) : impl_(std::make_unique<Impl>(c, a)) {}
Server::~Server() = default;
unsigned Server::port() const { return impl_->sock.port(); }
size_t Server::clients() const { return impl_->peers.size(); }
void Server::step() { impl_->step(); }
struct Remote::Impl {
    lan::Address address;
    lan::Socket sock;
    std::string hello = lan::nonce(), token;
    int id = 0;
    unsigned seq = 0;
    std::optional<Frame> frame;
    using Clock = lan::Clock;
    Clock::time_point last{}, seen{};
    std::map<unsigned, std::vector<std::string>> pending;
    explicit Impl(const std::string& a) : address(lan::address(a)), sock(lan::address("0.0.0.0:0"), false) {}
    void update(Input in) {
        sock.receive([&](lan::Address a, const Json& j) {
            if (!(a == address) || j.value("game", std::string{}) != "ltech.e1")
                return;
            if (j.at("type") == "welcome") {
                if (j.at("hello") != hello)
                    return;
                token = j.at("token");
                id = j.at("id");
                seen = Clock::now();
                return;
            }
            if (token.empty() || j.at("type") != "frame" || j.at("token") != token)
                return;
            unsigned t = j.at("t"), n = j.at("n"), i = j.at("i");
            if ((frame && t <= frame->tick) || !n || n > 192 || i >= n)
                return;
            if (pending.size() >= 6 && !pending.count(t))
                pending.erase(pending.begin());
            auto& pieces = pending[t];
            if (pieces.empty())
                pieces.resize(n);
            if (pieces.size() != n)
                return;
            pieces[i] = j.at("d").get<std::string>();
            if (std::any_of(pieces.begin(), pieces.end(), [](auto& s) { return s.empty(); }))
                return;
            std::string all;
            for (auto& s : pieces)
                all += s;
            auto decoded = unpack(Json::parse(all));
            if (decoded.tick != t || decoded.player != id)
                return;
            frame = std::move(decoded);
            pending.erase(pending.begin(), pending.upper_bound(t));
            seen = Clock::now();
        });
        auto now = Clock::now();
        if (!token.empty() && now - seen > std::chrono::seconds(5)) {
            hello = lan::nonce();
            token.clear();
            frame.reset();
            pending.clear();
            seq = 0;
        }
        if (token.empty()) {
            if (now - last < std::chrono::milliseconds(200))
                return;
            last = now;
            sock.send(address, {{"game", "ltech.e1"}, {"type", "hello"}, {"id", hello}});
            return;
        }
        if (!frame || now - last < std::chrono::milliseconds(15))
            return;
        last = now;
        auto& w = in.walk;
        auto& c = w.combat;
        sock.send(address, {{"game", "ltech.e1"},
                            {"type", "input"},
                            {"id", id},
                            {"seq", ++seq},
                            {"token", token},
                            {"gen", frame->generation},
                            {"turn", frame->turn},
                            {"walk", {w.forward, w.right, w.yaw, w.pitch}},
                            {"combat", {int(c.weapon), c.fire, c.press, c.jump, in.use, in.swimUp}}});
    }
};
Remote::Remote(const std::string& a) : impl_(std::make_unique<Impl>(a)) {}
Remote::~Remote() = default;
void Remote::update(Input in) { impl_->update(in); }
const Frame* Remote::view() const { return impl_->frame ? &*impl_->frame : nullptr; }
} // namespace episode
