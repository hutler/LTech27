options gen2
require ltech_stream

[export]
def on_trigger_enter(trigger_guid : string; player : uint; target : string) : bool {
    return load_submap(target)
}
