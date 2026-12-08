#include "content_drag.h"
#include <windowsx.h>

namespace studio::content {
ContentDrag::~ContentDrag() {detach();}
void ContentDrag::detach() {
    cancel();
    for (HWND window:{parent,tree,list,grid}) if (window) RemoveWindowSubclass(window,events,reinterpret_cast<UINT_PTR>(this));
    parent=tree=list=grid=nullptr;
}
void ContentDrag::bind(HWND form,HWND folderTree,HWND assetList,HWND tileGrid,bool tiles) {
    if (tiles!=tiled) cancel();
    tiled=tiles;
    if (parent==form && tree==folderTree && list==assetList && grid==tileGrid) return;
    detach();
    if (!form || !folderTree || !assetList || !tileGrid) return;
    tree=folderTree;list=assetList;grid=tileGrid;parent=form;
    for (HWND window:{parent,tree,list,grid})
        SetWindowSubclass(window,events,reinterpret_cast<UINT_PTR>(this),reinterpret_cast<DWORD_PTR>(this));
}
int ContentDrag::treeRow(HWND tree,HTREEITEM item) {
    TVITEMW info{};info.mask=TVIF_PARAM;info.hItem=item;
    return item && TreeView_GetItem(tree,&info)?static_cast<int>(info.lParam):-1;
}
void ContentDrag::cancel() {
    if (source.empty()) return;
    const bool owned=!fromTiles;
    fromTiles=false;
    source.clear();destination.clear();overPanel=false;
    if (tree) TreeView_SelectDropTarget(tree,nullptr);
    if (list && hotRow>=0) ListView_SetItemState(list,hotRow,0,LVIS_DROPHILITED);
    hotRow=-1;
    if (owned && GetCapture()==parent) ReleaseCapture();
}
void ContentDrag::beginTiles(Paths paths) {
    cancel();
    fromTiles=true;
    source=std::move(paths);
}
void ContentDrag::finishTiles(POINT screen,bool commit) {
    if (!fromTiles) return;
    if (commit) hover(screen,copyModifier);
    const auto paths=source;
    const auto dest=destination;
    const bool place=overPanel;
    cancel();
    if (!commit) return;
    if (place) panelDrop(paths.front(),screen,true);
    else if (!dest.empty()) drop(paths,dest,copyModifier);
}
void ContentDrag::hover(POINT screen,bool copy) {
    RECT rt{},rl{};GetWindowRect(tree,&rt);GetWindowRect(tiled?grid:list,&rl);
    fs::path candidate;
    HTREEITEM item=nullptr;
    int row=-1;
    overPanel=source.size()==1 && panelDrop && panelDrop(source.front(),screen,false);
    if (!overPanel && PtInRect(&rt,screen)) {
        TVHITTESTINFO hit{};hit.pt=screen;ScreenToClient(tree,&hit.pt);
        item=TreeView_HitTest(tree,&hit);
        if (item) candidate=pathAt(true,treeRow(tree,item));
    } else if (!overPanel && tiled && PtInRect(&rl,screen)) {
        POINT local=screen;ScreenToClient(grid,&local);
        candidate=tileAt(local);
        if (candidate.empty()) candidate=pathAt(false,-1);
    } else if (!overPanel && !tiled && PtInRect(&rl,screen)) {
        LVHITTESTINFO hit{};hit.pt=screen;ScreenToClient(list,&hit.pt);
        row=ListView_HitTest(list,&hit);
        candidate=pathAt(false,row);
    }
    const bool valid=!candidate.empty() && accepts(source,candidate,copy);
    destination=valid?candidate:fs::path{};
    TreeView_SelectDropTarget(tree,valid?item:nullptr);
    if (hotRow>=0 && hotRow!=row) ListView_SetItemState(list,hotRow,0,LVIS_DROPHILITED);
    hotRow=valid?row:-1;
    if (row>=0) ListView_SetItemState(list,row,valid?LVIS_DROPHILITED:0,LVIS_DROPHILITED);
    SetCursor(LoadCursorW(nullptr,overPanel?IDC_CROSS:valid?(copy?IDC_CROSS:IDC_HAND):IDC_NO));
}
LRESULT CALLBACK ContentDrag::events(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR ref) {
    auto& d=*reinterpret_cast<ContentDrag*>(ref);
    if (msg==WM_NCDESTROY) {
        d.cancel();
        RemoveWindowSubclass(hwnd,events,key);
        if (hwnd==d.parent) d.parent=nullptr;
        if (hwnd==d.tree) d.tree=nullptr;
        if (hwnd==d.list) d.list=nullptr;
        if (hwnd==d.grid) d.grid=nullptr;
    } else if (msg==WM_CONTEXTMENU && d.context &&
        d.context(reinterpret_cast<HWND>(wp),{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)})) {
        return 0;
    } else if (hwnd==d.grid) {
        if (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP) {
            d.copyModifier=(wp&MK_CONTROL)!=0;
            if (d.fromTiles && msg==WM_MOUSEMOVE) {
                POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
                ClientToScreen(hwnd,&pt);
                d.hover(pt,d.copyModifier);
            }
        } else if (msg==WM_KEYDOWN && (wp==VK_F2 || wp==VK_DELETE) && d.editKey) {
            d.editKey(wp==VK_DELETE);return 0;
        }
    } else if (hwnd==d.parent && msg==WM_NOTIFY && lp) {
        auto* n=reinterpret_cast<NMHDR*>(lp);
        if ((n->hwndFrom==d.list && n->code==LVN_KEYDOWN) || (n->hwndFrom==d.tree && n->code==TVN_KEYDOWN)) {
            const auto k=n->hwndFrom==d.list?reinterpret_cast<NMLVKEYDOWN*>(lp)->wVKey:reinterpret_cast<NMTVKEYDOWN*>(lp)->wVKey;
            if ((k==VK_F2 || k==VK_DELETE) && d.editKey) {d.editKey(k==VK_DELETE);return 0;}
            if (k==VK_RETURN && n->hwndFrom==d.list && d.activate) {d.activate();return 0;}
        }
        if (n->hwndFrom==d.list && n->code==NM_DBLCLK && reinterpret_cast<NMITEMACTIVATE*>(lp)->iItem>=0 && d.activate) {
            d.activate();return 0;
        }
        const bool tree=n->hwndFrom==d.tree && n->code==TVN_BEGINDRAGW;
        if (tree || (n->hwndFrom==d.list && n->code==LVN_BEGINDRAG)) {
            const int row=tree?treeRow(d.tree,reinterpret_cast<NMTREEVIEWW*>(lp)->itemNew.hItem):
                               reinterpret_cast<NMLISTVIEW*>(lp)->iItem;
            if (row>=0) {
                d.cancel();
                if (!tree && d.listSelection) d.source=d.listSelection(row);
                else if (auto path=d.pathAt(tree,row);!path.empty()) d.source={path};
                if (!d.source.empty()) SetCapture(d.parent);
            }
            return 0;
        }
    }
    if (!d.fromTiles && !d.source.empty()) {
        if ((msg==WM_KEYDOWN && wp==VK_ESCAPE) || msg==WM_CANCELMODE || (hwnd==d.parent && msg==WM_CAPTURECHANGED)) {
            d.cancel();return 0;
        }
        if (hwnd==d.parent && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
            POINT screen{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ClientToScreen(hwnd,&screen);
            const bool copy=(wp&MK_CONTROL)!=0;
            d.hover(screen,copy);
            if (msg==WM_LBUTTONUP) {
                const auto source=d.source;
                const auto dest=d.destination;
                const bool place=d.overPanel;
                d.cancel();
                if (place) d.panelDrop(source.front(),screen,true);
                else if (!dest.empty()) d.drop(source,dest,copy);
            }
            return 0;
        }
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
}
