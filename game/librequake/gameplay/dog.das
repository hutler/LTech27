options gen2
module dog
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.dog","Dog","dog",
        catalog::ActorSpec(health=25,radius=0.32,height=0.22,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.dog","monster_dog",3,
        catalog::SpeciesSpec(windup=8,recovery=45,damage=9,chest=0.5,speed=5.1,reach=1.5,mode=3,
            attack=int4(-1,0,1,1)))
}

