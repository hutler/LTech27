options gen2
require math
require ./common/catalog.das as catalog
require ./common/weapons.das as weapons

[export]
def species_id(name : string) : int { return catalog::species_for(name) }

def unit_vector(v : float3) : float3 {
    let n = length(v)
    return n > 0.00001 ? v / n : float3(0)
}

[export]
def player_velocity(current, wish : float3; grounded, jump : bool) : float3 {
    let dt = 1.0 / 60.0
    var v = current
    let speed = length(v.xz)
    if (grounded && !jump && speed > 0.0) {
        let factor = max(0.0, speed - max(2.0, speed) * 7.0 * dt) / speed
        v.x *= factor
        v.z *= factor
    }
    let magnitude = min(1.0, length(wish))
    let dir = unit_vector(wish)
    let cap = (grounded ? 7.4 : 2.6) * magnitude
    v += dir * clamp(cap - dot(v, dir), 0.0, (grounded ? 80.0 : 19.0) * dt * magnitude)
    if (grounded && jump) { v.y = 6.4 }
    return v
}

// Weapon slots follow the network protocol. Return cooldown ticks and initial ammunition.
[export]
def gun_profile(slot : int) : int2 {
    return weapons::profile(slot)
}

[export]
def weapon_fire(slot, ammo : int; tick, ready : uint; shots : int) : int3 {
    if (ammo <= 0 || tick < ready || (slot != 0 && shots >= 40)) { return int3(0) }
    // A positive cooldown commits one round. The other fields select pellets or a missile.
    let w=catalog::gun(slot).weapon
    return int3(w.interval,w.pellets,w.missile)
}

[export]
def pellet_direction(aim : float3; pellet : int) : float3 {
    return invoke(catalog::gun(0).weapon.spread,aim,pellet)
}

[export]
def launch_velocity(kind : int; aim : float3) : float3 {
    if (kind == 0) { return aim * 30.0 }
    if (kind == 1) { return aim * 12.0 + float3(0,4.2,0) }
    return aim * 17.0
}

[export]
def projectile_lifetime(kind : int) : int { return kind == 1 ? 105 : 95 }

[export]
def projectile_velocity(kind : int; v : float3) : float3 {
    return kind == 1 ? v - float3(0,13.0 / 60.0,0) : v
}

[export]
def grenade_bounce(v, normal : float3) : float3 {
    let bounced = (v - normal * (2.0 * dot(v, normal))) * 0.57
    return length(bounced) < 0.55 ? float3(0) : bounced
}

// 0 advances, 1 bounces, 2 hits, 3 expires.
[export]
def projectile_contact(kind : int; expired, contact : bool; actor : int) : int {
    if (expired) { return 3 }
    if (!contact) { return 0 }
    return kind == 1 && actor == 0 ? 1 : 2
}

// Hit damage, reaction impulse and trace range. Slot zero is the shotgun.
[export]
def weapon_hit(slot : int) : float3 {
    let w=catalog::gun(slot).weapon
    return float3(float(w.damage),w.impulse,w.reach)
}

[export]
def blast_falloff(distance : float) : float3 {
    if (distance > 3.9) { return float3(0) }
    let falloff = 1.0 - distance / 4.15
    return float3(float(int(83.0 * falloff)), 3.0 * falloff, 1)
}

[export]
def player_damage(hp, armor, amount : int) : int2 {
    let absorbed = min(armor, int(float(amount) * 0.65))
    return int2(max(0, hp - amount + absorbed), armor - absorbed)
}

// Species order matches Species in arena/protocol.h. These are ticks at 60 Hz.
[export]
def enemy_vitals(kind : int) : int4 {
    let profile=catalog::behavior(kind)
    return int4(catalog::actor(kind).health,profile.windup,profile.recovery,profile.damage)
}

// Chest, speed, radius and capsule height.
[export]
def enemy_body(kind : int) : float4 {
    let profile=catalog::behavior(kind)
    let actor=catalog::actor(kind)
    return float4(profile.chest,profile.speed,actor.radius,actor.height)
}

[export]
def enemy_attack_profile(kind : int) : float3 {
    let profile=catalog::behavior(kind)
    return float3(profile.reach,float(profile.mode),0)
}

// Return intent, target being wound up against, windup deadline and recovery deadline.
[export]
def enemy_think(target : int; distance, reach : float; tick, previous_target, windup, ready, delay, recovery : int) : int4 {
    if (target == 0) { return int4(0, previous_target, 0, ready) }
    if (distance > reach) { return int4(1, previous_target, 0, ready) }
    if (tick < ready) { return int4(tick + 65 > ready ? 0 : 3, previous_target, windup, ready) }
    let due = windup == 0 || previous_target != target ? tick + delay : windup
    if (tick < due) { return int4(2, target, due, ready) }
    return int4(3, target, 0, tick + recovery)
}

// Missile kind (-1 for a direct attack), muzzle speed, visual effect, sound cue.
[export]
def enemy_attack(kind : int; distance : float) : int4 {
    let profile=catalog::behavior(kind)
    return profile.switch_distance>0.0 && distance>profile.switch_distance ? profile.far_attack : profile.attack
}

// Spawn protection, respawn delay, and powerup duration, all in simulation ticks.
[export]
def player_life() : int3 { return int3(90,120,1800) }

[export]
def player_supply(hp, ammo, healing, rounds : int) : int2 {
    if (hp <= 0) { return int2(hp,ammo) }
    return int2(max(hp,min(100,hp + healing)),clamp(ammo + rounds,0,250))
}

[export]
def damage_amount(target, owner, damage : int; quad : bool) : int {
    if (target == 0 || damage <= 0) { return 0 }
    if (target > 0) { return owner > 0 && target != owner ? 0 : damage }
    if (owner <= 0) { return 0 }
    return quad ? damage * 4 : damage
}

