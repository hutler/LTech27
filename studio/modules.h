#pragma once
#include "plugin.h"
#include "toolbar_icons.h"
#include <windows.h>

namespace studio {
class Modules {
public:
    Modules() = default;
    Modules(const Modules&) = delete;
    Modules& operator=(const Modules&) = delete;
    ~Modules();
    std::vector<Plugin> load(const fs::path& directory, EditorHost& host);
    const CommandIcons& commandIcons() const { return icons; }
    const std::map<std::string,CommandMenu>& commandMenus() const { return menus; }
private:
    std::map<std::string,CommandMenu> menus;
    CommandIcons icons;
    std::vector<HMODULE> handles;
};
}
