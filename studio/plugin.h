#pragma once
#include "document.h"
#include "surface_point.h"
#include <xn/dock.hpp>
#include <cstdint>

namespace studio {
enum class Change { document, properties, mode, objects, assets };

struct AssetImporter {
    std::vector<std::wstring> extensions;
    std::wstring suffix; // Empty for a format consumed directly by Wicked.
    std::function<void(const fs::path& source,const fs::path& stagedOutput)> convert;
    std::string nativeType; // Browser type of files the plugin keeps in their original container.
};
struct DragAsset {std::string type,id,name;};

// Optional UI service. A headless host can supply paths without a native dialog.
struct EditorInteraction {
    virtual fs::path chooseAssetFile(const std::wstring& title,const std::wstring& extension) = 0;
    virtual std::vector<fs::path> chooseAssetFiles(const std::wstring& title,const std::wstring& extension) {
        const auto file=chooseAssetFile(title,extension);
        return file.empty()?std::vector<fs::path>{}:std::vector<fs::path>{file};
    }
    virtual void showPanel(int panel) = 0;
protected:
    ~EditorInteraction() = default;
};

// Services and model are owned by the UI thread. Panel IDs persist in dock layouts.
struct EditorHost {
    virtual const fs::path& projectFile() const = 0;
    virtual const std::vector<fs::path>& recentProjects() const = 0;
    virtual Map* document() = 0;
    virtual const std::string& activeMode() const = 0;
    virtual void selectMode(const std::string& id) = 0;
    virtual xn::ui::FormView* form(int panel) = 0;
    virtual void chooseProject(bool create) = 0;
    virtual void chooseMap(bool create) = 0;
    virtual void openProjectFile(const fs::path&) = 0;
    virtual void openMapFile(const fs::path&) = 0;
    virtual void changed(Change) = 0;
    virtual void execute(const std::string& command) = 0;
    virtual void repaint() = 0;
    virtual const AssetImporter* importerFor(const fs::path&) const {return nullptr;}
    virtual bool dropAsset(int screenX,int screenY,const DragAsset&,bool commit) {return false;}
    virtual fs::path resolveAsset(const std::string&) const {return {};}
protected:
    ~EditorHost() = default;
};

struct Command {
    std::string id;
    std::wstring label;
    int order = 0;
    std::function<void()> invoke;
    std::function<bool()> enabled;
    xn::ui::Shortcut shortcut{};
    std::string mode; // Empty for a global command.
    bool toolbar = true;
    std::function<bool()> checked;
};
struct Mode {
    std::string id;
    std::wstring label;
    int order = 0; // Lowest order is the initial mode. Ties use the stable ID.
};
struct Plugin {
    std::string id;
    std::vector<xn::dock::Panel> panels;
    std::vector<Mode> modes;
    std::vector<Command> commands;
    std::function<void(Change)> refresh;
    std::vector<AssetImporter> importers;
    std::function<bool(const SurfacePoint&,const DragAsset&,bool)> drop;
    std::function<fs::path(const std::string&)> resolveAsset;
};

inline constexpr std::uint32_t pluginApiVersion = 8;
using RegisterPlugin = bool (*)(std::uint32_t, EditorHost&, Plugin&);
// Optional export ltechToolbarIcon. Fill out with straight-alpha ARGB rasters.
using ReadToolbarIcon = bool (*)(const char* commandId,xn::ui::Icon& out);
enum class CommandMenu { none, file, edit };
// Optional export ltechCommandMenu. Menus dispatch through the command registry.
using ReadCommandMenu = CommandMenu (*)(const char* commandId);
// Each module exports extern "C" bool ltechRegisterPlugin(version, host, contributions).
// Use the Studio build's toolset, CRT, configuration and pinned XnWidgets headers.
}
