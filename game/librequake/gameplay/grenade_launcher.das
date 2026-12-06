options gen2
module grenade_launcher
require ../common/catalog.das as catalog

[init]
def install() {
    catalog::define_weapon("quake.grenade_launcher","Grenade launcher","v_rock",
        catalog::WeaponSpec(slot=2,starting=12,rounds=12,interval=43,missile=1,damage=16,impulse=2.4))
}

