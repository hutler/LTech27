#pragma once
#include "../plugin.h"
#include <map>
#include "asset_tiles.h"
#include "content_files.h"
#include "content_drag.h"

namespace studio::content {
enum Control { folders=1, assets, search, typeFilter, location, status, back, forward, up, viewMode=12, assetGrid=15 };
enum Action { newFolder=100,newScene,newPrefab,newDas,newLua,newMap,openItem,information,renameItem,duplicateItem,
              copyItem,cutItem,pasteItem,moveTo,copyTo,trashItem,restoreItem,reimportItem,revealItem,importFile };

struct Entry {
    xn::ui::Id id;
    enum Kind { folder, map, scene, sublevel, other, prefab, das, lua, texture, sound } kind;
    std::string asset;
};

struct Catalog {
    std::map<fs::path,Entry> entries;
    std::map<xn::ui::Id,fs::path> paths;
    std::map<std::string,fs::path> prefabs;
    bool isFolder(const fs::path& path) const;
    fs::path pathFor(xn::ui::Id id) const;
};

class Browser {
public:
    explicit Browser(EditorHost& host):host(host) {}
    xn::ui::Form form();
    void refresh(const fs::path& reveal={},bool enterFolder=true);
    fs::path selected() const;
    fs::path resolvePrefab(const std::string& id) const;
    const fs::path& currentFolder() const { return current; }
    void activate();
    void addCommands(Plugin& plugin);
private:
    EditorHost& host;
    std::shared_ptr<const Catalog> catalog=std::make_shared<Catalog>();
    fs::path project,root,current;
    std::vector<fs::path> history;
    size_t cursor=0;
    int nextId=1,filter=0;
    std::wstring query;
    std::vector<xn::ui::Id> visible;
    AssetPreviews previews;
    ContentDrag drag;
    std::vector<xn::ui::Id> folderRows;
    using Paths=std::vector<fs::path>;
    struct Naming {
        int tile=0,previous=0;
        fs::path directory;
        Paths originals;
        AssetType type=AssetType::folder;
        Entry::Kind kind=Entry::folder;
        std::wstring initial,suffix;
    };
    std::optional<Naming> naming;
    void beginNaming(Action action,const Paths& items,const fs::path& parent);
    bool commitName(const std::wstring& name);
    void cancelName();
    struct Drop {Paths source;fs::path destination;bool copy=false;} pendingDrop;
    fs::path pendingPrefab;
    POINT dropPoint{};
    bool tileMode=true;
    Paths clipboard;
    std::optional<Paths> contextItems;
    fs::path contextFolder;
    bool cutting=false;

    void visit(const fs::path& folder);
    void moveInHistory(int direction);
    int historyPosition(int direction) const;
    void navigate(const fs::path& folder);
    void showAssets(xn::ui::Id select=0);
    void resetFilter();
    int selectedId(xn::ui::FormView& view) const;
    fs::path actionTarget() const;
    Paths selection() const;
    Paths actionItems() const;
    void contextPopup(Paths items,fs::path destination,HWND anchor,POINT screen);
    bool canPerform(Action action) const;
    void perform(Action action);
    void dispatchAction(Action action);
    void bindActionMenus(xn::ui::Widget& tree,xn::ui::Widget& table);
    void inspect(const fs::path& item);
    void editScript(const fs::path& item);
};
}
