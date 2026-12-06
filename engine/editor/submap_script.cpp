#include "submap_script.h"
#include "../stream_commands.h"

SubmapScript::SubmapScript(const QString& path)
    : module_(std::filesystem::path(path.toStdWString()),{&update_},"world streaming",{},false,streaming::bindCommands) {}
bool SubmapScript::tick(WorldDocument& world) {
    streaming::Commands commands{
        [&](const char* name){return world.load(world.resolveName(QString::fromUtf8(name)));},
        [&](const char* name){return world.unload(world.resolveName(QString::fromUtf8(name)),true);},
        [&](const char* name){return int(world.phase(world.resolveName(QString::fromUtf8(name))));}};
    streaming::Scope scope(commands);
    return update_();
}

