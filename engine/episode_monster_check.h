#pragma once
#include "episode_host.h"
#include "episode_enemy_fx.h"
#include "lan_wire.h"
#include "WickedEngine.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <stdexcept>

namespace episode {
// Fixed E1M1 ramp and server-format actor snapshots for reproducible render/physics checks.
struct MonsterCheck {
    unsigned frame = 0;
    float standing = 0, resting = 0, platformHip = 0;
    unsigned released = 0;
    DirectX::XMFLOAT3 releaseHip{};
    float earlyTravel = 0;
    std::set<wi::ecs::Entity> emitting;
    unsigned dogRelease = 0;
    DirectX::XMFLOAT3 dogStart{}, dogRest{};
    static void verifyBite(const std::filesystem::path& content, const std::filesystem::path& out) {
        Campaign game(content, "e1m1");
        game.join(1);
        game.join(2);
        for (int i = 0; i < 95; ++i) game.step();
        const auto initial = game.view(1);
        for (const auto& actor : initial.combat.enemies) {
            if (actor.kind != arena::Species::Dog) continue;
            game.relocate(1, actor.feet + arena::Vec{0, .03f, .9f});
            for (int i = 0; i < 100; ++i) {
                game.step();
                const auto f = game.view(1);
                for (const auto& event : f.combat.effects) {
                    if (event.attack != arena::AttackCue::Bite) continue;
                    const auto peer = lan::unpackArena(lan::packArena(game.view(2).combat));
                    const bool shared = std::any_of(peer.effects.begin(), peer.effects.end(), [&](const auto& e) {
                        return e.id == event.id && e.attack == event.attack &&
                               arena::length(e.from-event.from) < .002f && arena::length(e.to-event.to) < .002f;
                    });
                    if (!shared) throw std::runtime_error("E1M1 bite differed between observers");
                    std::ofstream(out / "bite-host.txt") << "serverTick=" << f.tick << " event=" << event.id
                        << " playerHP=" << f.combat.self.hp << " peerEvent=1\n";
                    return;
                }
            }
        }
        throw std::runtime_error("No E1M1 dog completed its bite");
    }
    static void verifyCombat(const std::filesystem::path& content, const std::filesystem::path& out) {
        Campaign game(content, "e1m1");
        game.join(1);
        game.join(2);
        for (int i = 0; i < 12; ++i) game.step();
        const auto initial = game.view(1);
        const auto& enemies = initial.combat.enemies;
        const auto target = std::find_if(enemies.begin(), enemies.end(), [](const auto& actor) {
            return actor.placementGuid == "246" && actor.kind == arena::Species::Grunt;
        });
        if (target == enemies.end()) throw std::runtime_error("Missing E1M1 courtyard Grunt");
        std::ofstream trace(out / "combat.txt");
        game.relocate(1, {-45, -6.94f, .25f});
        for (int i = 0; i < 150; ++i) {
            const auto view = game.view(1);
            const auto index = size_t(target - enemies.begin());
            const auto& actor = view.combat.enemies.at(index);
            if (actor.id != target->id) throw std::runtime_error("Actor ID changed");
            if (actor.intent == arena::Intent::Dead) {
                const auto peer = game.view(2).combat.enemies.at(index);
                if (peer.intent != actor.intent || peer.hp || !view.combat.self.frags)
                    throw std::runtime_error("Grunt death not shared by the host");
                auto packet = lan::packArena(view.combat);
                const auto hit = lan::unpackArena(packet).enemies.at(index).hit;
                const auto aim = arena::unit(actor.feet + arena::Vec{0, .72f, 0} - view.eye);
                if (!hit.tick || hit.tick != peer.hit.tick || arena::dot(aim, hit.impulse) < 1.55f ||
                    std::abs(arena::length(hit.impulse) - 1.6f) > .003f ||
                    arena::length(peer.hit.impulse - hit.impulse) > .002f)
                    throw std::runtime_error("Shotgun volley impulse missing, stacked or misdirected");
                packet["enemies"].at(index).erase(7);
                if (lan::unpackArena(packet).enemies.at(index).hit.tick)
                    throw std::runtime_error("Unexpected impact in a legacy snapshot");
                trace << "actor=" << actor.id << " shots=" << view.combat.self.fired
                    << " hits=" << view.combat.self.hits << " frags=" << view.combat.self.frags << " peerHp=" << peer.hp
                    << " impulse=" << arena::length(hit.impulse) << '\n';
                return;
            }
            auto delta = actor.feet + arena::Vec{0, .72f, 0} - view.eye;
            Input in;
            in.walk.yaw = std::atan2(delta.x, delta.z);
            in.walk.pitch = std::atan2(delta.y, std::hypot(delta.x, delta.z));
            in.walk.combat.fire = true;
            game.command(1, in);
            game.step();
        }
        throw std::runtime_error("The host did not register the test Grunt kill");
    }
    Frame pose(Frame f) {
        ++frame;
        using S = arena::Species;
        using I = arena::Intent;
        auto& actors = f.combat.enemies;
        actors.clear();
        f.combat.effects.clear();
        f.tick = frame;
        auto add = [&](int id, S kind, I intent, arena::Vec feet) {
            actors.push_back({id, kind, intent, feet, 1.57f, intent == I::Dead ? 0 : 30, {}});
        };
        if (frame <= 260) {
            add(-1, S::Grunt, frame < 115 ? I::Pursue : I::Dead, {6,1.37f,14.3f});
            if (frame >= 115) actors.back().hit = {115, {-1.6f, 0, 0}};
            add(-2, S::Grunt, frame < 80 ? I::Idle : I::Attack, {7,1.5f,15.9f});
            if (frame >= 82) actors.back().hit = {82, {1.6f, 0, 0}};
        } else if (frame <= 325) {
            add(-3, S::Ogre, I::Attack, {5,1.12f,13.4f});
            add(-4, S::Shambler, I::Attack, {5,1.12f,16.3f});
        } else if (frame <= 385) {
            add(-5, S::Dog, I::Pursue, {6.6f,1.49f,15});
        } else if (frame <= 650) {
            const float travel = std::clamp((float(frame) - 545) / 60.f, 0.f, 1.f) * .65f;
            f.offsets.at(188) = {0, -.65f + travel, 0};
            add(-6, S::Grunt, frame < 405 ? I::Idle : I::Dead, {-16,1.86f,24.7f});
        } else {
            add(-7, S::Dog, frame < 684 ? I::Attack : frame < 842 ? I::Dead : I::Pursue, {6,1.37f,14.3f});
            if (frame >= 684 && frame < 842) actors.back().hit = {684, {-1.6f,0,0}};
        }
        using Cue = arena::AttackCue;
        const std::pair<unsigned,Cue> cues[] = {{20,Cue::KnightSlash},{29,Cue::WizardSpike},{38,Cue::FiendClaw},
            {47,Cue::ZombieThrow},{56,Cue::BossThrow},{92,Cue::GruntShot},{270,Cue::OgreSaw},
            {288,Cue::OgreGrenade},{310,Cue::ShamblerBolt},{660,Cue::Bite}};
        for (auto [at,cue] : cues) if (frame >= at && frame < at + 7) {
            f.combat.effects.push_back({1000+at, arena::Effect::Impact, {6,1.9f,14.3f},
                                        {6.85f,1.97f,14.3f}, cue});
            f.combat = lan::unpackArena(lan::packArena(f.combat));
        }
        return f;
    }

