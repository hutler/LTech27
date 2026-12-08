#pragma once
#include "plugin.h"
#include <map>

namespace studio {
class Registry {
public:
    explicit Registry(std::vector<Plugin> plugins);
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;
    const std::vector<Plugin>& plugins() const { return plugins_; }
    const std::vector<const Mode*>& modes() const { return modes_; }
    const std::vector<const Command*>& commands() const { return commands_; }
    const std::string& mode() const { return active_; }
    bool select(const std::string& id);
    bool available(const Command& command) const;
    bool execute(const std::string& id) const;
    const AssetImporter* importerFor(const fs::path& file) const;
    bool drop(const SurfacePoint& point,const DragAsset& asset,bool commit) const;
    fs::path resolveAsset(const std::string& id) const;
    std::vector<const Command*> toolbar(const std::string& mode) const;
private:
    std::vector<Plugin> plugins_;
    std::vector<const Mode*> modes_;
    std::vector<const Command*> commands_;
    std::string active_;
    std::map<std::wstring,const AssetImporter*> importers_;
};
}
