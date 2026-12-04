#include "arena_view.h"
#include <cmath>
#include <cstring>
#include <set>
namespace {
using namespace DirectX;
using namespace wi::scene;
using Entity = wi::ecs::Entity;
using Color = XMFLOAT4;
const Color iron{.14f, .20f, .22f, 1}, trim{.42f, .51f, .53f, 1}, amber{.94f, .48f, .10f, 1},
    blue{.12f, .75f, .98f, 1};
Entity empty(Scene& scene, const char* name) {
    auto id = wi::ecs::CreateEntity();
    scene.names.Create(id).name = name;
    scene.transforms.Create(id);
    return id;
}
Entity cube(Scene& scene, const char* name, Color color) {
    auto e = scene.Entity_CreateCube(name);
    scene.materials.GetComponent(e)->SetBaseColor(color);
    return e;
}
Entity part(Scene& scene, Entity root, const char* name, XMFLOAT3 center, XMFLOAT3 half, Color color) {
    auto e = cube(scene, name, color);
    auto* t = scene.transforms.GetComponent(e);
    t->Scale(half);
    t->Translate(center);
    t->UpdateTransform();
    scene.Component_Attach(e, root, true);
    return e;
}
void pose(Scene& scene, Entity e, XMFLOAT3 p, XMFLOAT4 q, XMFLOAT3 scale = {1, 1, 1}) {
    auto* t = scene.transforms.GetComponent(e);
    t->translation_local = p;
    t->rotation_local = q;
    t->scale_local = scale;
    t->SetDirty();
    t->UpdateTransform();
}
XMFLOAT4 yaw(float r) {
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), r));
    return q;
}
XMFLOAT3 xyz(arena::Vec p) { return {p.x, p.y, p.z}; }
void sound(wi::audio::Sound& clip, wi::audio::SoundInstance& voice, int kind) {
    // Synthesized arcade cues, generated as mono PCM.
    constexpr int rate = 22050;
    const int n = rate * (kind == 1 ? 7 : 18) / 100;
    std::vector<uint8_t> bytes(44 + n * 2);
    auto word = [&](size_t o, uint32_t v, int len) {
        for (int i = 0; i < len; ++i)
            bytes[o + i] = uint8_t(v >> (8 * i));
    };
    std::memcpy(bytes.data(), "RIFF", 4);
    word(4, uint32_t(bytes.size() - 8), 4);
    std::memcpy(bytes.data() + 8, "WAVEfmt ", 8);
    word(16, 16, 4);
    word(20, 1, 2);
    word(22, 1, 2);
    word(24, rate, 4);
    word(28, rate * 2, 4);
    word(32, 2, 2);
    word(34, 16, 2);
    std::memcpy(bytes.data() + 36, "data", 4);
    word(40, n * 2, 4);
    unsigned seed = 1337;
    float phase = 0;
    for (int i = 0; i < n; ++i) {
        const float u = float(i) / n;
        seed = 1664525u * seed + 1013904223u;
        phase += 6.283185f * ((kind == 1 ? 900.f : 210.f) + (1 - u) * (kind + 1) * 94) / rate;
        const float noise = float(seed >> 16) / 32768.f - 1;
        const auto v = int16_t((std::sin(phase) * .6f + noise * .4f) * std::min(1.f, i / 35.f) *
                               std::exp(-5 * u) * 13500);
        word(44 + i * 2, uint16_t(v), 2);
    }
    if (wi::audio::CreateSound(bytes.data(), bytes.size(), &clip) &&
        wi::audio::CreateSoundInstance(&clip, &voice))
        wi::audio::SetVolume(.45f, &voice);
}
} // namespace
void ArenaView::load(Scene& s) {
    for (int i = 0; i < 4; ++i) {
        auto& m = guns_[i];
        m.root = empty(s, "First person weapon");
        auto add = [&](const char* n, XMFLOAT3 c, XMFLOAT3 h, Color col) {
            m.parts.push_back(part(s, m.root, n, c, h, col));
        };
        add("Grip", {0, -.045f, .03f}, {.031f, .058f, .045f}, iron);
        add("Receiver", {0, 0, .06f}, {.052f, .047f, .095f}, trim);
        if (i == 0) {
            for (float x : {-.03f, .03f})
                add("Twin bore", {x, .027f, .20f}, {.022f, .023f, .115f}, iron);
            add("Pump", {0, -.016f, .17f}, {.057f, .02f, .064f}, amber);
        }
        if (i == 1) {
            for (float x : {-.035f, .035f})
                add("Injector", {x, .016f, .19f}, {.017f, .025f, .09f}, blue);
            add("Magazine", {-.06f, 0, .06f}, {.027f, .047f, .07f}, iron);
        }
        if (i == 2) {
            add("Drum", {0, -.009f, .12f}, {.082f, .064f, .067f}, amber);
            add("Launch cup", {0, .025f, .235f}, {.051f, .048f, .07f}, iron);
        }
        if (i == 3) {
            add("Launch tube", {0, .035f, .17f}, {.064f, .058f, .15f}, iron);
            add("Muzzle band", {0, .035f, .293f}, {.068f, .061f, .025f}, amber);
            add("Sight", {.055f, .1f, .09f}, {.008f, .025f, .018f}, blue);
        }
        sound(sounds_[i], voices_[i], i);
    }
}
bool ArenaView::matches(const Scene& scene, const arena::Frame& frame) const {
    for (const auto& e : frame.enemies) {
        const auto it = monsters_.find(e.id);
        if (it == monsters_.end())
            return false;
        const auto p = scene.transforms.GetComponent(it->second.root)->GetPosition();
        if (std::hypot(p.x - e.feet.x, p.z - e.feet.z) > .002f ||
            scene.objects.GetComponent(it->second.parts.front())->IsRenderable() != (e.hp > 0))
            return false;
    }
    return scene.objects.GetComponent(guns_[int(frame.self.weapon)].parts.front())->IsRenderable() ==
           (frame.self.hp > 0);
}
void ArenaView::update(Scene& s, const arena::Frame& frame, const CameraComponent& camera, unsigned tick) {
    const int equipped = int(frame.self.weapon);
    if (initialized_ && frame.self.fired > lastFire_) {
        flashAt_ = tick;
        auto& voice = voices_[equipped];
        if (voice.IsValid()) {
            wi::audio::Stop(&voice);
            wi::audio::Play(&voice);
        }
    }
    initialized_ = true;
    lastFire_ = frame.self.fired;
    const auto f = XMVector3Normalize(XMLoadFloat3(&camera.At));
    const auto r = XMVector3Normalize(XMVector3Cross(XMVectorSet(0, 1, 0, 0), f));
    const auto u = XMVector3Cross(f, r);
    XMFLOAT4 gunQ;
    XMStoreFloat4(&gunQ, XMQuaternionRotationMatrix(XMMATRIX(r, u, f, XMVectorSet(0, 0, 0, 1))));
    XMFLOAT3 gunPos;
    const float recoil =
        flashAt_ && tick >= flashAt_ ? std::max(0.f, 1.f - (tick - flashAt_) / 8.f) * .07f : 0;
    XMStoreFloat3(&gunPos, XMLoadFloat3(&camera.Eye) + r * .14f - u * .14f + f * (.36f - recoil));
    for (int i = 0; i < 4; ++i) {
        for (auto e : guns_[i].parts)
            s.objects.GetComponent(e)->SetRenderable(i == equipped && frame.self.hp > 0);
        if (i == equipped)
            pose(s, guns_[i].root, gunPos, gunQ);
    }
    for (const auto& e : frame.enemies) {
        auto& m = monsters_[e.id];
        const bool grunt = e.kind == arena::Species::Grunt, ogre = e.kind == arena::Species::Ogre;
        const float k = grunt ? .88f : ogre ? 1.13f : 1.40f;
        const Color skin = grunt  ? Color{.34f, .45f, .34f, 1}
                           : ogre ? Color{.58f, .27f, .15f, 1}
                                  : Color{.76f, .79f, .70f, 1};
        if (!m.root) {
            m.root = empty(s, grunt ? "Grunt" : ogre ? "Ogre" : "Shambler");
            auto add = [&](const char* n, XMFLOAT3 c, XMFLOAT3 h, Color col) {
                m.parts.push_back(part(s, m.root, n, c, h, col));
            };
            for (float x : {-.17f, .17f})
                add("Boot", {x, .31f, 0}, {.13f, .31f, .17f}, iron);
            add("Torso", {0, .99f, 0}, {grunt ? .27f : .36f, .42f, .21f}, skin);
            add("Mantle", {0, 1.31f, -.015f}, {grunt ? .31f : .44f, .13f, .23f}, ogre ? iron : skin);
            add("Head", {0, 1.64f, 0}, {.21f, .22f, .19f}, grunt ? iron : skin);
            add("Eyes", {0, 1.68f, .196f}, {.146f, .041f, .018f}, grunt ? amber : blue);
            for (float x : {-.41f, .41f})
                add("Forearm", {x, 1.0f, .10f}, {.12f, .31f, .11f}, skin);
            if (grunt)
                add("Blaster", {.31f, 1.00f, .32f}, {.09f, .09f, .30f}, iron);
            else if (ogre)
                add("Mortar drum", {.46f, .95f, .30f}, {.18f, .19f, .22f}, amber);
            else
                for (float x : {-.42f, .42f})
                    add("Arc claw", {x, .60f, .18f}, {.09f, .18f, .12f}, blue);
        }
        for (auto p : m.parts)
            s.objects.GetComponent(p)->SetRenderable(e.hp > 0);
        const float stride = e.intent == arena::Intent::Pursue ? .035f * std::abs(std::sin(tick * .13f)) : 0;
        auto position = xyz(e.feet);
        position.y += stride;
        pose(s, m.root, position, yaw(e.yaw), {k, k, k});
        s.materials.GetComponent(m.parts[5])
            ->SetBaseColor(e.intent == arena::Intent::Windup ? Color{1, .12f, .1f, 1} : blue);
    }
    std::set<unsigned> live;
    auto visual = [&](unsigned id, Color c) {
        live.insert(id);
        auto& e = effects_[id];
        if (!e)
            e = cube(s, "Arena effect", c);
        return e;
    };
    for (const auto& shot : frame.shots) {
        const bool nail = shot.kind == arena::Missile::Nail;
        const float size = nail ? .016f : shot.kind == arena::Missile::Grenade ? .11f : .13f;
        pose(s, visual(shot.id, nail ? blue : amber), xyz(shot.position), yaw(0), {size, size, size});
    }
    for (const auto& fx : frame.effects) {
        auto a = xyz(fx.from), b = xyz(fx.to);
        const auto delta = XMLoadFloat3(&b) - XMLoadFloat3(&a);
        const float distance = XMVectorGetX(XMVector3Length(delta));
        bool beam = fx.kind == arena::Effect::Tracer || fx.kind == arena::Effect::Lightning;
        const float size = fx.kind == arena::Effect::Explosion ? .6f : .09f;
        auto e = visual(fx.id, fx.kind == arena::Effect::Lightning ? blue : amber);
        if (beam && distance > .001f) {
            XMFLOAT3 mid;
            XMStoreFloat3(&mid, (XMLoadFloat3(&a) + XMLoadFloat3(&b)) * .5f);
            XMFLOAT4 q;
            XMStoreFloat4(&q, XMQuaternionRotationRollPitchYaw(
                                  -std::asin(std::clamp((b.y - a.y) / distance, -1.f, 1.f)),
                                  std::atan2(b.x - a.x, b.z - a.z), 0));
            const float width = fx.kind == arena::Effect::Lightning ? .035f : .008f;
            pose(s, e, mid, q, {width, width, distance * .5f});
        } else
            pose(s, e, b, yaw(0), {size, size, size});
    }
    for (auto it = effects_.begin(); it != effects_.end();)
        if (!live.count(it->first)) {
            s.Entity_Remove(it->second);
            it = effects_.erase(it);
        } else
            ++it;
}
