#include "modules.h"
#include "toolbar.h"
#include "editor_menus.h"
#include "layout.h"
#include "studio_theme.h"
#include "plugins/level_views.h"
#include <xn/dock.hpp>
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <optional>

namespace {
using namespace xn;
using namespace studio;
std::wstring wide(const std::string& value) { return fs::u8path(value).wstring(); }

std::wstring errorText(const std::exception& e) {
    try { return wide(e.what()); }
    catch (const std::system_error&) {
        int size=MultiByteToWideChar(CP_ACP,0,e.what(),-1,nullptr,0);
        std::wstring result(size,L'\0');
        if (size) MultiByteToWideChar(CP_ACP,0,e.what(),-1,result.data(),size);
        return result;
    }
}

fs::path preferencesFolder() {
    PWSTR folder=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&folder)))
        throw std::runtime_error("Cannot locate user settings");
    fs::path path(folder);
    CoTaskMemFree(folder);
    return path/L"LTech27/Studio";
}

std::optional<fs::path> chooseFile(bool project,bool create,const fs::path& directory) {
    wchar_t buffer[32768]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner=GetActiveWindow();
    dialog.lpstrTitle=project?(create?L"New Project — Choose a Project Folder":L"Open Project")
                             :(create?L"Create Map in Content":L"Open Map from Content");
    dialog.lpstrFilter=project?L"LTech27 Projects (*.ltproject)\0*.ltproject\0":L"LTech27 Maps (*.ltmap)\0*.ltmap\0";
    dialog.lpstrDefExt=project?L"ltproject":L"ltmap";
    dialog.lpstrInitialDir=directory.empty()?nullptr:directory.c_str();
    dialog.lpstrFile=buffer;
    dialog.nMaxFile=static_cast<DWORD>(std::size(buffer));
    dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(create?0:OFN_FILEMUSTEXIST);
    if (create?GetSaveFileNameW(&dialog):GetOpenFileNameW(&dialog)) return fs::path(buffer);
    if (CommDlgExtendedError()) throw std::runtime_error("Cannot open file dialog");
    return {};
}

fs::path pluginDirectory() {
    std::wstring path(32768,L'\0');
    const DWORD count=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
    if (!count || count>=path.size()) throw std::runtime_error("Cannot locate Studio executable");
    path.resize(count);
    return fs::path(path).parent_path()/L"plugins";
}

class StudioWindow final : public EditorHost, public EditorInteraction, public ViewportProvider {
    // All captured callbacks and views are destroyed before their DLLs.
    Modules modules;
    std::unique_ptr<Registry> registry;
    fs::path prefs;
    dock::Workspace ws{L"LTech27 Studio",studioTheme};
    fs::path project;
    std::optional<Map> map;
    std::vector<fs::path> recent;
    std::unique_ptr<Toolbar> toolbar;

    template<class Action> void handle(Action action) {
        try { action(); }
        catch (const std::exception& e) {
            MessageBoxW(GetActiveWindow(),errorText(e).c_str(),L"LTech27 Studio",MB_OK|MB_ICONERROR);
        }
    }

    void remember() {
        recent.erase(std::remove(recent.begin(),recent.end(),project),recent.end());
        recent.insert(recent.begin(),project);
        if (recent.size()>8) recent.resize(8);
        Json list=Json::array();
        for (const auto& file:recent) list.push_back(file.u8string());
        writeFile(prefs/L"recent.json",list.dump(2)+"\n",true);
    }

    bool leaveMap() {
        if (!map || !map->dirty()) return true;
        int answer=MessageBoxW(GetActiveWindow(),L"Save changes to the current map?",L"LTech27 Studio",
                               MB_YESNOCANCEL|MB_ICONQUESTION);
        if (answer==IDYES) { map->save(); changed(Change::properties); }
        return answer==IDYES || answer==IDNO;
    }

    void switchProject(const fs::path& file,bool create) {
        if (!leaveMap()) return;
        const auto opened=create?studio::createProject(file):studio::openProject(file);
        project=opened;
        map.reset();
        handle([&]{remember();});
        changed(Change::document);
    }

