#pragma once
#include <array>
#include <string>
#include <vector>

namespace arena {
struct Vec {
    float x = 0, y = 0, z = 0;
};
using Actor = int; // Positive IDs are players, negative IDs are map enemies. Zero is static world geometry.
enum class Weapon { Shotgun, Nailgun, GrenadeLauncher, RocketLauncher };
enum class Species { Grunt, Ogre, Shambler, Dog, Knight, Wizard, Fiend, Zombie };
enum class Intent { Idle, Pursue, Windup, Attack, Dead };
enum class Missile { Nail, Grenade, Rocket };
enum class Effect { Tracer, Impact, Explosion, Lightning };
enum class AttackCue { None, Bite, GruntShot, OgreSaw, OgreGrenade, ShamblerBolt, KnightSlash,
                       WizardSpike, FiendClaw, ZombieThrow, BossThrow };
struct Command {
    Weapon weapon = Weapon::Shotgun;
    bool fire = false;
    unsigned press = 0, jump = 0;
};
struct HitReaction {
    unsigned tick = 0;
    Vec impulse{}; // World-space impulse for presentation, in N·s.
};
struct EnemyView {
    Actor id = 0;
    Species kind{};
    Intent intent{};
    Vec feet{};
    float yaw = 0;
    int hp = 0;
    std::string placementGuid;
    HitReaction hit{};
};
struct ShotView {
    unsigned id;
    Missile kind;
    Vec position;
};
struct EffectView {
    unsigned id;
    Effect kind;
    Vec from, to;
    AttackCue attack = AttackCue::None;
};
struct PlayerView {
    int hp = 100, frags = 0;
    Weapon weapon = Weapon::Shotgun;
    std::array<int, 4> ammo{};
    unsigned fired = 0, hits = 0, respawnIn = 0;
};
struct Frame {
    PlayerView self;
    unsigned wave = 1;
    std::vector<Actor> alivePlayers;
    std::vector<EnemyView> enemies;
    std::vector<ShotView> shots;
    std::vector<EffectView> effects;
};
} // namespace arena
