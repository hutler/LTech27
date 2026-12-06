options gen2
module grunt
require ../common/catalog.das as catalog
require ../common/enemy.das as enemy

[init]
def install() {
    catalog::define_actor("quake.grunt","Grunt","soldier",
        catalog::ActorSpec(health=55,radius=0.34,height=0.63,hurt=@@enemy::take_damage))
    catalog::bind_species("quake.grunt","monster_army",0,
        catalog::SpeciesSpec(windup=22,recovery=76,damage=7,chest=1.15,speed=2.9,reach=13.0,mode=0,
            attack=int4(-1,0,0,2)))
    catalog::alias_enemy("monster_enforcer",0)
}

