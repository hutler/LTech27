options gen2
require ltech_stream

// Keep the ledge visible for 90 world ticks after it has entered the scene.
let unloaded = 0
let ready = 2
let failed = 4
var stage = 0
var visible_ticks = 0

[export]
def world_tick() : bool {
    if (stage == 0) {
        if (!load_submap("West")) { return false }
        stage = 1
    } elif (stage == 1) {
        let state = submap_state("West")
        if (state < 0 || state == failed) { return false }
        if (state == ready) {
            visible_ticks++
            if (visible_ticks >= 90) {
                if (!unload_submap("West")) { return false }
                stage = 2
            }
        }
    } elif (submap_state("West") == unloaded) {
        return false
    }
    return true
}

