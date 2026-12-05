#include "episode_impacts.h"
#include <algorithm>
#include <cmath>

namespace episode {
namespace {
struct Profile {
    const char* name;
    wi::Color color;
    float size, life, speed, spread, gravity;
    int count;
};
const Profile profiles[] = {
    {},
    {"metal",{255,184,64,255},.030f,.28f,2.2f,4.2f,-8.f,12},
    {"stone",{154,143,128,165},.095f,.46f,.64f,1.15f,-.5f,6},
    {"wood",{157,113,72,210},.04f,.28f,.8f,1.9f,-4.f,6},
    {"water",{170,219,248,235},.049f,.39f,2.15f,3.3f,-9.f,16},
    {"slime",{131,159,75,215},.053f,.38f,1.45f,2.4f,-7.f,10},
};
const arena::Vec axes[] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
}
void ImpactEffects::load(const std::filesystem::path& audio) {
    using Swizzle = wi::graphics::ComponentSwizzle;
    soft = wi::texturehelper::CreateGradientTexture(wi::texturehelper::GradientType::Circular,
        32,32,{.5f,.5f},{1,.5f},wi::texturehelper::GradientFlags::Inverse,
        {Swizzle::ONE,Swizzle::ONE,Swizzle::ONE,Swizzle::R});
    for (size_t i = 1; i < clips.size(); ++i)
        wi::audio::CreateSound((audio / (std::string(profiles[i].name)+".wav")).u8string(), &clips[i]);
}
wi::EmittedParticleSystem& ImpactEffects::emitter(wi::scene::Scene& scene, Surface surface, arena::Vec normal) {
    // Wicked's initial velocity is emitter-wide. Keep independent pools for opposite faces.
    const auto axis = std::max_element(std::begin(axes),std::end(axes),[&](arena::Vec a, arena::Vec b) {
        return arena::dot(a,normal) < arena::dot(b,normal);
    });
    auto& id = emitters[size_t(surface)][axis-axes];
    if (id) return *scene.emitters.GetComponent(id);
    const auto& p = profiles[size_t(surface)];
    id = scene.Entity_CreateEmitter(std::string("Weapon impact ")+p.name,{});
    auto& m = *scene.materials.GetComponent(id);
    m.textures[wi::scene::MaterialComponent::BASECOLORMAP].resource.SetTexture(soft);
    const bool spark = surface == Surface::Metal;
    m.userBlendMode = spark ? wi::enums::BLENDMODE_ADDITIVE : wi::enums::BLENDMODE_ALPHA;
    if (spark) m.SetEmissiveColor({1.f,.72f,.28f,6.f});
    auto& e = *scene.emitters.GetComponent(id);
    e.SetMaxParticleCount(512);
    e.count = 0;
    e.size = p.size;
    e.life = p.life;
    e.random_life = .35f;
    e.random_factor = 1.15f;
    e.normal_factor = p.spread;
    e.velocity = {axis->x*p.speed,axis->y*p.speed,axis->z*p.speed};
    e.gravity = {0,p.gravity,0};
    e.motionBlurAmount = spark ? .32f : 0;
    e.SetVolumeEnabled(surface == Surface::Water || surface == Surface::Slime);
    e.SetOpacityCurveControl(0,.35f);
    return e;
}
void ImpactEffects::update(wi::scene::Scene& scene, const wi::scene::CameraComponent& camera, const Frame& frame) {
    if (generation != frame.generation) {
        generation = frame.generation;
        newest = 0;
        voices.clear();
    }
    stats.played |= voices.update(camera);
    std::vector<const WeaponImpact*> audible;
    for (const auto& hit : frame.impacts) {
        if (hit.id <= newest) continue;
        newest = hit.id;
        const auto& p = profiles[size_t(hit.surface)];
        const unsigned tag = impactTag(hit,frame.player);
        const auto pos = hit.point + hit.normal *.025f;
        auto& particles = emitter(scene,hit.surface,hit.normal);
        if (hit.surface == Surface::Water || hit.surface == Surface::Slime) {
            DirectX::XMFLOAT4X4 patch;
            DirectX::XMStoreFloat4x4(&patch,DirectX::XMMatrixScaling(.085f,.012f,.085f) *
                DirectX::XMMatrixTranslation(pos.x,pos.y,pos.z));
            particles.Burst(p.count,patch,p.color);
        } else particles.Burst(p.count, DirectX::XMFLOAT3{pos.x,pos.y,pos.z},p.color);
        ++stats.events;
        stats.emitted |= tag;
        // Nearby pellets from one volley share a voice. Keep distinct surfaces and distant hits audible.
        if (hit.weapon == arena::Weapon::Shotgun && std::any_of(audible.begin(),audible.end(),[&](const auto* other) {
            return other->tick == hit.tick && other->player == hit.player && other->surface == hit.surface &&
                   arena::length(other->point-hit.point) < .85f;
        })) continue;
        if (hit.weapon == arena::Weapon::Shotgun) audible.push_back(&hit);
        voices.play(clips[size_t(hit.surface)],{hit.point.x,hit.point.y,hit.point.z},.75f,tag);
    }
}
unsigned ImpactEffects::liveMaterials(const wi::scene::Scene& scene) const {
    unsigned mask = 0;
    for (size_t s = 1; s < emitters.size(); ++s)
        for (auto id : emitters[s])
            if (id && scene.emitters.GetComponent(id)->GetStatistics().aliveCount) mask |= 1u << s;
    return mask;
}
}
