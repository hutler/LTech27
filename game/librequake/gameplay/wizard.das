options gen2
module wizard
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.wizard","Wizard","wizard",
        catalog::ActorSpec(health=65,radius=0.39,height=0.39,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.wizard","monster_wizard",5,
        catalog::SpeciesSpec(windup=26,recovery=65,damage=12,chest=0.88,speed=3.5,reach=14.0,mode=5,
            attack=int4(0,16,1,7)))
}

