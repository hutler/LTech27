#include "modules.h"
#include <algorithm>

namespace studio {
Modules::~Modules() { for (auto it=handles.rbegin(); it!=handles.rend(); ++it) FreeLibrary(*it); }

std::vector<Plugin> Modules::load(const fs::path& directory, EditorHost& host) {
    std::vector<fs::path> paths;
    if (!fs::exists(directory)) return {};
    for (const auto& entry : fs::directory_iterator(directory)) {
        if (entry.is_regular_file() && _wcsicmp(entry.path().extension().c_str(),L".dll")==0)
            paths.push_back(fs::absolute(entry.path()));
    }
    std::sort(paths.begin(),paths.end());
    std::vector<Plugin> result;
    handles.reserve(handles.size()+paths.size());
    for (const auto& path : paths) {
        const auto module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::system_error(GetLastError(),std::system_category(),"Loading " + path.u8string());
        handles.push_back(module);
        const auto entry=reinterpret_cast<RegisterPlugin>(GetProcAddress(module,"ltechRegisterPlugin"));
        if (!entry || !entry(pluginApiVersion,host,result.emplace_back()))
            throw std::runtime_error("Incompatible Studio plugin: " + path.u8string());
        const auto readIcon=reinterpret_cast<ReadToolbarIcon>(GetProcAddress(module,"ltechToolbarIcon"));
        const auto readMenu=reinterpret_cast<ReadCommandMenu>(GetProcAddress(module,"ltechCommandMenu"));
        if (readMenu) for (const auto& command:result.back().commands) {
            const auto group=readMenu(command.id.c_str());
            if (group!=CommandMenu::none) menus.emplace(command.id,group);
        }
        if (readIcon) for (const auto& command:result.back().commands) {
            if (!command.toolbar) continue;
            auto icon=std::make_shared<xn::ui::Icon>();
            if (readIcon(command.id.c_str(),*icon) && icon->rasterFor(1))
                icons.emplace(command.id,std::move(icon));
        }
    }
    return result;
}
}
