options gen2
module shotgun
require math
require ../common/catalog.das as catalog

def pellet(aim : float3; i : int) : float3 {
    if (i == 0) { return aim }
    let right = normalize(cross(float3(0,1,0),aim))
    let up = cross(aim,right)
    let angle = float(i - 1) * 0.78539816
    return normalize(aim + (right*cos(angle) + up*sin(angle)) * 0.053)
}
[init]
def install() {
    catalog::define_weapon("quake.shotgun","Shotgun","v_shot",
        catalog::WeaponSpec(slot=0,starting=24,impulse=1.6,rounds=8,interval=32,pellets=9,damage=8,reach=52.0,spread=@@pellet))
}

