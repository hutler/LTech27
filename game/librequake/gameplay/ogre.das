options gen2
module ogre
require math
require ../common/catalog.das as catalog

require ../common/enemy.das as enemy

class Ogre : Enemy {
    def Ogre() {
        sight=11.0
        speed=1.65
        reach=1.65
        windup_ticks=22
        recovery_ticks=60
        damage=14
    }
}
def spawn_ogre(id : int) { enemy::attach(id,new Ogre()) }

[init]
def install() {
    catalog::define_actor("quake.ogre","Ogre","ogre_rig",
        catalog::ActorSpec(health=105,radius=0.49,height=0.63,hurt=@@enemy::take_damage,create_enemy=@@spawn_ogre))
    catalog::bind_species("quake.ogre","monster_ogre",1,
        catalog::SpeciesSpec(windup=32,recovery=96,damage=17,chest=1.38,speed=1.9,reach=12.0,mode=1,
            attack=int4(-1,0,1,3),switch_distance=2.2,far_attack=int4(1,11,1,4)))
}

