options gen2
module shotgun_pickup
require ../common/catalog.das as catalog

[init]
def install() {
    catalog::define_pickup("quake.shotgun_pickup","Shotgun","g_shot",
        catalog::PickupSpec(grants="quake.shotgun",radius=0.46,reach=2.5))
}