    void switchMap(const fs::path& file,bool create) {
        if (!leaveMap()) return;
        Map next=create?studio::createMap(project,file):studio::openMap(project,file);
        map=std::move(next);
        changed(Change::document);
    }

    const fs::path& projectFile() const override { return project; }
    const std::vector<fs::path>& recentProjects() const override { return recent; }
    Map* document() override { return map?&*map:nullptr; }
    const std::string& activeMode() const override { return registry->mode(); }
    void selectMode(const std::string& id) override {
        handle([&]{
            if (id!=activeMode() && registry->select(id)) {
                toolbar->modeChanged();
                changed(Change::mode);
            }
        });
    }
    ui::FormView* form(int id) override { return ws.form(id); }
    std::unique_ptr<ViewportRenderer> createViewports(LevelViews& views) override {return makeWickedViewports(views);}
    void openProjectFile(const fs::path& file) override { switchProject(file,false); }
    void openMapFile(const fs::path& file) override { switchMap(file,false); }
    void chooseProject(bool create) override {
        if (auto file=chooseFile(true,create,project.parent_path())) switchProject(*file,create);
    }
    void chooseMap(bool create) override {
        if (project.empty()) return;
        if (auto file=chooseFile(false,create,project.parent_path()/L"Content/Maps")) switchMap(*file,create);
    }
    void showPanel(int panel) override {
        // XnWidgets includes inactive tabs in isPanelVisible(). Reveal one in its original tab group.
        auto* view=dynamic_cast<ui::win32::EmbeddedForm*>(ws.form(panel));
        if (view && IsWindowVisible(view->window())) return;
        if (ws.isPanelVisible(panel)) ws.setPanelVisible(panel,false);
        ws.setPanelVisible(panel,true);
    }
    fs::path chooseAssetFile(const std::wstring& title,const std::wstring& extension) override {
        auto files=pickAssets(title,extension,false);
        return files.empty()?fs::path{}:files.front();
    }
    std::vector<fs::path> chooseAssetFiles(const std::wstring& title,const std::wstring& extension) override {
        return pickAssets(title,extension,true);
    }
    std::vector<fs::path> pickAssets(const std::wstring& title,const std::wstring& extension,bool multiple) {
        std::wstring filter=title+L" (*."+extension+L")";
        filter.push_back(L'\0');
        filter+=L"*."+extension;
        filter.push_back(L'\0');
        wchar_t buffer[32768]{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=GetActiveWindow();
        dialog.lpstrTitle=title.c_str();
        dialog.lpstrFilter=filter.c_str();
        dialog.lpstrFile=buffer;
        dialog.nMaxFile=static_cast<DWORD>(std::size(buffer)-1); // Reserve the trailing zero for a single-file result.
        dialog.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST;
        if (multiple) dialog.Flags|=OFN_ALLOWMULTISELECT;
        if (GetOpenFileNameW(&dialog)) {
            const fs::path first(buffer);
            const auto* name=buffer+wcslen(buffer)+1;
            if (!multiple || !*name) return {first};
            std::vector<fs::path> files;
            for (;*name;name+=wcslen(name)+1) files.push_back(first/name);
            return files;
        }
        if (CommDlgExtendedError()) throw std::runtime_error("Cannot open asset file dialog");
        return {};
    }
    void changed(Change change) override {
        for (const auto& plugin:registry->plugins()) if (plugin.refresh) plugin.refresh(change);
        toolbar->refresh();
        ws.repaint();
    }
    void execute(const std::string& id) override {
        handle([&]{registry->execute(id);});
        toolbar->refresh();
    }
    void repaint() override { ws.repaint(); }
    const AssetImporter* importerFor(const fs::path& f) const override {return registry->importerFor(f);}
    fs::path resolveAsset(const std::string& id) const override {return registry->resolveAsset(id);}
    bool dropAsset(int x,int y,const DragAsset& asset,bool commit) override {
        bool accepted=false;
        handle([&]{accepted=registry->drop(SurfaceQuery::at(x,y),asset,commit);});
        return accepted;
    }

public:
    int run(const fs::path& initial,const fs::path& initialMap,bool checkOnly) {
        if (!checkOnly) prefs=preferencesFolder();
        if (!checkOnly && fs::exists(prefs/L"recent.json")) {
            const auto stored=Json::parse(readFile(prefs/L"recent.json"),nullptr,false);
            if (stored.is_array()) for (const auto& p:stored) {
                if (p.is_string() && recent.size()<8) recent.push_back(fs::u8path(p.get<std::string>()));
            }
        }
        auto plugins=modules.load(pluginDirectory(),*this);
        auto locations=modules.commandMenus();
        plugins.push_back(workspaceCommands(locations,[this]{ws.requestClose();},*this));
        registry=std::make_unique<Registry>(std::move(plugins));
        EditorMenus menus(*registry,*this,locations);
        toolbar=std::make_unique<Toolbar>(*registry,*this,modules.commandIcons());
        std::vector<int> panels;
        for (const auto& plugin:registry->plugins()) for (const auto& panel:plugin.panels) {
            if (!ws.addPanel(panel)) throw std::runtime_error("Invalid panel in " + plugin.id);
            panels.push_back(panel.id);
        }
        std::sort(panels.begin(),panels.end());
        if (panels.empty()) {
            ui::Form empty;
            empty.content=ui::label(L"No editor panels are installed.");
            panels.push_back(1);
            if (!ws.addPanel({panels.front(),L"Studio",std::move(empty)})) return 1;
        } else {
            if (!checkOnly) {
                const auto layout=prefs/L"workspace.layout";
                if (!fs::exists(layout)) writeFile(layout,initialLayout,false);
                if (!ws.setLayoutFile(layout)) return 1;
            }
        }
        if (!ws.setViewMenu(L"View",panels,L"Reset Panel Layout")) return 1;
        std::vector<dock::WorkspaceCommand> commands;
        for (const auto* command:registry->commands()) if (command->shortcut.key)
            commands.push_back({command->shortcut,[&menus,command]{menus.dispatch(*command);}});
        if (!ws.setCommands(std::move(commands))) return 1;
        if (checkOnly) {
            if (registry->modes().empty()) toolbar->makeForm({},false);
            for (const auto* mode:registry->modes()) {
                toolbar->makeForm(mode->id,false);
                toolbar->makeForm(mode->id,true);
            }
            return 0;
        }
        WorkspaceBand::current=toolbar.get();
        WorkspaceMenus::current=&menus;
        dock::WorkspaceEvents events;
        events.onOpened=[&] {
            handle([&]{changed(Change::document);});
            if (!initial.empty()) handle([&]{
                switchProject(initial,false);
                if (!initialMap.empty()) switchMap(initialMap,false);
            });
        };
        events.onCloseRequest=[this](dock::CloseRequest request) {
            if (!request.exitsWorkspace) return dock::CloseDecision::proceed;
            bool proceed=false;
            handle([&]{proceed=leaveMap();});
            return proceed?dock::CloseDecision::proceed:dock::CloseDecision::cancel;
        };
        return ws.run({panels},events);
    }
};
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    bool checkOnly=false;
    try {
        int argc=0;
        auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
        if (!argv) return 1;
        const auto project=argc>=2?fs::path(argv[1]):fs::path{};
        const auto map=argc==3?fs::path(argv[2]):fs::path{};
        checkOnly=project==L"--check-shell";
        LocalFree(argv);
        if (argc>3 || (checkOnly && !map.empty())) return 2;
        return StudioWindow{}.run(project,map,checkOnly);
    } catch (const std::exception& e) {
        if (!checkOnly) MessageBoxW(nullptr,errorText(e).c_str(),L"LTech27 Studio",MB_OK|MB_ICONERROR);
        return 1;
    }
}
