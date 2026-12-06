options gen2
module nail_cache
require ../common/object_classes.das as object_classes
require ../common/pickup_classes.das as pickup_classes

def spawn_cache(key : string) : int { return 18 }

def touch_cache(rounds : int; delta : float3) : int4 {
    return pickup_classes::ammo_pickup(1, rounds, delta)
}

[init]
def install() {
    object_classes::register_class("lq_nail_cache", "b_nail1", @@spawn_cache, @@touch_cache)
}

