#include "episode_view_weapon.h"
#include "arena/world.h"
#include "episode_host.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace episode {
namespace {
using namespace DirectX;
using namespace wi::scene;
using Id = wi::ecs::Entity;
using arena::Vec;
XMFLOAT3 xyz(Vec p) {
    return {p.x, p.y, p.z};
}
Vec vec(FXMVECTOR v) {
    XMFLOAT3 p;
    XMStoreFloat3(&p, v);
    return {p.x, p.y, p.z};
}
XMVECTOR forwardRotation(FXMVECTOR forward) {
    const auto right = XMVector3Normalize(XMVector3Cross(XMVectorSet(0, 1, 0, 0), forward));
    return XMQuaternionRotationMatrix(
        XMMATRIX(right, XMVector3Cross(forward, right), forward, XMVectorSet(0, 0, 0, 1)));
}
void transform(Scene& scene, Id id, Vec position, FXMVECTOR rotation, float scale = 1) {
    auto& t = *scene.transforms.GetComponent(id);
    t.translation_local = xyz(position);
    XMStoreFloat4(&t.rotation_local, rotation);
    t.scale_local = {scale, scale, scale};
    t.SetDirty();
    t.UpdateTransform();
}
Id billboard(Scene& scene, bool flare) {
    const char* name = flare ? "Muzzle flash" : "Muzzle smoke";
    Id material = scene.Entity_CreateMaterial(name);
    auto& m = *scene.materials.GetComponent(material);
    m.shaderType = MaterialComponent::SHADERTYPE_UNLIT;
    m.userBlendMode = flare ? wi::enums::BLENDMODE_ADDITIVE : wi::enums::BLENDMODE_ALPHA;
    m.SetDoubleSided(true);
    m.SetCastShadow(false);
    constexpr int side = 64;
    std::array<wi::Color, side * side> pixels;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            const float dx = (2.f * x + 1) / side - 1, dy = (2.f * y + 1) / side - 1;
            const float r = std::hypot(dx, dy), a = std::atan2(dy, dx);
            const float lobes = .5f + .5f * std::cos(5 * a + .65f * std::sin(3 * a));
            const float edge =
                flare ? .38f + .62f * lobes * lobes : .79f + .1f * std::sin(3 * a) + .08f * std::cos(5 * a);
            const float density = std::clamp(1 - r / edge, 0.f, 1.f);
            const auto alpha = (uint8_t)(255 * density * (flare ? 1.f : density));
            pixels[y * side + x] = flare ? wi::Color(255, uint8_t(120 + 135 * density),
                                                     uint8_t(32 + 193 * density * density), alpha)
                                         : wi::Color(165, 160, 153, alpha);
        }
    }
    wi::graphics::Texture tex;
    if (!wi::texturehelper::CreateTexture(tex, pixels.data(), side, side))
        throw std::runtime_error("Cannot create weapon effect texture");
    m.textures[MaterialComponent::BASECOLORMAP].resource.SetTexture(tex);
    Id id = scene.Entity_CreateMesh(name);
    auto& mesh = *scene.meshes.GetComponent(id);
    mesh.vertex_positions = {{-1, 1, 0}, {1, 1, 0}, {1, -1, 0}, {-1, -1, 0}};
    mesh.vertex_normals = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, 0, -1}};
    mesh.vertex_uvset_0 = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    mesh.subsets.emplace_back();
    mesh.subsets.back().materialID = material;
    mesh.subsets.back().indexCount = 6;
    mesh.SetDoubleSided(true);
    mesh.CreateRenderData();
    return id;
}
Id casingMesh(Scene& scene) {
    Id id = scene.Entity_CreateMesh("Spent casing");
    auto& mesh = *scene.meshes.GetComponent(id);
    Id material = scene.Entity_CreateMaterial("Casing metal");
    auto& m = *scene.materials.GetComponent(material);
    m.SetBaseColor({1, .78f, .43f, 1});
    m.roughness = .4f;
    m.metalness = .45f;
    m.SetCastShadow(false);
    // Closed, rimmed silhouette, shared by every ejected casing.
    constexpr int sides = 8;
    const float radius[] = {0, .012f, .012f, .0095f, .0095f, 0};
    const float z[] = {-.034f, -.034f, -.027f, -.027f, .032f, .032f};
    for (int j = 0; j < 6; ++j) {
        for (int i = 0; i < sides; ++i) {
            float a = XM_2PI * i / sides;
            float cx = std::cos(a), sy = std::sin(a);
            mesh.vertex_positions.emplace_back(cx * radius[j], sy * radius[j], z[j]);
            mesh.vertex_normals.emplace_back(j == 0 || j == 5 ? 0.f : cx, j == 0 || j == 5 ? 0.f : sy,
                                             j == 0   ? -1.f
                                             : j == 5 ? 1.f
                                                      : 0.f);
            if (j == 5)
                continue;
            unsigned v = unsigned(j * sides + i), n = unsigned(j * sides + (i + 1) % sides);
            for (auto k : {v, n, n + sides, v, n + sides, v + sides})
                mesh.indices.push_back(k);
        }
    }
    mesh.subsets.emplace_back();
    mesh.subsets.back().materialID = material;
    mesh.subsets.back().indexCount = (uint32_t)mesh.indices.size();
    mesh.CreateRenderData();
    return id;
}
Id effectObject(Scene& scene, Id mesh, const char* name) {
    auto id = scene.Entity_CreateObject(name);
    auto& o = *scene.objects.GetComponent(id);
    o.meshID = mesh;
    o.SetRenderable(false);
    o.SetCastShadow(false);
    scene.layers.GetComponent(id)->layerMask &= ~1u; // skip visual effects in floor probes
    return id;
}
} // namespace

