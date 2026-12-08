#pragma once
#include "registry.h"
#include "workspace_band.h"
#include <map>

namespace studio {
using MenuLocations=std::map<std::string,CommandMenu>;
Plugin workspaceCommands(MenuLocations& locations,std::function<void()> exit,EditorHost& host);

class EditorMenus final : public WorkspaceMenus {
public:
    EditorMenus(Registry& registry,EditorHost& host,const MenuLocations& locations)
        :registry(registry),host(host),locations(locations) {}
    ~EditorMenus() { if (current==this) current=nullptr; }
    bool prepend(HMENU bar) override;
    void update(HMENU menu) override;
    bool invoke(HMENU menu,UINT position) override;
    void dispatch(const Command& command);
private:
    Registry& registry;
    EditorHost& host;
    const MenuLocations& locations;
    bool owns(HMENU menu) const;
};
}
