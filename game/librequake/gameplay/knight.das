options gen2
module knight
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.knight","Knight","knight",
        catalog::ActorSpec(health=75,radius=0.34,height=0.58,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.knight","monster_knight",4,
        catalog::SpeciesSpec(windup=18,recovery=53,damage=15,chest=1.12,speed=3.8,reach=1.7,mode=4,
            attack=int4(-1,0,1,6)))
}