void ViewWeapon::load(Scene& scene) {
    flash = effectObject(scene, billboard(scene, true), "Muzzle flash");
    auto smokeMesh = billboard(scene, false);
    auto brass = casingMesh(scene);
    for (auto& p : smoke)
        p.object = effectObject(scene, smokeMesh, "Smoke puff");
    for (auto& p : casings)
        p.object = effectObject(scene, brass, "Ejected casing");
}

void ViewWeapon::Spring::advance(float target, float frequency, float dt) {
    // Closed-form critical damping. Impulses change velocity; the pose stays continuous.
    const float error = value - target, j = velocity + frequency * error;
    const float decay = std::exp(-frequency * dt);
    value = target + (error + j * dt) * decay;
    velocity = (velocity - frequency * j * dt) * decay;
}

void ViewWeapon::update(Scene& scene, Id gun, const BarrelPose& barrel, const CameraComponent& camera,
                        const arena::PlayerView& player, const ViewMotion& motion, unsigned tick, bool fired,
                        bool reset, float dt) {
    dt = std::clamp(dt, 0.f, .08f);
    const auto f = XMVector3Normalize(XMLoadFloat3(&camera.At));
    const auto right = XMVector3Normalize(XMVector3Cross(XMLoadFloat3(&camera.Up), f));
    const auto up = XMVector3Cross(f, right);
    const auto cameraQ = XMQuaternionRotationMatrix(XMMATRIX(right, up, f, XMVectorSet(0, 0, 0, 1)));
    Vec eye{camera.Eye.x, camera.Eye.y, camera.Eye.z};
    float yaw = std::atan2(camera.At.x, camera.At.z), pitch = std::asin(std::clamp(camera.At.y, -1.f, 1.f));
    const int slot = int(player.weapon);
    const float targetDepth = 1.f / std::clamp(motion.aimDistance, .35f, 52.f);
    reset |=
        lastSlot < 0 || tick < lastTick || (player.hp > 0) != alive || arena::length(eye - lastEye) > 2.5f;
    if (reset) {
        lastEye = eye;
        shooterVelocity = {};
        lastYaw = yaw;
        lastPitch = pitch;
        lastTick = tick;
        speed = targetSpeed = stride = fallSpeed = 0;
        swayX = swayY = jump = {};
        inverseAimDepth = targetDepth;
        wasGrounded = motion.grounded;
        wasSwimming = motion.swimming;
        for (auto& p : casings)
            p.lifetime = 0;
        for (auto& p : smoke)
            p.lifetime = 0;
        fired = false;
    }
    if (reset || lastSlot != slot) {
        kick = {};
        flashLeft = 0;
    }
    alive = player.hp > 0;
    lastSlot = slot;
    if (tick != lastTick) {
        float elapsed = float(tick - lastTick) / 60.f;
        shooterVelocity = (eye - lastEye) * (1.f / elapsed);
        targetSpeed = std::min(8.f, std::hypot(shooterVelocity.x, shooterVelocity.z));
        if (alive && !motion.swimming && !wasSwimming) {
            if (wasGrounded && !motion.grounded && motion.verticalSpeed > 1.f) {
                jump.velocity -= .48f;
                ++stats.takeoffs;
            }
            if (!motion.grounded)
                fallSpeed = std::max(fallSpeed, -motion.verticalSpeed);
            if (!wasGrounded && motion.grounded && fallSpeed > 1.4f) {
                jump.velocity -= std::min(2.4f, fallSpeed * .29f);
                ++stats.landings;
            }
        }
        if (motion.grounded || motion.swimming || !alive)
            fallSpeed = 0;
        wasGrounded = motion.grounded;
        wasSwimming = motion.swimming;
        lastEye = eye;
        lastTick = tick;
    }
    if (dt > 0) {
        const float turn = std::remainder(yaw - lastYaw, XM_2PI) / dt;
        swayX.advance(std::clamp(-turn * .022f, -.072f, .072f), 16.f, dt);
        swayY.advance(std::clamp(-(pitch - lastPitch) / dt * .018f, -.05f, .05f), 16.f, dt);
    }
    lastYaw = yaw;
    lastPitch = pitch;
    const float groundSpeed = motion.grounded && !motion.swimming ? targetSpeed : 0;
    speed += (groundSpeed - speed) * (1 - std::exp(-9.f * dt));
    stride = std::fmod(stride + speed * dt * 2.7f, XM_2PI);
    float travel = std::min(1.f, speed / 4.f);
    float bobX = .013f * travel * std::sin(stride), bobY = .010f * travel * std::cos(2 * stride);
    const float airOffset = alive && !motion.grounded && !motion.swimming
                                ? std::clamp(-motion.verticalSpeed * .007f, -.052f, .043f)
                                : 0;
    jump.advance(airOffset, 15.f, dt);
    static constexpr float impulse[]{3.5f, 1.45f, 3.9f, 4.5f};
    if (fired && alive) {
        kick.velocity += impulse[slot];
        flashLeft = .065f;
    } else
        flashLeft = std::max(0.f, flashLeft - dt);
    kick.advance(0, 16.f, dt);
    stats.peakBob = std::max(stats.peakBob, std::hypot(bobX, bobY));
    stats.peakSway = std::max(stats.peakSway, std::hypot(swayX.value, swayY.value));
    stats.peakKick = std::max(stats.peakKick, kick.value);
    stats.jumpOffset = jump.value;
    stats.peakJumpOffset = std::max(stats.peakJumpOffset, std::abs(jump.value));

    // Move the hand, then aim the animated bore at a point on the center camera ray.
    // Smoothing reciprocal depth keeps corners from snapping the pose between near and far targets.
    inverseAimDepth += (targetDepth - inverseAimDepth) * (1 - std::exp(-18.f * dt));
    const float depth = 1.f / inverseAimDepth;
    const float wallScale = std::min(1.f, depth / 2.35f);
    constexpr float modelScale = .82f;
    const float scale = modelScale * wallScale;
    const auto socket = XMLoadFloat3(&barrel.center);
    const auto bore = XMLoadFloat3(&barrel.forward);
    // Frame the muzzle in viewport-height units so the right-hand pose survives aspect ratio changes.
    // The heavier launchers sit slightly farther out and down than the shotgun and nailgun.
    static constexpr XMFLOAT2 handOffset[] = {{.32f, -.47f}, {.34f, -.44f}, {.37f, -.47f}, {.39f, -.49f}};
    const auto hand = handOffset[slot];
    const float restDepth = barrel.center.z * modelScale + .29f;
    const float halfHeight = restDepth * std::tan(camera.fov * .5f);
    const auto muzzleLocal =
        XMVectorSet(halfHeight * hand.x + bobX + swayX.value,
                    halfHeight * hand.y + bobY + swayY.value + jump.value + kick.value * .19f,
                    restDepth - kick.value, 0) *
        wallScale;
    const auto aim = XMVector3Normalize(XMVectorSet(0, 0, depth, 0) - muzzleLocal);
    const auto roll = XMQuaternionRotationRollPitchYaw(0, 0, -swayX.value * .55f - bobX);
    const auto localQ = XMQuaternionMultiply(
        XMQuaternionMultiply(XMQuaternionConjugate(forwardRotation(bore)), roll), forwardRotation(aim));
    const auto gunQ = XMQuaternionMultiply(localQ, cameraQ);
    const Vec muzzleCenter = eye + vec(XMVector3Rotate(muzzleLocal, cameraQ));
    const Vec base = muzzleCenter - vec(XMVector3Rotate(socket * scale, gunQ));
    transform(scene, gun, base, gunQ, scale);
    const auto world = XMLoadFloat4x4(&scene.transforms.GetComponent(gun)->world);
    const Vec worldBore = vec(XMVector3Normalize(XMVector3TransformNormal(bore, world)));
    const Vec socketWorld = vec(XMVector3TransformCoord(socket, world));
    const Vec muzzle = socketWorld + worldBore * (.018f * scale);
    const Vec toTarget = arena::unit(eye + vec(f) * depth - socketWorld);
    const float error =
        std::atan2(arena::length(arena::cross(worldBore, toTarget)), arena::dot(worldBore, toTarget));
    stats.maxAimErrorMrad = std::max(stats.maxAimErrorMrad, error * 1000.f);
    auto& flashObj = *scene.objects.GetComponent(flash);
    flashObj.SetRenderable(flashLeft > 0 && alive);
    if (!flashLight && fired && alive) {
        flashLight = scene.Entity_CreateLight("Muzzle glow", {}, {1, .56f, .2f}, 0, 3.2f);
        scene.lights.GetComponent(flashLight)->SetCastShadow(false);
    }
    if (flashLight)
        scene.lights.GetComponent(flashLight)->intensity = alive ? 24.f * flashLeft / .065f : 0.f;
    if (flashLeft > 0 && alive) {
        const float size = slot == 1 ? .09f : slot == 3 ? .23f : .16f;
        auto roll = XMQuaternionRotationRollPitchYaw(0, 0, float(player.fired % 11) * .62f);
        transform(scene, flash, muzzle, XMQuaternionMultiply(roll, cameraQ),
                  size * scale * (.6f + .4f * flashLeft / .065f));
        transform(scene, flashLight, muzzle, cameraQ);
    }
    if (fired && alive) {
        stats.muzzleMask |= 1u << slot;
        float seed = float((player.fired * 37u) % 101u) / 100.f;
        const int puffCount = slot == 1 ? 1 : 2;
        for (int i = 0; i < puffCount; ++i) {
            auto& puff = smoke[nextSmoke++ % smoke.size()];
            puff.position = muzzle;
            puff.velocity = shooterVelocity * .65f + vec(f) * (.38f + .3f * seed + .3f * i) +
                            vec(right) * (.06f - .14f * i) + Vec{0, .48f - .12f * i, 0};
            puff.age = 0;
            puff.lifetime = .55f + .33f * seed + .1f * i;
            puff.phase = seed * XM_2PI + 1.8f * i;
        }
        stats.smokeMask |= 1u << slot;
        if (slot != 3) {
            auto& shell = casings[nextCase++ % casings.size()];
            shell.position = base + vec(XMVector3Rotate(XMVectorSet(.05f, -.22f, .43f, 0) * scale, gunQ));
            shell.velocity = shooterVelocity * .8f + vec(right) * (.95f + .35f * seed) +
                             vec(up) * (1.1f + .35f * seed) - vec(f) * .12f;
            shell.floor = -std::numeric_limits<float>::infinity();
            auto hit = scene.Intersects(wi::primitive::Ray(xyz(shell.position), {0, -1, 0}, 0, 6),
                                        wi::enums::FILTER_OPAQUE, 1u);
            if (hit.entity)
                shell.floor = hit.position.y + .012f;
            shell.phase = seed * XM_2PI;
            shell.age = 0;
            shell.lifetime = 1.35f;
            scene.objects.GetComponent(shell.object)->color =
                slot == 0 ? XMFLOAT4{.95f, .31f, .17f, 1} : XMFLOAT4{1, 1, 1, 1};
            stats.casingMask |= 1u << slot;
        }
    }
    for (auto& p : smoke) {
        auto& object = *scene.objects.GetComponent(p.object);
        object.SetRenderable(p.age < p.lifetime);
        if (p.age >= p.lifetime)
            continue;
        float t = p.age / p.lifetime;
        object.color.w = .7f * (1 - t) * (1 - t);
        p.position = p.position + p.velocity * dt;
        transform(scene, p.object, p.position,
                  XMQuaternionMultiply(XMQuaternionRotationRollPitchYaw(0, 0, p.phase + t), cameraQ),
                  .065f + .21f * t);
        p.age += dt;
    }
    for (auto& p : casings) {
        auto& object = *scene.objects.GetComponent(p.object);
        object.SetRenderable(p.age < p.lifetime);
        if (p.age >= p.lifetime)
            continue;
        p.velocity.y -= 9.f * dt;
        p.position = p.position + p.velocity * dt;
        if (p.position.y < p.floor) {
            p.position.y = p.floor;
            p.velocity = p.velocity * .48f;
            p.velocity.y = std::abs(p.velocity.y) * .65f;
        }
        float spin = std::min(p.age, .7f);
        transform(scene, p.object, p.position,
                  XMQuaternionRotationRollPitchYaw(spin * 9, p.phase + spin * 13, spin * 6));
        p.age += dt;
    }
}
} // namespace episode
