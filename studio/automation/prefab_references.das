options gen2
require ltech_studio

[export]
def run(assetId : string) : string {
    return prefab_references(assetId)
}
