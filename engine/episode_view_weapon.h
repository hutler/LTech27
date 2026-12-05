#pragma once
#include "WickedEngine.h"
#include "arena/protocol.h"
#include <array>

namespace episode {
struct ViewMotion;
struct BarrelPose {
    DirectX::XMFLOAT3 center, forward;
};
struct WeaponVisualStats {
    unsigned muzzleMask = 0, smokeMask = 0, casingMask = 0;
    float peakSway = 0, peakBob = 0, peakKick = 0;
    unsigned takeoffs = 0, landings = 0;
    float peakJumpOffset = 0, jumpOffset = 0, maxAimErrorMrad = 0;
};

class ViewWeapon {
  public:
    void load(wi::scene::Scene& scene);
    void update(wi::scene::Scene& scene, wi::ecs::Entity gun, const BarrelPose& barrel,
                const wi::scene::CameraComponent& camera, const arena::PlayerView& player,
                const ViewMotion& motion, unsigned tick, bool fired, bool reset, float dt);
    WeaponVisualStats stats;

  private:
    struct Spring {
        float value = 0, velocity = 0;
        void advance(float target, float frequency, float dt);
    };
    struct Particle {
        wi::ecs::Entity object = 0;
        arena::Vec position{}, velocity{};
        float age = 0, lifetime = 0, phase = 0, floor = 0;
    };
    std::array<Particle, 16> smoke{}, casings{};
    wi::ecs::Entity flash = 0, flashLight = 0;
    size_t nextSmoke = 0, nextCase = 0;
    arena::Vec lastEye{}, shooterVelocity{};
    unsigned lastTick = 0;
    int lastSlot = -1;
    bool alive = false, wasGrounded = true, wasSwimming = false;
    Spring swayX, swayY, kick, jump;
    float lastYaw = 0, lastPitch = 0, fallSpeed = 0, inverseAimDepth = 1.f / 52.f;
    float stride = 0, speed = 0, targetSpeed = 0, flashLeft = 0;
};
} // namespace episode