    const char* inspect(wi::scene::Scene& scene, const std::filesystem::path& out, const EnemyAttackStats& fx) {
        for (size_t i = 0; i < scene.emitters.GetCount(); ++i)
            if (scene.emitters[i].GetStatistics().aliveCount) emitting.insert(scene.emitters.GetEntity(i));
        using Bone = wi::scene::HumanoidComponent::HumanoidBone;
        if (frame == 113) return "before-hit.png";
        if (frame == 87 || frame == 105) {
            const float dx = scene.transforms.GetComponent(scene.humanoids.GetEntity(1))->translation_local.x - 7;
            if (frame == 87 ? (dx < .012f || dx > .025f) : std::abs(dx) > .001f)
                throw std::runtime_error("Repeated snapshot replayed or lost the directional flinch");
        }
        if (frame >= 115 && frame <= 255) {
            auto& human = scene.humanoids[0];
            const auto hip = scene.transforms.GetComponent(human.bones[size_t(Bone::Hips)])->GetPosition();
            const auto& anim = *scene.animations.GetComponent(scene.humanoids.GetEntity(0));
            if (frame == 128 && (human.IsRagdollPhysicsEnabled() || anim.timer - anim.start < .17f))
                throw std::runtime_error("Death animation did not lead into the ragdoll");
            if (!released && human.IsRagdollPhysicsEnabled()) {
                released = frame;
                releaseHip = hip;
                if (std::abs((anim.timer - anim.start) / anim.GetLength() - 2.f/3) > .012f || hip.y > standing - .15f)
                    throw std::runtime_error("Ragdoll did not inherit the falling pose");
            }
            if (released && frame <= released + 12)
                earlyTravel = std::max(earlyTravel, std::hypot(hip.x - releaseHip.x, hip.z - releaseHip.z));
            if (frame == 255) {
                const float settledTravel = std::hypot(hip.x - releaseHip.x, hip.z - releaseHip.z);
                std::ofstream(out / "handoff.txt") << "releaseFrame=" << released << " earlyHorizontalM=" << earlyTravel
                    << " finalHorizontalM=" << settledTravel << '\n';
                if (!released || earlyTravel > .35f || settledTravel > .80f)
                    throw std::runtime_error("Excessive horizontal travel: " + std::to_string(earlyTravel)
                        + " at release, " + std::to_string(settledTravel) + " after settling");
            }
            if (frame == 137) return "death-animation.png";
            if (frame == released && released) return "release-pose.png";
        }
        if (frame == 100 || frame == 230 || frame == 255) {
            if (scene.humanoids.GetCount() != 2 || scene.armatures.GetCount() != 2)
                throw std::runtime_error("Expected independent Grunt skeletons");
            auto& human = scene.humanoids[0];
            const auto y = scene.transforms.GetComponent(human.bones[size_t(Bone::Hips)])->GetPosition().y;
            if (frame == 100) {
                const auto& a = *scene.animations.GetComponent(scene.humanoids.GetEntity(0));
                const auto& b = *scene.animations.GetComponent(scene.humanoids.GetEntity(1));
                if (a.channels.empty() || b.channels.empty() || a.channels[0].target == b.channels[0].target ||
                    a.samplers[0].scene != b.samplers[0].scene)
                    throw std::runtime_error("Grunt tracks failed to share the source or isolate the posed bones");
                standing = y;
                return "grunts.png";
            }
            if (!human.ragdoll || !human.IsRagdollPhysicsEnabled() || scene.humanoids[1].IsRagdollPhysicsEnabled())
                throw std::runtime_error("Wrong Grunt ragdoll state");
            if (frame == 230) resting = y;
            if (!(y < standing - .15f && y > .7f && std::abs(y - resting) < .20f))
                throw std::runtime_error("Grunt failed to settle on the ramp: " + std::to_string(y));
            if (frame == 255) {
                std::ofstream(out / "ragdoll.txt") << "standingHip=" << standing << " restingHip=" << y << '\n';
                return "ragdoll.png";
            }
        }
        if (frame == 320) {
            if (scene.armatures.GetCount() != 2 || scene.humanoids.GetCount() != 0)
                throw std::runtime_error("Old ragdoll survived despawn, or missing monster rigs");
            return "ogre-shambler.png";
        }
        if (frame == 385) {
            if (scene.armatures.GetCount() != 1) throw std::runtime_error("Missing dog armature");
            return "dog.png";
        }
        if (frame == 540 || frame == 650) {
            auto& human = scene.humanoids[0];
            const float y = scene.transforms.GetComponent(human.bones[size_t(Bone::Hips)])->GetPosition().y;
            if (frame == 540) platformHip = y;
            else {
                std::ofstream(out / "platform.txt") << "platformTravel=0.65 hipTravel=" << y-platformHip << '\n';
                if (!std::isfinite(y) || std::abs(y-platformHip-.65f) > .18f)
                    throw std::runtime_error("Corpse did not ride the moving platform");
            }
        }
        if (frame > 650) {
            const auto body = scene.Entity_FindByName("Dog body Bone");
            if (body && !dogRelease) {
                dogRelease = frame;
                const auto& anim = *scene.animations.GetComponent(scene.Entity_FindByName("Episode dog"));
                const float fraction = (anim.timer - anim.start) / anim.GetLength();
                if (std::abs(fraction - 2.f/3) > .01f || scene.constraints.GetCount() != 12)
                    throw std::runtime_error("Wrong dog release pose or joint count");
                dogStart = scene.transforms.GetComponent(body)->GetPosition();
                return "dog-release.png";
            }
            if (frame == 666) return "dog-bite.png";
            if (frame == 705) {
                if (body) throw std::runtime_error("Dog released before final third");
                return "dog-death.png";
            }
            if (frame == 817 || frame == 840) {
                if (!body) throw std::runtime_error("Dog ragdoll disappeared");
                for (size_t i = 0; i < scene.constraints.GetCount(); ++i)
                    if (!scene.constraints[i].physicsobject) throw std::runtime_error("Missing native dog joint");
                const auto p = scene.transforms.GetComponent(body)->GetPosition();
                if (frame == 817) dogRest = p;
                if (!std::isfinite(p.y) || p.y < .65f || p.y > 1.95f ||
                    std::hypot(p.x-dogStart.x,p.z-dogStart.z) > .85f ||
                    std::abs(p.y-dogRest.y) > .12f) throw std::runtime_error("Dog did not settle on E1M1: " +
                        std::to_string(p.x) + ", " + std::to_string(p.y) + ", " + std::to_string(p.z));
                if (frame == 840) return "dog-rest.png";
            }
            if (frame == 854) {
                std::ofstream(out / "dog-and-attacks.txt") << "dogDeathStart=684 release=" << dogRelease
                    << " bodyY=" << dogRest.y << " respawnJoints=" << scene.constraints.GetCount()
                    << " events=" << fx.events << " playedMask=" << fx.playedMask << " voiceMask=" << fx.voiceMask
                    << " particleMask=" << fx.particleMask << " gpuEmitters=" << emitting.size() << '\n';
                if (body || scene.constraints.GetCount() || !scene.animations.Contains(scene.Entity_FindByName("Episode dog")))
                    throw std::runtime_error("Dog respawn did not reset the skeletal physics");
                if (fx.events != 10 || fx.particleMask != 2046 || emitting.size() != 10 ||
                    fx.voiceMask != 2046 || fx.playedMask != 2046)
                    throw std::runtime_error("Attack diagnostics failed; see dog-and-attacks.txt");
            }
        }
        return nullptr;
    }
};
}
