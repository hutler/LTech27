#include "episode_monsters.h"
#include "room_map.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace episode {
using namespace wi::scene;
using namespace DirectX;
using Id = wi::ecs::Entity;
using Bone = HumanoidComponent::HumanoidBone;

void MonsterRig::load(Scene& scene, const std::filesystem::path& file) {
    room::readScene(source, file);
    if (source.meshes.GetCount() != 1 || source.armatures.GetCount() != 1 || source.objects.GetCount() != 1)
        throw std::runtime_error("Expected one skinned enemy mesh in " + file.string());
    for (size_t i = 0; i < source.animations.GetCount(); ++i) {
        const auto* name = source.names.GetComponent(source.animations.GetEntity(i));
        if (!name || source.animations[i].channels.empty() || source.animations[i].GetLength() <= 0)
            throw std::runtime_error("Invalid enemy animation in " + file.string());
        clips.emplace(name->name, i);
    }
    for (auto name : {"idle", "move", "attack", "hurt", "death"})
        if (!clips.count(name)) throw std::runtime_error("Missing " + std::string(name) + " in " + file.string());
    for (size_t i = 0; i < source.materials.GetCount(); ++i) {
        Id id = scene.Entity_CreateMaterial(file.stem().string() + " skin");
        *scene.materials.GetComponent(id) = source.materials[i];
        materials.emplace(source.materials.GetEntity(i), id);
    }
}

void SkinnedMonster::spawn(Scene& scene, const MonsterRig& asset, const std::string& species) {
    rig = &asset;
    dog = species == "dog";
    auto& src = asset.source;
    root = scene.Entity_CreateTransform("Episode " + species);
    for (size_t i = 0; i < src.transforms.GetCount(); ++i) {
        Id old = src.transforms.GetEntity(i), id = wi::ecs::CreateEntity();
        nodes.emplace(old, id);
        scene.transforms.Create(id) = src.transforms[i];
    }
    for (auto [old, id] : nodes) {
        const auto* parent = src.hierarchy.GetComponent(old);
        scene.Component_Attach(id, parent ? nodes.at(parent->parentID) : root, true);
    }
    const auto& original = src.meshes[0];
    Id arm = nodes.at(original.armatureID);
    auto& skeleton = scene.armatures.Create(arm);
    skeleton.inverseBindMatrices = src.armatures[0].inverseBindMatrices;
    for (Id old : src.armatures[0].boneCollection) skeleton.boneCollection.push_back(nodes.at(old));
    Id renderNode = nodes.at(src.objects.GetEntity(0));
    mesh = renderNode;
    auto& geometry = scene.meshes.Create(mesh);
    geometry = original;
    geometry.armatureID = arm;
    for (auto& subset : geometry.subsets) subset.materialID = asset.materials.at(subset.materialID);
    // The source vertex/index buffers and keyframes are immutable. Skin output and BLAS belong to this actor.
    geometry.streamoutBuffer = {};
    geometry.BLASes.clear();
    geometry.CreateStreamoutRenderData();
    geometry.CreateRaytracingRenderData();
    auto& object = scene.objects.Create(renderNode);
    object.meshID = mesh;
    object.SetCastShadow(true);
    scene.animations.Create(root);
    if (species == "soldier") {
        static const std::pair<Bone, const char*> mapping[] = {
            {Bone::Hips,"Bone.001"},{Bone::Spine,"Bone.002"},{Bone::Neck,"Bone.003"},{Bone::Head,"Bone.006"},
            {Bone::LeftUpperArm,"Arm.L.002"},{Bone::LeftLowerArm,"Arm.L.005"},{Bone::LeftHand,"Arm.L.006"},
            {Bone::RightUpperArm,"Arm.R.002"},{Bone::RightLowerArm,"Arm.R.005"},{Bone::RightHand,"Arm.R.006"},
            {Bone::LeftUpperLeg,"Leg.L.002"},{Bone::LeftLowerLeg,"Leg.L.003"},{Bone::LeftFoot,"Leg.L.004"},
            {Bone::RightUpperLeg,"Leg.R.002"},{Bone::RightLowerLeg,"Leg.R.003"},{Bone::RightFoot,"Leg.R.004"}
        };
        auto& humanoid = scene.humanoids.Create(root);
        humanoid.SetRagdollDisabled(true);
        for (auto [bone, name] : mapping) {
            const auto idx = src.names.GetCount();
            size_t i = 0;
            while (i < idx && src.names[i].name != name) ++i;
            if (i == idx) throw std::runtime_error("Missing Grunt bone " + std::string(name));
            humanoid.bones[size_t(bone)] = nodes.at(src.names.GetEntity(i));
        }
        hips = humanoid.bones[size_t(Bone::Hips)];
    }
}

