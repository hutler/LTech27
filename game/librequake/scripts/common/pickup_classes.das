options gen2
module pickup_classes
require math

def public ammo_pickup(slot, rounds : int; delta : float3) : int4 {
    if (length(delta.xz) > 1.05 || abs(delta.y) > 1.6 || slot < 0 || slot > 3 || rounds <= 0) { return int4(0) }
    return int4(8, rounds, 1 << slot, 0)
}

