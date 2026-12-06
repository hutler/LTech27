options gen2
module nailgun
require ../common/catalog.das as catalog

[init]
def install() {
    catalog::define_weapon("quake.nailgun","Nailgun","v_nail",
        catalog::WeaponSpec(slot=1,starting=100,rounds=100,interval=5,missile=0,damage=16,impulse=0.75))
}