void SkinnedMonster::update(Scene& scene, const arena::EnemyView& actor, unsigned tick, float dt) {
    if (ragdoll) {
        // Activate() detaches the simulated bones during the physics update.
        // Apply the stored impact once, after all bodies have become dynamic.
        if (dog) {
            auto& torso = *scene.rigidbodies.GetComponent(dogBodies.front());
            if (torso.physicsobject && (impact.x || impact.y || impact.z)) {
                wi::physics::ApplyImpulse(torso, {impact.x, impact.y, impact.z});
                impact = {};
            }
        } else if (!scene.hierarchy.Contains(hips) && (impact.x || impact.y || impact.z)) {
            auto& human = *scene.humanoids.GetComponent(root);
            wi::physics::ApplyImpulse(human, Bone::Spine, {impact.x, impact.y, impact.z});
            impact = {};
        }
        return;
    }
    const bool dead = actor.intent == arena::Intent::Dead;
    const float step = std::clamp(dt, 0.f, .05f);
    hitTime += step;
    if (lastHit != actor.hit.tick) {
        lastHit = actor.hit.tick;
        if (health >= 0) {
            impact = actor.hit.impulse;
            impact.y = std::clamp(impact.y, -.45f, .45f);
            hitTime = 0;
        }
    }
    const float phase = std::min(hitTime / .16f, 1.f);
    const float flinch = .012f * (4 * phase * (1 - phase));
    auto& transform = *scene.transforms.GetComponent(root);
    transform.translation_local = {actor.feet.x + flinch * impact.x, actor.feet.y + flinch * impact.y,
                                   actor.feet.z + flinch * impact.z};
    XMStoreFloat4(&transform.rotation_local, XMQuaternionRotationAxis(XMVectorSet(0,1,0,0), actor.yaw));
    transform.SetDirty();
    transform.UpdateTransform();
    if (health >= 0 && actor.hp < health && !dead) hurtUntil = tick + 12;
    health = actor.hp;
    const bool attacking = actor.intent == arena::Intent::Attack || actor.intent == arena::Intent::Windup;
    std::string next = dead ? "death" : attacking ? "attack" : tick < hurtUntil ? "hurt"
                               : actor.intent == arena::Intent::Pursue ? "move" : "idle";
    auto& anim = *scene.animations.GetComponent(root);
    const bool animatedDeath = dead && (dog || hips);
    if (next != clip) {
        if (animatedDeath) {
            preparingRagdoll = true;
            if (hips) scene.humanoids.GetComponent(root)->SetRagdollDisabled(false);
            // A newly connected client may first see an already dead actor.
            deathTime = clip.empty() ? rig->source.animations[rig->clips.at("death")].GetLength() : 0.f;
        }
        clip = next;
        since = tick;
        anim = rig->source.animations[rig->clips.at(clip)];
        for (auto& channel : anim.channels) channel.target = nodes.at(channel.target);
        for (auto& sample : anim.samplers) sample.scene = &rig->source;
        anim.Pause();
        anim.last_update_time = -1;
    } else if (animatedDeath) {
        deathTime += step;
    }
    float time = (tick - since) / 60.f;
    if (animatedDeath) {
        const float release = anim.GetLength() * (2.f / 3.f);
        time = std::min(deathTime, release);
        const float t = std::min(time / .12f, 1.f);
        anim.amount = t * t * (3.f - 2.f * t);
        if (time == release && anim.last_update_time == anim.start + release) {
            if (dog) {
                releaseDog(scene);
                ragdoll = true;
                return;
            }
            auto& human = *scene.humanoids.GetComponent(root);
            // MoveKinematic derives a velocity from each change of pose. Let Jolt see the
            // final pose for several fixed steps before releasing that incidental velocity.
            poseHold += std::min({step, scene.dt, 1.f / 60});
            if (human.ragdoll && poseHold >= 3.f / 60) {
                human.SetRagdollPhysicsEnabled(true);
                ragdoll = true;
            }
        }
    }
    // Starting offsets prevent two stationary soldiers breathing in perfect synchrony.
    if (clip == "idle") time += (unsigned(actor.id) % 17) / 23.f;
    const bool loop = clip == "idle" || clip == "move";
    anim.timer = anim.start + (loop ? std::fmod(time, std::max(.01f, anim.GetLength())) : std::min(time, anim.GetLength()));
}

