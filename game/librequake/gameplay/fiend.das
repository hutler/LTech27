options gen2
module fiend
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.fiend","Fiend","demon",
        catalog::ActorSpec(health=190,radius=0.5,height=0.65,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.fiend","monster_demon1",6,
        catalog::SpeciesSpec(windup=13,recovery=48,damage=22,chest=1.24,speed=5.0,reach=2.15,mode=4,
            attack=int4(-1,0,1,8)))
}

