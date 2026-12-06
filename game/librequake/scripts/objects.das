options gen2
require math
require ./common/catalog.das as catalog
require strings
require ./common/object_classes.das as object_classes

[export]
def monster_species(name : string) : int {
    return catalog::species_for(name)
}

// The server caches the touch subscription when an object spawns.
let touch_none = 0
let touch_pickup = 1
let touch_mover = 2
let touch_trigger = 3

[export]
def spawn_touch(name : string; brush, named : bool; health : float) : int {
    if (!brush) {
        return starts_with(name,"item_") || starts_with(name,"weapon_") ? touch_pickup : touch_none
    }
    if (named) { return touch_none }
    if (name == "func_door" || name == "func_plat" || name == "func_button") {
        return health > 0.0 ? touch_none : touch_mover
    }
    return starts_with(name,"trigger_") ? touch_trigger : touch_none
}

// After a verified overlap return a TouchAction and its speed, damage or delay.
[export]
def brush_touch(name : string; kind : int; on : bool; ready : int; has_body : bool;
                tick : int; speed, damage : float) : float2 {
    if (kind == touch_mover) {
        if (!on) { return float2(1,0) }
        return ready > 0 ? float2(2,120) : float2(0)
    }
    if (kind != touch_trigger) { return float2(0) }
    if (name == "trigger_push" && has_body) { return float2(3,speed / 32.0) }
    if (name == "trigger_hurt") { return tick % 30 == 0 ? float2(4,damage) : float2(0) }
    return float2(1,0)
}

// Reward opcode, amount, weapon-slot mask, message ID. The server commits one touch.
let consume = 1
let give_key = 2
let give_rune = 3
let give_health = 4
let give_armor = 5
let give_suit = 6
let give_power = 7
let give_ammo = 8

[export]
def pickup_touch(name : string; delta : float3) : int4 {
    if (length(delta.xz) > 1.05 || abs(delta.y) > 1.6) { return int4(0) }
    if (name == "item_key1") { return int4(give_key,1,0,1) }
    if (name == "item_key2") { return int4(give_key,2,0,2) }
    if (name == "item_sigil") { return int4(give_rune,1,0,3) }
    if (name == "item_health") { return int4(give_health,25,0,0) }
    if (starts_with(name,"item_armor")) {
        return int4(give_armor,name == "item_armor1" ? 100 : (name == "item_armor2" ? 150 : 200),0,0)
    }
    if (name == "item_artifact_envirosuit") { return int4(give_suit,1800,0,0) }
    if (name == "item_artifact_invulnerability") { return int4(give_power,0,0,0) }
    if (name == "item_artifact_super_damage") { return int4(give_power,1,0,0) }
    if (name == "item_rockets") { return int4(give_ammo,5,12,0) }
    if (starts_with(name,"weapon_") || name == "item_spikes" || name == "item_shells") {
        var slot = 0
        if (name == "item_spikes" || find(name,"nail") >= 0) { slot = 1 }
        elif (find(name,"grenade") >= 0) { slot = 2 }
        elif (find(name,"rocket") >= 0) { slot = 3 }
        return int4(give_ammo,slot == 1 ? 25 : (slot == 0 ? 10 : 5),1 << slot,0)
    }
    return int4(consume,0,0,0)
}

// Values follow MoverUse in episode_rules.h.
[export]
def mover_use(name : string; flags, keys, depth : int; on, busy : bool) : int {
    return invoke(catalog::mover(name).use,flags,keys,depth,on,busy)
}

[export]
def mover_step(name : string; offset,goal : float3; map_speed : float) : float4 {
    return invoke(catalog::mover(name).step,offset,goal,max(0.0,map_speed)/(32.0*60.0))
}

[export]
def mover_wait(name : string; flags : int; first_leg, on : bool; seconds : float) : int {
    if (first_leg) { return 60 }
    if (name == "func_door_secret" && (flags & 1) != 0) { return 0 }
    if (name == "func_door" && (flags & 56) != 0) { return 0 }
    if (seconds >= 0.0 && (name == "func_train" || on)) { return max(1,int(seconds * 60.0)) }
    return 0
}

[export]
def trigger_use(name : string; count, ready, tick : int; wait_time : float) : int3 {
    if (name == "trigger_changelevel") { return int3(4,count,ready) }
    if (name == "trigger_teleport") { return int3(3,count,ready) }
    if (name == "trigger_counter") { return int3(count <= 1 ? 2 : 0,count - 1,ready) }
    if (name == "trigger_secret" || name == "trigger_once") { return int3(2,count,ready) }
    if (name == "trigger_relay") { return int3(1,count,ready) }
    if (name == "trigger_multiple" && tick >= ready) { return int3(1,count,tick + int(60.0 * wait_time)) }
    return int3(0,count,ready)
}

[export]
def direct_use(name : string; flags : int; unnamed : bool; health : float) : bool {
    if (name == "func_door_secret") { return (flags & 8) == 0 && (unnamed || (flags & 16) != 0) }
    return unnamed && (health > 0.0 || name == "func_button")
}

[export]
def liquid_tick(contents : int; aim_y, forward : float; swim_up, protected : bool; tick : int) : float3 {
    if (contents > -3 || contents < -5) { return float3(0) }
    let hurt = contents < -3 && tick % 30 == 0 && !protected
    return float3(1,swim_up ? 4.0 : clamp(aim_y * forward * 5.0,-4.0,4.0),hurt ? (contents == -5 ? 25.0 : 8.0) : 0.0)
}
[export]
def registered_model(classname : string) : string { return object_classes::model_for(classname) }
[export]
def registered_spawn(classname, key : string) : int { return object_classes::on_spawn(classname, key) }
[export]
def registered_touch(classname : string; state : int; delta : float3) : int4 { return object_classes::on_touch(classname, state, delta) }
[export]
def placement_count() : int { return object_classes::placement_count() }
[export]
def placement_level(i : int) : string { return object_classes::placement(i).level }
[export]
def placement_key(i : int) : string { return object_classes::placement(i).key }
[export]
def placement_class(i : int) : string { return object_classes::placement(i).classname }
[export]
def placement_origin(i : int) : float3 { return object_classes::placement(i).origin }
[export]
def is_mover(name : string) : bool { return catalog::has_role(name,4) }

