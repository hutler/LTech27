options gen2
module enemy
require math

let public idle = 0
let public chase = 1
let public windup = 2
let public recovery = 3
let public dead = 4

// One instance per placed enemy. The host supplies visible players and executes the desired velocity.
class public Enemy {
    sight : float = 10.0
    view_cos : float = 0.35
    speed : float = 1.5
    reach : float = 1.55
    windup_ticks : int = 18
    recovery_ticks : int = 54
    damage : int = 10

    target, mode, since, strikes : int
    next_attack, victim, strike_tick : int
    candidate : int
    distance : float
    offset : float3

    def begin_sense() {
        candidate = 0
    }
    def consider(player : int; delta : float3; facing : float2) {
        let d = length(delta)
        if (d > sight) { return }
        let planar = float2(delta.x,delta.z)
        if (player != target && length(planar) > 0.001 && dot(normalize(planar),facing) < view_cos) { return }
        // Keep a visible target. Distance and player ID break ties on first acquisition.
        if (candidate == target && candidate != 0) { return }
        if (candidate != 0 && player != target && (d > distance || (d == distance && player > candidate))) { return }
        candidate = player
        distance = d
        offset = delta
    }
    def transition(next_mode, tick : int) {
        if (next_mode != mode) { mode=next_mode; since=tick }
    }
    def decide(tick : int) : float3 {
        if (mode == dead) { return float3(0.) }
        if (candidate != target) { transition(idle,tick); target=candidate }
        if (target == 0) { transition(idle,tick); return float3(0.) }
        if (distance > reach) {
            transition(chase,tick)
            let direction=float3(offset.x,0.,offset.z)
            return length(direction)>0.001 ? normalize(direction)*speed : float3(0.)
        }
        if (tick < next_attack) { transition(recovery,tick); return float3(0.) }
        transition(windup,tick)
        if (tick-since >= windup_ticks) {
            strikes += 1
            victim=target
            strike_tick=tick
            next_attack=tick+recovery_ticks
            transition(recovery,tick)
        }
        return float3(0.)
    }
    def die(tick : int) {
        target=0
        candidate=0
        transition(dead,tick)
    }
}

// Instances and player health share the lifetime of the authoritative daScript world.
var brains : table<int; Enemy?>
var wounds : table<int; int>
def public attach(id : int; var brain : Enemy?) {
    brains[id]=brain
}
def public health(player : int) : int { return key_exists(wounds,player) ? wounds[player] : 100 }
def public forget(player : int) { erase(wounds,player) }
def public wound_count() : int { return length(wounds) }
def public wound_at(index : int) : int2 {
    var i=0
    for (p,hp in keys(wounds),values(wounds)) { if (i==index) { return int2(p,hp) }; i++ }
    return int2(0)
}
def public restore_hp(player, hp : int) : bool {
    if (player <= 0 || hp<0 || hp>100) { return false }
    wounds[player]=hp
    return true
}
def public sense(id : int) { if (key_exists(brains,id)) { brains[id].begin_sense() } }
def public offer(id,player : int; delta : float3; facing : float2) {
    if (key_exists(brains,id) && health(player)>0) { brains[id].consider(player,delta,facing) }
}
def public step(id,tick : int) : float3 {
    if (!key_exists(brains,id)) { return float3(0.) }
    var b=brains[id]
    let before=b.strikes
    let velocity=b.decide(tick)
    if (b.strikes!=before) { wounds[b.victim]=max(0,health(b.victim)-b.damage) }
    return velocity
}
def public killed(id,tick : int) { if (key_exists(brains,id)) { brains[id].die(tick) } }
def public status(id : int) : int4 {
    if (!key_exists(brains,id)) { return int4(0) }
    var b=brains[id]
    return int4(b.target,b.mode,b.since,b.strikes)
}
def public timing(id : int) : int3 {
    if (!key_exists(brains,id)) { return int3(0) }
    var b=brains[id]
    return int3(b.next_attack,b.victim,b.strike_tick)
}
def public restore_state(id : int; state : int4; times : int3) : bool {
    if (!key_exists(brains,id)) { return false }
    if (state.x<0 || state.y<idle || state.y>dead || state.z<0 || state.w<0 || times.x<0 || times.y<0 || times.z<0) { return false }
    var b=brains[id]
    b.target=state.x; b.mode=state.y; b.since=state.z; b.strikes=state.w
    b.next_attack=times.x; b.victim=times.y; b.strike_tick=times.z
    return true
}
def public take_damage(hp,amount : int) : int { return max(0,hp-amount) }

