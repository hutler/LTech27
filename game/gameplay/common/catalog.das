options gen2
module catalog

let public pickup_role = 1
let public weapon_role = 2
let public actor_role = 3

struct public PickupSpec {
    grants : string
    radius, reach : float
}
struct public WeaponSpec {
    rounds, interval, pellets, damage : int
    slot : int = -1
    starting : int
    missile : int = -1
    impulse : float
    reach : float
    spread : function<(aim : float3; i : int) : float3>
}
struct public ActorSpec {
    health : int
    radius, height : float
    create_enemy : function<(id : int) : void>
    hurt : function<(hp, amount : int) : int>
}

struct public MoverSpec {
    use : function<(flags,keys,depth : int; on,busy : bool) : int>
    step : function<(offset,goal : float3; distance_per_tick : float) : float4>
}
struct public TouchSpec {
    spawn : function<(key : string) : int>
    touch : function<(state : int; delta : float3) : int4>
}
struct public ClassDef {
    name, title, model : string
    role : int
    pickup : PickupSpec
    weapon : WeaponSpec = WeaponSpec()
    actor : ActorSpec
    mover : MoverSpec
    contact : TouchSpec
}

struct public SpeciesSpec {
    windup, recovery, damage : int
    chest, speed, reach : float
    mode : int
    attack, far_attack : int4
    switch_distance : float
}
var guns : table<int; int>
var monsters : table<int; int>
var species : table<int; SpeciesSpec>
var aliases : table<string; int>
var definitions : array<ClassDef>
var by_name : table<string; int>

def define(d : ClassDef) {
    if (d.name == "" || (d.model == "" && d.role!=4) || key_exists(by_name,d.name)) { panic("Invalid or duplicate gameplay class {d.name}") }
    by_name[d.name] = length(definitions)
    definitions |> push(d)
}
def public define_pickup(name, title, model : string; p : PickupSpec) {
    if (p.grants == "" || p.radius <= 0.0 || p.reach <= 0.0) { panic("Invalid pickup {name}") }
    define(ClassDef(name=name,title=title,model=model,role=pickup_role,pickup=p))
}
def public define_weapon(name, title, model : string; w : WeaponSpec) {
    if (w.rounds < 1 || w.interval < 1 || w.damage <= 0 || (w.missile < 0 && (w.pellets < 1 || w.pellets > 64 || w.reach <= 0.0 || w.spread == null))) { panic("Invalid weapon {name}") }
    if (w.slot>=0) {
        if (key_exists(guns,w.slot)) { panic("Duplicate weapon slot {w.slot}") }
        guns[w.slot]=length(definitions)
    }
    define(ClassDef(name=name,title=title,model=model,role=weapon_role,weapon=w))
}
def public define_actor(name, title, model : string; a : ActorSpec) {
    if (a.health <= 0 || a.radius <= 0.0 || a.height <= 0.0 || a.hurt == null) { panic("Invalid actor {name}") }
    define(ClassDef(name=name,title=title,model=model,role=actor_role,actor=a))
}
def public resolve(name : string) : int {
    if (!key_exists(by_name,name)) { panic("Unknown gameplay class {name}") }
    return by_name[name]
}
def public definition(id : int) : ClassDef { return definitions[id] }
def public gun(slot : int) : ClassDef { if (!key_exists(guns,slot)) { panic("Unknown weapon slot {slot}") }; return definitions[guns[slot]] }
def public bind_species(name,bsp_name : string; slot : int; stats : SpeciesSpec) {
    if (name == bsp_name || key_exists(monsters,slot) || key_exists(aliases,bsp_name) || key_exists(aliases,name)) { panic("Duplicate enemy binding {bsp_name}") }
    monsters[slot]=resolve(name)
    species[slot]=stats
    aliases[name]=slot
    aliases[bsp_name]=slot
}
def public alias_enemy(name : string; slot : int) {
    if (!key_exists(monsters,slot) || key_exists(aliases,name)) { panic("Invalid enemy alias {name}") }
    aliases[name]=slot
}
def public species_for(name : string) : int { return key_exists(aliases,name) ? aliases[name] : -1 }
def public actor(slot : int) : ActorSpec { if (!key_exists(monsters,slot)) { panic("Unknown species {slot}") }; return definitions[monsters[slot]].actor }
def public behavior(slot : int) : SpeciesSpec { if (!key_exists(species,slot)) { panic("Unknown species {slot}") }; return species[slot] }
def public define_mover(name : string; spec : MoverSpec) {
    if (spec.use==null || spec.step==null) { panic("Missing mover handlers for {name}") }
    define(ClassDef(name=name,title=name,role=4,mover=spec))
}
def public define_contact(name,model : string; spec : TouchSpec) {
    if (spec.spawn==null || spec.touch==null) { panic("Missing touch handlers for {name}") }
    define(ClassDef(name=name,title=name,model=model,role=5,contact=spec))
}
def public has_role(name : string; role : int) : bool {
    return key_exists(by_name,name) && definitions[by_name[name]].role==role
}
def public mover(name : string) : MoverSpec { return definition(resolve(name)).mover }

