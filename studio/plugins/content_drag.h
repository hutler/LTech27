#pragma once
#include "../document.h"
#include <windows.h>
#include <commctrl.h>
#include <functional>

namespace studio::content {
class ContentDrag {
public:
    ~ContentDrag();
    void bind(HWND form,HWND folderTree,HWND assetList,HWND tileGrid,bool tiles);
    std::function<fs::path(bool tree,int row)> pathAt;
    using Paths=std::vector<fs::path>;
    void beginTiles(Paths paths);
    void finishTiles(POINT screen,bool commit);
    std::function<Paths(int row)> listSelection;
    std::function<bool(const Paths&,const fs::path&,bool copy)> accepts;
    std::function<void(const Paths&,const fs::path&,bool copy)> drop;
    std::function<bool(const fs::path&,POINT,bool commit)> panelDrop;
    std::function<fs::path(POINT)> tileAt;
    std::function<bool(HWND,POINT)> context;
    std::function<void(bool)> editKey;
    std::function<void()> activate;
private:
    HWND parent=nullptr,tree=nullptr,list=nullptr,grid=nullptr;
    Paths source;
    fs::path destination;
    bool fromTiles=false,copyModifier=false;
    bool tiled=false;
    int hotRow=-1;
    bool overPanel=false;
    void detach();
    void cancel();
    void hover(POINT screen,bool copy);
    static int treeRow(HWND tree,HTREEITEM item);
    static LRESULT CALLBACK events(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
};
}
