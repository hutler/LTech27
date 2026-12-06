options gen2
require math
require ./common/weapons.das as weapons

// Right-hand offset, vertical offset, recoil impulse and muzzle flash size.
[export]
def weapon_view(slot : int) : float4 {
    let profiles = [float4(0.32,-0.47,3.5,0.16),float4(0.34,-0.44,1.45,0.09),
                    float4(0.37,-0.47,3.9,0.16),float4(0.39,-0.49,4.5,0.23)]
    return profiles[slot]
}

[export]
def weapon_bob(speed, stride, vertical : float; airborne : bool) : float3 {
    let travel = min(1.0,speed / 4.0)
    return float3(0.013 * travel * sin(stride), 0.010 * travel * cos(2.0 * stride),
                  airborne ? clamp(-vertical * 0.007,-0.052,0.043) : 0.0)
}

// Number of smoke puffs, whether to eject a casing, flash duration.
[export]
def weapon_flash(slot : int) : float3 {
    return float3(slot == 1 ? 1 : 2, slot == 3 ? 0 : 1, 0.065)
}

[export]
def hud_text(hp, slot, ammo, frags, keys : int; rune : bool) : string {
    if (string_heap_bytes_allocated() > 65536) { unsafe { heap_collect(true) } }
    var text = "HP {hp}     {weapons::weapon_name(slot)}  {ammo}     Frags {frags}"
    if ((keys & 1) != 0) { text += "     Silver key" }
    if ((keys & 2) != 0) { text += "     Gold key" }
    if (rune) { text += "     Rune" }
    return text
}

[export]
def show_crosshair(hp : int; menu, finished : bool) : bool {
    return hp > 0 && !menu && !finished
}

