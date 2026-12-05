#include "episode_enemy_fx.h"
#include "arena/world.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace episode {
namespace {
using namespace wi::scene;
using Cue = arena::AttackCue;
struct Profile {
    const char* sample;
    wi::Color color;
    float size, life;
    int amount;
    bool contact, glow;
};
const Profile profiles[] = {
    {},
    {"dog/dattack1.wav", {192,215,220}, .027f,.19f,9,true,false},
    {"soldier/sattck1.wav", {255,186,74}, .085f,.095f,12,false,true},
    {"ogre/ogsawatk.wav", {255,167,61}, .042f,.24f,18,true,true},
    {"weapons/grenade.wav", {255,166,86}, .10f,.16f,10,false,true},
    {"shambler/sattck1.wav", {143,190,255}, .072f,.21f,19,false,true},
    {"knight/sword1.wav", {226,210,174}, .031f,.16f,10,true,true},
    {"wizard/wattack.wav", {116,247,143}, .082f,.27f,12,false,true},
    {"demon/dhit2.wav", {139,91,67}, .049f,.22f,12,true,false},
    {"zombie/z_shot1.wav", {138,91,71}, .054f,.28f,9,false,false},
    {"boss1/throw.wav", {255,117,43}, .16f,.32f,24,false,true},
};
static_assert(std::size(profiles) == size_t(Cue::BossThrow) + 1);
DirectX::XMFLOAT3 xyz(arena::Vec p) { return {p.x,p.y,p.z}; }
}

void EnemyAttackEffects::load(Scene& scene, const std::filesystem::path& audio) {
    constexpr int side = 32;
    std::array<wi::Color, side * side> pixels;
    for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
        const float radius = std::hypot((x+.5f)*2/side-1, (y+.5f)*2/side-1);
        pixels[y*side+x] = wi::Color(255,255,255,uint8_t(255*std::clamp((1-radius)*2,0.f,1.f)));
    }
    wi::graphics::Texture soft;
    if (!wi::texturehelper::CreateTexture(soft, pixels.data(), side, side))
        throw std::runtime_error("Could not create enemy particle texture");
    for (size_t i = 1; i < count; ++i) {
        const auto& p = profiles[i];
        wi::audio::CreateSound((audio / p.sample).u8string(), &sounds[i]);
        const auto id = emitters[i] = scene.Entity_CreateEmitter(p.sample, {});
        auto& m = *scene.materials.GetComponent(id);
        m.userBlendMode = p.glow ? wi::enums::BLENDMODE_ADDITIVE : wi::enums::BLENDMODE_ALPHA;
        m.textures[MaterialComponent::BASECOLORMAP].resource.SetTexture(soft);
        auto& e = *scene.emitters.GetComponent(id);
        e.SetMaxParticleCount(256);
        e.count = 0;
        e.life = p.life;
        e.random_life = .3f;
        e.size = p.size;
        e.gravity = {0,p.glow ? -.4f : -3.2f,0};
        e.random_factor = 1.8f;
        e.normal_factor = p.glow ? 1.65f : 1.1f;
        e.scaleY = p.contact ? 1.8f : 1;
        e.SetOpacityCurveControl(0, .35f);
    }
}

void EnemyAttackEffects::update(Scene& scene, const CameraComponent& camera,
                                const std::vector<arena::EffectView>& effects) {
    stats.playedMask |= voices.update(camera);
    for (const auto& event : effects) {
        if (event.attack == Cue::None || event.id <= newest) continue;
        newest = event.id; // Server appends events in order. Snapshots can repeat or omit earlier events.
        const size_t i = size_t(event.attack);
        const auto& p = profiles[i];
        const auto direction = arena::unit(event.to - event.from);
        const auto muzzle = event.from + direction * .30f;
        auto& emitter = *scene.emitters.GetComponent(emitters[i]);
        emitter.Burst(p.amount, xyz(p.contact ? event.to - direction * .14f : muzzle), p.color);
        if (p.contact) emitter.Burst(3, xyz(muzzle), p.color);
        if (event.attack == Cue::GruntShot || event.attack == Cue::ShamblerBolt)
            emitter.Burst(5, xyz(event.to), p.color);
        const unsigned mask = 1u << i;
        ++stats.events;
        stats.particleMask |= mask;
        if (voices.play(sounds[i], xyz(event.from), .75f, mask)) stats.voiceMask |= mask;
    }
}
}
