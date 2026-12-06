options gen2
require math
require ./common/enemy.das as enemy
require ./common/catalog.das as catalog

// One VM per authoritative world. Entity zero denotes an empty handle.
// Placed entities retain their handles. Acquiring a pickup creates a separate owned weapon.
struct Instance {
    kind : int
    hp, owner, rounds, ready : int
    active : bool = true
}
var entities : array<Instance>
var equipment : table<int; int>
var shot : int4  // serial, shooter, last damaged entity, total damage

[export]
def spawn(name : string) : int {
    let kind = catalog::resolve(name)
    let d = catalog::definition(kind)
    if (d.role == catalog::pickup_role) {
        let grant = catalog::definition(catalog::resolve(d.pickup.grants))
        if (grant.role != catalog::weapon_role || grant.weapon.missile >= 0) { panic("Room pickup {name} requires a hitscan weapon") }
    } elif (d.role == catalog::weapon_role) {
        if (d.weapon.missile >= 0) { panic("Room host has no projectile adapter for {name}") }
    } elif (d.role != catalog::actor_role) {
        panic("Unsupported room placement {name}")
    }
    entities |> push(Instance(kind=kind,hp=d.actor.health,rounds=d.weapon.rounds))
    let id=length(entities)
    if (d.role==catalog::actor_role && d.actor.create_enemy!=null) { invoke(d.actor.create_enemy,id) }
    return id
}
[export]
def count_entities() : int { return length(entities) }
[export]
def class_name(id : int) : string { return catalog::definition(entities[id-1].kind).name }
[export]
def title(id : int) : string { return catalog::definition(entities[id-1].kind).title }
[export]
def model(id : int) : string { return catalog::definition(entities[id-1].kind).model }
[export]
def shape(id : int) : float4 {
    let d = catalog::definition(entities[id-1].kind)
    if (d.role == catalog::pickup_role) { return float4(float(d.role),d.pickup.radius,0.0,d.pickup.reach) }
    return float4(float(d.role),d.actor.radius,d.actor.height,0.0)
}
[export]
def state(id : int) : int4 {
    let e = entities[id-1]
    return int4(e.hp,e.owner,e.rounds,e.ready)
}
[export]
def active(id : int) : bool { return entities[id-1].active }
[export]
def equipped(player : int) : int { return key_exists(equipment,player) ? equipment[player] : 0 }
[export]
def use_pickup(player, id : int) : bool {
    if (enemy::health(player)==0 || id <= 0 || id > length(entities) || player <= 0 || equipped(player) != 0) { return false }
    let e = entities[id-1]
    let d = catalog::definition(e.kind)
    if (!e.active || d.role != catalog::pickup_role) { return false }
    let weapon = spawn(d.pickup.grants)
    entities[weapon-1].owner = player
    equipment[player] = weapon
    entities[id-1].active = false
    return true
}
[export]
def depart(player : int) : bool {
    enemy::forget(player)
    let id = equipped(player)
    if (id != 0) { entities[id-1].active = false; entities[id-1].owner = 0; erase(equipment,player) }
    return true
}
[export]
def begin_shot(player, tick : int) : int2 {
    let id = equipped(player)
    if (id == 0 || enemy::health(player)==0) { return int2(0) }
    var e = entities[id-1]
    if (!e.active || e.rounds <= 0 || tick < e.ready) { return int2(0) }
    let d = catalog::definition(e.kind)
    e.rounds -= 1
    e.ready = tick + d.weapon.interval
    entities[id-1] = e
    shot = int4(shot.x + 1,player,0,0)
    return int2(id,d.weapon.pellets)
}
[export]
def shot_ray(id, i : int; aim : float3) : float3 {
    let d = catalog::definition(entities[id-1].kind)
    return invoke(d.weapon.spread,aim,i) * d.weapon.reach
}
[export]
def hit(weapon, target : int) : bool {
    var e = entities[target-1]
    let d = catalog::definition(e.kind)
    if (!e.active || d.role != catalog::actor_role) { return false }
    let hp = clamp(invoke(d.actor.hurt,e.hp,catalog::definition(entities[weapon-1].kind).weapon.damage),0,e.hp)
    shot.z = target
    shot.w += e.hp-hp
    e.hp = hp
    e.active = hp > 0
    entities[target-1] = e
    return e.active
}
[export]
def last_shot() : int4 { return shot }
[export]
def restore_shot(value : int4) : bool { shot = value; return true }
[export]
def restore_entity(id : int; value : int4; alive : bool) : bool {
    var e = entities[id-1]
    let d = catalog::definition(e.kind)
    if (value.x < 0 || value.y < 0 || value.z < 0 || value.w < 0) { return false }
    if (value.y != 0 && (d.role != catalog::weapon_role || !alive || equipped(value.y) != 0)) { return false }
    e.hp=value.x; e.owner=value.y; e.rounds=value.z; e.ready=value.w; e.active=alive
    entities[id-1] = e
    if (e.owner != 0) { equipment[e.owner]=id }
    return true
}
[export]
def enemy_begin(id : int) : bool { enemy::sense(id); return true }
[export]
def enemy_observe(id,player : int; offset : float3; facing : float2) : bool { enemy::offer(id,player,offset,facing); return true }
[export]
def enemy_step(id,tick : int) : float3 { return enemy::step(id,tick) }
[export]
def enemy_died(id,tick : int) : bool { enemy::killed(id,tick); return true }
[export]
def enemy_state(id : int) : int4 { return enemy::status(id) }
[export]
def enemy_timing(id : int) : int3 { return enemy::timing(id) }
[export]
def enemy_restore(id : int; state : int4; timing : int3) : bool { return enemy::restore_state(id,state,timing) }
[export]
def player_hp(player : int) : int { return enemy::health(player) }
[export]
def wound_count() : int { return enemy::wound_count() }
[export]
def wound_at(index : int) : int2 { return enemy::wound_at(index) }
[export]
def restore_hp(player,hp : int) : bool { return enemy::restore_hp(player,hp) }
[export]
def is_enemy(id : int) : bool { return catalog::definition(entities[id-1].kind).actor.create_enemy != null }

