options gen2
require ./common/catalog.das as catalog

// The result contains a pickup status and the number of items to grant on collection.
let collected = 0
let locked_item = 2
let out_of_reach = 3
let inventory_full = 4
let not_in_sight = 5
let battery_amount = 1

[export]
def pickup_on_use(locked : bool; distance_sq : float; reach : float; focused : bool; space : int) : int2 {
    if (locked) { return int2(locked_item, 0) }
    if (distance_sq > reach * reach) { return int2(out_of_reach, 0) }
    if (!focused) { return int2(not_in_sight, 0) }
    if (space < battery_amount) { return int2(inventory_full, 0) }
    return int2(collected, battery_amount)
}

[export]
def door_on_use(active : bool; focused : bool; batteries : uint) : bool {
    if (active || !focused) { return false }
    let use=invoke(catalog::mover("func_door").use,16,batteries>0u ? 1 : 0,0,false,false)
    return use==1 || use==2
}

// Phase units per simulation tick. The full stroke in this room is 120 units.
let door_speed = 1.0

[export]
def door_on_tick(active : bool; phase : float; full_travel : float) : float {
    if (!active) { return phase }
    return invoke(catalog::mover("func_door").step,float3(phase,0,0),float3(full_travel,0,0),door_speed).x
}
