#include "episode_footsteps.h"
#include <algorithm>

namespace episode {
using namespace wi::scene;
using namespace DirectX;

void FootstepEffects::load(Scene& scene, const std::filesystem::path& audio) {
    const char* names[] = {"","metal","stone","wood","water","slime"};
    for (size_t s = 1; s < clips.size(); ++s) for (size_t v = 0; v < clips[s].size(); ++v) {
        const auto file = audio / (std::string(names[s]) + std::to_string(v+1) + ".wav");
        wi::audio::CreateSound(file.u8string(), &clips[s][v]);
    }
    clips[0] = clips[size_t(Surface::Stone)];
    auto soft = wi::texturehelper::CreateGradientTexture(wi::texturehelper::GradientType::Circular,
        32,32,{.5f,.5f},{1,.5f},wi::texturehelper::GradientFlags::Inverse);
    spray = scene.Entity_CreateEmitter("Footstep water droplets",{});
    dust = scene.Entity_CreateEmitter("Footstep dust",{});
    for (auto id : {spray,dust}) {
        const bool wet = id == spray;
        auto& m = *scene.materials.GetComponent(id);
        m.textures[MaterialComponent::BASECOLORMAP].resource.SetTexture(soft);
        auto& e = *scene.emitters.GetComponent(id);
        e.SetMaxParticleCount(wet ? 256 : 96);
        e.count = 0;
        e.life = wet ? .38f : .19f;
        e.random_life = .3f;
        e.size = wet ? .038f : .047f;
        e.velocity = {0,wet ? 1.65f : .35f,0};
        e.gravity = {0,wet ? -9.f : -.8f,0};
        e.random_factor = 1.35f;
        e.normal_factor = wet ? 1.9f : .52f;
        e.SetVolumeEnabled(wet);
        e.SetOpacityCurveControl(0,.35f);
    }
}

void FootstepEffects::update(Scene& scene, const CameraComponent& camera, const Frame& frame) {
    if (frame.generation != generation) {
        newest = 0;
        generation = frame.generation;
        voices.clear();
    }
    stats.played |= voices.update(camera);
    for (const auto& step : frame.footsteps) {
        if (step.id <= newest) continue;
        newest = step.id;
        ++stats.events;
        const size_t s = size_t(step.surface);
        const bool remote = step.player != frame.player;
        const bool strong = step.action != FootAction::Step;
        const XMFLOAT3 point{step.point.x,step.point.y,step.point.z};
        if (remote) {
            ++stats.remote;
            const auto displacement = XMLoadFloat3(&point)-XMLoadFloat3(&camera.Eye);
            const auto right = XMVector3Normalize(XMVector3Cross(XMLoadFloat3(&camera.Up),XMLoadFloat3(&camera.At)));
            const float lateral = XMVectorGetX(XMVector3Dot(right,displacement));
            stats.minRight = std::min(stats.minRight,lateral);
            stats.maxRight = std::max(stats.maxRight,lateral);
            stats.maxDistance = std::max(stats.maxDistance,XMVectorGetX(XMVector3Length(displacement)));
        }
        voices.play(clips[s][step.variant],point,strong ? .90f : .70f,
                    (1u<<s) | (remote ? FootstepStats::remoteTag : 0));
        const bool wet = step.surface == Surface::Water || step.surface == Surface::Slime;
        const XMFLOAT3 origin{point.x,point.y+.04f,point.z};
        if (wet) {
            auto color = step.surface == Surface::Water ? wi::Color(165,212,237,210) : wi::Color(113,131,62,220);
            const float radius = strong ? .27f : .15f;
            XMFLOAT4X4 footprint;
            XMStoreFloat4x4(&footprint, XMMatrixScaling(radius,.018f,radius) *
                XMMatrixTranslation(origin.x,origin.y,origin.z));
            scene.emitters.GetComponent(spray)->Burst(strong ? 36 : 17,footprint,color);
            ++stats.splashes;
        } else if (step.surface != Surface::Metal) {
            scene.emitters.GetComponent(dust)->Burst(strong ? 7 : 3,origin,wi::Color(146,133,109,120));
        }
    }
}
}
