options gen2
module zombie
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.zombie","Zombie","zombie",
        catalog::ActorSpec(health=65,radius=0.35,height=0.57,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.zombie","monster_zombie",7,
        catalog::SpeciesSpec(windup=32,recovery=93,damage=13,chest=1.1,speed=1.4,reach=11.0,mode=6,
            attack=int4(0,9,1,9)))
}

