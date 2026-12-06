options gen2
module weapons
require ./catalog.das as catalog

def public profile(slot : int) : int2 {
    let w=catalog::gun(slot).weapon
    return int2(w.interval,w.starting)
}
def public weapon_name(slot : int) : string { return catalog::gun(slot).title }

