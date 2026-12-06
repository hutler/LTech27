#include "submap_script.h"
#include "../stream_commands.h"

SubmapScript::SubmapScript(const std::string& path)
    : module_(std::filesystem::u8path(path),{&update_},"world streaming",{},false,streaming::bindCommands) {}
bool SubmapScript::tick(WorldDocument& world) {
    streaming::Commands commands{
        [&](const char* name){return world.load(world.resolveName(name));},
        [&](const char* name){return world.unload(world.resolveName(name),true);},
        [&](const char* name){return int(world.phase(world.resolveName(name)));}};
    streaming::Scope scope(commands);
    return update_();
}

