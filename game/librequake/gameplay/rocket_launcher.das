options gen2
module rocket_launcher
require ../common/catalog.das as catalog

[init]
def install() {
    catalog::define_weapon("quake.rocket_launcher","Rocket launcher","v_rock2",
        catalog::WeaponSpec(slot=3,starting=12,rounds=12,interval=38,missile=2,damage=16,impulse=2.4))
}

