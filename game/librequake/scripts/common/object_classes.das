options gen2
module object_classes
require ./catalog.das as catalog

struct ObjectPlacement {
    level, key, classname : string
    origin : float3
}

var placements : array<ObjectPlacement>

def public register_class(classname, model : string; on_spawn : function<(key : string) : int>;
                          on_touch : function<(state : int; delta : float3) : int4>) {
    catalog::define_contact(classname,model,catalog::TouchSpec(spawn=on_spawn,touch=on_touch))
}

def public place_object(level, key, classname : string; origin : float3) {
    if (key == "" || !catalog::has_role(classname,5)) { panic("Invalid pickup placement {key}") }
    for (p in placements) {
        if (p.level == level && p.key == key) { panic("Duplicate placement {key} on {level}") }
    }
    placements |> push(ObjectPlacement(level = level, key = key, classname = classname, origin = origin))
}

def public model_for(classname : string) : string {
    return catalog::has_role(classname,5) ? catalog::definition(catalog::resolve(classname)).model : ""
}
def public on_spawn(classname, key : string) : int { return invoke(catalog::definition(catalog::resolve(classname)).contact.spawn, key) }
def public on_touch(classname : string; state : int; delta : float3) : int4 {
    if (!catalog::has_role(classname,5)) { return int4(0) }
    return invoke(catalog::definition(catalog::resolve(classname)).contact.touch, state, delta)
}
def public placement_count() : int { return length(placements) }
def public placement(i : int) : ObjectPlacement { return placements[i] }

