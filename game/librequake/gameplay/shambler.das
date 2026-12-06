options gen2
module shambler
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.shambler","Shambler","shambler",
        catalog::ActorSpec(health=180,radius=0.64,height=0.87,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.shambler","monster_shambler",2,
        catalog::SpeciesSpec(windup=48,recovery=96,damage=23,chest=1.75,speed=1.9,reach=11.0,mode=2,
            attack=int4(-1,0,3,5)))
}

