#pragma once
#include "protocol.h"
#include <map>
#include <cstdint>

namespace arena {
Vec operator+(Vec a, Vec b);
Vec operator-(Vec a, Vec b);
Vec operator*(Vec a, float k);
float length(Vec v);
Vec unit(Vec v);
float dot(Vec a, Vec b);
Vec cross(Vec a, Vec b);
float enemyChest(Species kind);
enum class Attack { Shot, Grenade, Lightning, Bite, Slash, Spike, Throw };
struct EnemyStats {int hp;float chest,reach,speed,radius,height;unsigned windup,recovery;int damage;Attack attack;};
const EnemyStats& enemyStats(Species kind);
struct Spawn {
    Species species;
    Vec feet;
    std::string guid;
};
struct Hit {
    bool solid = false;
    Actor actor = 0;
    Vec point{}, normal{};
    uint64_t collider = 0;
};
class Space {
  public:
    virtual ~Space() = default;
    virtual Hit trace(Vec from, Vec to) = 0;
    // The episode may present a material-specific world hit in place of the generic impact.
    virtual bool weaponSegment(Actor, Weapon, Vec, Vec, const Hit&) { return false; }
    virtual Vec feet(Actor id) = 0;
    virtual void moveEnemy(Actor id, Vec direction, float speed) = 0;
    virtual void place(Actor id, Vec feet, Species kind) = 0;
    virtual void remove(Actor id) = 0;
};
struct Gun {
    unsigned cooldown;
    int ammo;
};
const Gun& gun(Weapon weapon);
class PlayerController {
  public:
    static Vec velocity(Vec current, Vec wish, bool grounded, bool jump);
};
class World {
  public:
    explicit World(const std::vector<Spawn>& spawns,bool waves=true);
    void supply(Actor id,int health,int slot,int ammo);
    void hurt(Space& space,Actor id,int amount){damage(space,id,0,amount);}
    void restorePlayer(Actor id,const PlayerView& state);
    void hazardMissile(Vec origin,Vec velocity){
        launch(Missile::Rocket,-1000000,origin,velocity);
        effect(Effect::Impact, origin, origin + unit(velocity) * .3f, AttackCue::BossThrow);
    }
    void armor(Actor id,int value){auto& a=players_.at(id).armor;a=std::max(a,value);}
    void empower(Actor id,bool offense){auto& p=players_.at(id);(offense?p.quadUntil:p.protectedUntil)=tick_+1800;}
    void connect(Actor id, Vec spawn);
    void disconnect(Actor id);
    void forget(Actor id);
    void command(Actor id, Command input, Vec aim);
    bool alive(Actor id) const;
    void step(Space& space);
    Frame view(Actor recipient) const;
    unsigned fired(Actor id)const{return players_.at(id).view.fired;}

  private:
    struct Player {
        PlayerView view;
        Vec spawn{}, aim{0, 0, 1};
        Command input;
        unsigned nextFire = 0, lastPress = 0, protection = 0, respawnAt = 0;
        bool online = false;
        int armor=0;
        unsigned quadUntil=0,protectedUntil=0;
        void fire(World& world, Space& space, Actor id);
    };
    struct Enemy {
        EnemyView view;
        Vec spawn;
        Actor target = 0;
        unsigned nextAttack = 0, windup = 0;
        void think(World& world, Space& space);
    };
    struct Projectile {
        ShotView view;
        Actor owner;
        Vec velocity;
        unsigned expires;
        bool advance(World& world, Space& space);
    };
    struct Transient {
        EffectView view;
        unsigned expires;
    };
    unsigned tick_ = 0, wave_ = 1, nextWave_ = 0, serial_ = 0;
    bool waves_;
    std::map<Actor, Player> players_;
    std::vector<Enemy> enemies_;
    std::vector<Projectile> shots_;
    std::vector<Transient> effects_;
    void launch(Missile kind, Actor owner, Vec origin, Vec velocity);
    void effect(Effect kind, Vec from, Vec to, AttackCue attack = AttackCue::None);
    void damage(Space&, Actor id, Actor owner, int amount, Vec impulse = {});
    void blast(Space&, Actor owner, Vec origin);
};
} // namespace arena
