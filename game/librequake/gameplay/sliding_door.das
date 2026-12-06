options gen2
module sliding_door
require math
require ../common/catalog.das as catalog

let speed_scale = 1.0

def advance(offset,goal : float3; distance_per_tick : float) : float4 {
    let delta=goal-offset
    let dist=length(delta)
    let step=max(0.0,distance_per_tick*speed_scale)
    if (dist<=step) { return float4(goal,1.) }
    return float4(offset+delta*(step/dist),0.)
}
def use_door(flags,keys,depth : int; on,busy : bool) : int {
    if ((flags & 8)!=0 && (keys & 2)==0) { return 4 }
    if ((flags & 16)!=0 && (keys & 1)==0) { return (flags & 8)!=0 ? 4 : 5 }
    if (on && (flags & 32)!=0 && depth>0) { return 3 }
    if (!on && (flags & 4)==0) { return 2 }
    return on ? 0 : 1
}
def simple(flags,keys,depth : int; on,busy : bool) : int { return on ? 0 : 1 }
def secret(flags,keys,depth : int; on,busy : bool) : int { return on || busy ? 0 : 1 }
def train(flags,keys,depth : int; on,busy : bool) : int { return 6 }
[init]
def install() {
    catalog::define_mover("func_door",catalog::MoverSpec(use=@@use_door,step=@@advance))
    catalog::define_mover("func_door_secret",catalog::MoverSpec(use=@@secret,step=@@advance))
    catalog::define_mover("func_button",catalog::MoverSpec(use=@@simple,step=@@advance))
    catalog::define_mover("func_plat",catalog::MoverSpec(use=@@simple,step=@@advance))
    catalog::define_mover("func_train",catalog::MoverSpec(use=@@train,step=@@advance))
}