void SkinnedMonster::releaseDog(Scene& scene) {
    // Both torso roots and all four independent paw controls are weighted by this rig.
    // Build the bodies in the evaluated world pose, then preserve each bone's offset when attaching it.
    struct Segment { const char* bone; const char* tip; int parent; float radius, mass, swing; const char* paw; };
    static constexpr Segment parts[] = {
        {"Bone","Bone.002",-1,.145f,5,0,nullptr},
        {"Bone.011","Bone.012",0,.125f,3,.35f,nullptr},
        {"Bone.004","Bone.006",0,.105f,1.3f,.6f,nullptr},
        {"Leg.L.003","Leg.L.004",0,.055f,.65f,.7f,nullptr},
        {"Leg.L.004","Leg.L.006",3,.045f,.45f,.85f,"Leg_ik.L.001"},
        {"Leg.R.003","Leg.R.004",0,.055f,.65f,.7f,nullptr},
        {"Leg.R.004","Leg.R.006",5,.045f,.45f,.85f,"Leg_ik.R.001"},
        {"BLeg.L.002","BLeg.L.004",1,.068f,.95f,.65f,nullptr},
        {"BLeg.L.004","BLeg.L.005",7,.045f,.5f,.85f,nullptr},
        {"BLeg.L.005","BLeg.L.007",8,.035f,.25f,.6f,"BLeg_ik.L.001"},
        {"BLeg.R.002","BLeg.R.004",1,.068f,.95f,.65f,nullptr},
        {"BLeg.R.004","BLeg.R.005",10,.045f,.5f,.85f,nullptr},
        {"BLeg.R.005","BLeg.R.007",11,.035f,.25f,.6f,"BLeg_ik.R.001"},
    };
    auto boneId = [&](const char* name) {
        const auto& names = rig->source.names;
        for (size_t i = 0; i < names.GetCount(); ++i)
            if (names[i].name == name) return nodes.at(names.GetEntity(i));
        throw std::runtime_error(std::string("Missing dog ragdoll bone ") + name);
    };
    for (const auto& part : parts) {
        const Id bone = boneId(part.bone);
        const XMFLOAT3 start = scene.transforms.GetComponent(bone)->GetPosition();
        const XMFLOAT3 end = scene.transforms.GetComponent(boneId(part.tip))->GetPosition();
        const XMVECTOR delta = XMLoadFloat3(&end) - XMLoadFloat3(&start);
        const float span = XMVectorGetX(XMVector3Length(delta));
        const auto axis = XMVector3Normalize(delta);
        const float cosine = XMVectorGetY(axis);
        const XMVECTOR rotation = cosine < -.99999f ? XMQuaternionRotationAxis(XMVectorSet(1,0,0,0), XM_PI)
            : XMQuaternionNormalize(XMVectorSet(XMVectorGetZ(axis), 0, -XMVectorGetX(axis), 1 + cosine));
        const Id id = scene.Entity_CreateTransform(std::string("Dog body ") + part.bone);
        auto& transform = *scene.transforms.GetComponent(id);
        XMStoreFloat3(&transform.translation_local, XMLoadFloat3(&start) + .5f * delta);
        XMStoreFloat4(&transform.rotation_local, rotation);
        transform.SetDirty();
        transform.UpdateTransform();
        auto& body = scene.rigidbodies.Create(id);
        body.shape = RigidBodyPhysicsComponent::CAPSULE;
        body.capsule.radius = part.radius;
        body.capsule.height = std::max(.01f, span - 2 * part.radius);
        body.mass = part.mass;
        body.friction = .82f;
        body.restitution = 0;
        body.damping_linear = .32f;
        body.damping_angular = .55f;
        if (part.parent >= 0) {
            const Id joint = scene.Entity_CreateTransform("Dog joint");
            auto& at = *scene.transforms.GetComponent(joint);
            at.translation_local = start;
            XMStoreFloat4(&at.rotation_local, rotation);
            at.SetDirty();
            at.UpdateTransform();
            auto& constraint = scene.constraints.Create(joint);
            constraint.type = PhysicsConstraintComponent::Type::SwingTwist;
            constraint.bodyA = dogBodies.at(part.parent);
            constraint.bodyB = id;
            constraint.swing_twist.normal_half_cone_angle = part.swing;
            constraint.swing_twist.plane_half_cone_angle = part.swing;
            constraint.swing_twist.min_twist_angle = -.3f;
            constraint.swing_twist.max_twist_angle = .3f;
            constraint.SetDisableSelfCollision(true);
            dogJoints.push_back(joint);
        }
        dogBodies.push_back(id);
        scene.Component_Attach(bone, id);
        if (part.paw) scene.Component_Attach(boneId(part.paw), id);
    }
}

void SkinnedMonster::remove(Scene& scene) {
    for (Id joint : dogJoints) scene.Entity_Remove(joint);
    for (Id body : dogBodies) scene.Entity_Remove(body);
    scene.Entity_Remove(root);
    // Wicked detaches simulated bones from their parents when the ragdoll becomes dynamic.
    for (auto [old, id] : nodes) if (scene.transforms.Contains(id)) scene.Entity_Remove(id);
}
}
