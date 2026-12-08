#include "content_browser.h"
#include "scene_import.h"
#include "../layout.h"
#include "../native_control.h"
#include <algorithm>

namespace studio::content {
namespace ui=xn::ui;
namespace {
Entry::Kind classify(const fs::path& path,bool directory,const AssetImporter* importer) {
    if (directory) return Entry::folder;
    const auto ext=path.extension().wstring();
    if (isPrefab(path)) return Entry::prefab;
    if (!_wcsicmp(ext.c_str(),L".das")) return Entry::das;
    if (!_wcsicmp(ext.c_str(),L".lua")) return Entry::lua;
    if (!_wcsicmp(ext.c_str(),L".ltmap")) return Entry::map;
    if (!_wcsicmp(ext.c_str(),L".wiscene")) return Entry::scene;
    if (!_wcsicmp(ext.c_str(),L".ltsegment")) return Entry::sublevel;
    if (importer && importer->nativeType=="texture") return Entry::texture;
    if (importer && importer->nativeType=="sound") return Entry::sound;
    return Entry::other;
}
const wchar_t* typeName(Entry::Kind kind) {
    constexpr const wchar_t* names[]={L"Folder",L"Map",L"Wicked Scene",L"Sublevel",L"File",L"Prefab",L"daScript",L"Lua Script",L"Texture",L"Sound"};
    return names[kind];
}
Glyph artwork(Entry::Kind kind) {
    constexpr Glyph glyphs[]={Glyph::openProject,Glyph::openMap,Glyph::scene,Glyph::sublevel,Glyph::file,Glyph::prefab,Glyph::script,Glyph::script,Glyph::file,Glyph::file};
    return glyphs[kind];
}
bool matches(const fs::path& path,const std::wstring& query) {
    if (query.empty()) return true;
    const auto name=path.filename().wstring();
    return FindNLSStringEx(LOCALE_NAME_INVARIANT,FIND_FROMSTART|NORM_IGNORECASE,name.c_str(),-1,
                           query.c_str(),-1,nullptr,nullptr,nullptr,0)>=0;
}
ui::Widget tool(Control id,const wchar_t* name,Glyph glyph) {
    auto button=ui::iconButton(id,name,std::make_shared<ui::Icon>(drawGlyph(glyph)));
    button.iconOnly=true;
    button.tooltip=name;
    return button;
}
}

bool Catalog::isFolder(const fs::path& path) const {
    const auto it=entries.find(path);
    return it!=entries.end() && it->second.kind==Entry::folder;
}
fs::path Catalog::pathFor(ui::Id id) const {
    const auto it=paths.find(id);
    return it==paths.end()?fs::path{}:it->second;
}
fs::path Browser::selected() const {
    auto* panel=host.form(contentPanel);
    return panel?catalog->pathFor(selectedId(*panel)):fs::path{};
}
int Browser::selectedId(ui::FormView& view) const {
    if (tileMode) if (auto* controller=view.tiles(assetGrid)) return controller->selectedId();
    return view.selectedTableRowId(assets);
}
fs::path Browser::resolvePrefab(const std::string& id) const {
    auto it=catalog->prefabs.find(id);
    return it==catalog->prefabs.end()?fs::path{}:it->second;
}
void Browser::resetFilter() {
    query.clear();
    filter=0;
    auto& view=*host.form(contentPanel);
    view.setTextSilently(search,L"");
    view.setSelectedIndex(typeFilter,0);
}
void Browser::visit(const fs::path& dir) {
    if (!catalog->isFolder(dir) || dir==current) return;
    current=dir;
    if (!history.empty()) history.resize(cursor+1);
    history.push_back(dir);
    cursor=history.size()-1;
}
int Browser::historyPosition(int direction) const {
    for (int i=int(cursor)+direction;i>=0 && i<int(history.size());i+=direction)
        if (history[i]!=current && catalog->isFolder(history[i])) return i;
    return -1;
}
void Browser::moveInHistory(int direction) {
    const int next=historyPosition(direction);
    if (next<0) return;
    cursor=size_t(next);
    current=history[cursor];
    resetFilter();
    showAssets();
}
void Browser::navigate(const fs::path& folder) {
    if (current==folder || !catalog->isFolder(folder)) return;
    visit(folder);
    resetFilter();
    showAssets();
}
void Browser::refresh(const fs::path& reveal,bool enterFolder) {
    const bool switched=project!=host.projectFile();
    const fs::path previous=switched?fs::path{}:selected();
    if (switched) {
        naming.reset();
        project=host.projectFile();
        root=project.empty()?fs::path{}:project.parent_path()/L"Content";
        current.clear();
        history.clear();
        clipboard.clear();
        cursor=0;
        resetFilter();
    }
    auto next=std::make_shared<Catalog>();
    auto add=[&](const fs::path& path,bool dir) {
        const auto old=catalog->entries.find(path);
        const int id=!switched && old!=catalog->entries.end()?old->second.id:nextId++;
        Entry entry{id,classify(path,dir,host.importerFor(path))};
        if (entry.kind==Entry::prefab) {
            try {entry.asset=assetId(path);}
            catch (const std::exception&) {} // An invalid sidecar must not hide other assets.
            if (!entry.asset.empty()) {
                auto [it,unique]=next->prefabs.emplace(entry.asset,path);
                if (!unique) it->second.clear(); // Ambiguous IDs cannot be linked.
            }
        }
        next->entries.emplace(path,std::move(entry));
        next->paths.emplace(id,path);
    };
    if (!root.empty()) {
        add(root,true);
        for (fs::recursive_directory_iterator it(root,fs::directory_options::skip_permission_denied),end;it!=end;++it) {
            const auto flags=GetFileAttributesW(it->path().c_str());
            if (flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT)) {
                it.disable_recursion_pending();
                continue;
            }
            if (!isInternalFile(it->path())) add(it->path(),(flags&FILE_ATTRIBUTE_DIRECTORY)!=0);
            else it.disable_recursion_pending();
        }
    }
    catalog=next;
    previews.clear();
    static const auto folderIcon=std::make_shared<ui::Icon>(drawGlyph(Glyph::openProject));
    std::map<fs::path,int> indices;
    std::vector<ui::TreeNode> nodes;
    folderRows.clear();
    for (const auto& [path,entry]:catalog->entries) if (entry.kind==Entry::folder) {
        const int parent=path==root?-1:indices.at(path.parent_path());
        indices.emplace(path,int(nodes.size()));
        nodes.push_back({parent,path.filename().wstring(),folderIcon,{},entry.id});
        folderRows.push_back(entry.id);
    }
    host.form(contentPanel)->setTreeNodes(folders,std::move(nodes));
    if (!root.empty() && !catalog->isFolder(current)) {
        auto nearest=current;
        while (!nearest.empty() && nearest!=root && !catalog->isFolder(nearest)) nearest=nearest.parent_path();
        visit(catalog->isFolder(nearest)?nearest:root);
    }
    const auto target=catalog->entries.find(reveal.empty()?previous:reveal);
    if (!reveal.empty() && target!=catalog->entries.end()) {
        visit(enterFolder && target->second.kind==Entry::folder?reveal:reveal.parent_path());
        resetFilter();
    }
    showAssets(target==catalog->entries.end()?0:target->second.id);
    host.changed(Change::assets);
}
void Browser::showAssets(ui::Id select) {
    auto& view=*host.form(contentPanel);
    auto* native=dynamic_cast<NativeControl*>(&view);
    const HWND list=native?native->widgetWindow(assets):nullptr;
    std::vector<ui::Id> detailSelection;
    if (list) {
        SetWindowLongPtrW(list,GWL_STYLE,GetWindowLongPtrW(list,GWL_STYLE)&~LVS_SINGLESEL);
        for (int row=-1;(row=ListView_GetNextItem(list,row,LVNI_SELECTED))>=0;)
            if (size_t(row)<visible.size()) detailSelection.push_back(visible[row]);
    }
    visible.clear();
    const bool recursive=!query.empty() || filter>0;
    for (const auto& [path,e]:catalog->entries) {
        if (path==current) continue;
        if (recursive) {
            const auto relative=path.lexically_relative(current);
            if (relative.empty() || *relative.begin()==L"..") continue;
        } else if (path.parent_path()!=current) continue;
        if ((filter>0 && int(e.kind)!=filter) || !matches(path,query)) continue;
        visible.push_back(e.id);
    }
    auto before=[&](int a,int b) {
        const auto& left=catalog->paths.at(a);
        const auto& right=catalog->paths.at(b);
        const bool lf=catalog->isFolder(left),rf=catalog->isFolder(right);
        if (lf!=rf) return lf;
        const int cmp=_wcsicmp(left.filename().c_str(),right.filename().c_str());
        return cmp?cmp<0:left<right;
    };
    std::sort(visible.begin(),visible.end(),before);
    ui::TableRows rows{visible,[data=catalog,base=root,tiles=tileMode](int id,int col) {
        const auto& path=data->paths.at(id);
        const auto kind=data->entries.at(path).kind;
        if (col==1) return std::wstring(typeName(kind));
        if (col==2) return path.parent_path().lexically_relative(base.parent_path()).generic_wstring();
        if (tiles && kind==Entry::prefab) return path.stem().stem().wstring();
        if (tiles && kind!=Entry::folder && kind!=Entry::other) return path.stem().wstring();
        return path.filename().wstring();
    }};
    const bool selectedVisible=std::find(visible.begin(),visible.end(),select)!=visible.end();
    const int selection=selectedVisible?select:0;
    if (auto* controller=view.tiles(assetGrid)) {
        ui::TileItems snapshot;
        const bool draft=naming && naming->originals.empty() && naming->directory==current;
        const int draftId=draft?naming->tile:0;
        const auto draftKind=draft?naming->kind:Entry::other;
        snapshot.items.reserve(visible.size()+draft);
        if (draft) snapshot.items.push_back({draftId,naming->initial,typeName(draftKind)});
        for (auto id:visible) {
            const auto& path=catalog->paths.at(id);
            const auto kind=catalog->entries.at(path).kind;
            auto name=kind==Entry::prefab?path.stem().stem():kind==Entry::other || kind==Entry::folder?path.filename():path.stem();
            snapshot.items.push_back({id,name.wstring(),typeName(kind)});
        }
        snapshot.thumbnail=[this,data=catalog,draftId,draftKind](int id,int pixels) {
            if (id==draftId) return previews.get(artwork(draftKind),{},pixels);
            const auto& path=data->paths.at(id);
            const auto kind=data->entries.at(path).kind;
            return previews.get(artwork(kind),kind==Entry::scene || kind==Entry::prefab?path:fs::path{},pixels);
        };
        controller->setItems(std::move(snapshot));
        if (selection && controller->selectedId()!=selection) controller->select(selection);
    }
    view.setTableRows(assets,std::move(rows));
    view.setSelectedTableRowId(assets,selection);
    if (native) {
        if (select && std::find(detailSelection.begin(),detailSelection.end(),select)!=detailSelection.end())
            for (size_t i=0;i<visible.size();++i)
                if (std::find(detailSelection.begin(),detailSelection.end(),visible[i])!=detailSelection.end())
                    ListView_SetItemState(list,int(i),LVIS_SELECTED,LVIS_SELECTED);
        const HWND tree=native->widgetWindow(folders),grid=native->widgetWindow(assetGrid);
        previews.bind(grid);
        drag.bind(GetParent(tree),tree,native->widgetWindow(assets),grid,tileMode);
    }
    view.setSelectedTreeId(folders,current.empty()?0:catalog->entries.at(current).id);
    view.setText(location,current.empty()?L"Content":current.lexically_relative(root.parent_path()).generic_wstring());
    std::wstring count=std::to_wstring(visible.size())+(visible.size()==1?L" item":L" items");
    if (current.empty()) count=L"Open a project to browse assets.";
    else if (visible.empty()) count=recursive?L"No matching assets":L"This folder is empty";
    view.setText(status,count);
    view.setEnabled(back,historyPosition(-1)>=0);
    view.setEnabled(forward,historyPosition(1)>=0);
    view.setEnabled(up,!current.empty() && current!=root);
}
void Browser::activate() {
    const auto path=actionTarget();
    const auto found=catalog->entries.find(path);
    if (found==catalog->entries.end()) return;
    if (found->second.kind==Entry::folder) navigate(path);
    if (found->second.kind==Entry::map) host.openMapFile(path);
    if (found->second.kind==Entry::das || found->second.kind==Entry::lua) editScript(path);
    if (found->second.kind==Entry::prefab || found->second.kind==Entry::scene || found->second.kind==Entry::other ||
        found->second.kind==Entry::texture || found->second.kind==Entry::sound) inspect(path);
}
ui::Form Browser::form() {
    drag.activate=[this]{host.execute("content.openSelection");};
    auto tree=ui::treeView(folders,{});
    tree.grow=true;
    auto table=ui::tableView(assets,ui::TableModel::keyed({{L"Name",190},{L"Type",110},{L"Path",230}},
        {{},[](int,int){return std::wstring{};}}));
    table.grow=true;
    bindActionMenus(tree,table);
    ui::TileOptions options;
    options.multiple=true;
    options.onDrag=[this](ui::TileDragPhase phase,const ui::TileEvent& event) {
        if (phase==ui::TileDragPhase::begin) {
            Paths paths;
            for (auto id:event.ids) {
                auto path=catalog->pathFor(id);
                if (path.empty()) return;
                paths.push_back(path);
            }
            drag.beginTiles(std::move(paths));
        } else drag.finishTiles({event.pointer.screenX,event.pointer.screenY},phase==ui::TileDragPhase::drop);
    };
    options.onContext=[this](const ui::TileEvent& event) {
        auto* native=dynamic_cast<NativeControl*>(host.form(contentPanel));
        if (!native) return;
        const auto item=catalog->pathFor(event.target);
        contextPopup(item.empty()?Paths{}:selection(),item.empty()?current:catalog->isFolder(item)?item:item.parent_path(),
                     native->widgetWindow(assetGrid),{event.pointer.screenX,event.pointer.screenY});
    };
    auto grid=ui::tileView(assetGrid,{},124,std::move(options));
    grid.grow=true;
    grid.contextMenu=table.contextMenu;
    auto views=ui::tabs(viewMode,{{L"Tiles",std::move(grid)},{L"Details",std::move(table)}});
    views.grow=true;
    auto searchBox=ui::textField(search,L"");
    searchBox.grow=true;
    auto right=ui::column({ui::row({ui::label(L"Search"),searchBox,
        ui::comboBox(typeFilter,{L"All Types",L"Maps",L"Wicked Scenes",L"Sublevels",L"Other Files",L"Prefabs",L"daScript",L"Lua Scripts",L"Textures",L"Sounds"},0)},5),std::move(views)},4);
    auto split=ui::splitter(0,ui::Axis::horizontal,ui::column({ui::label(L"Folders"),tree},4),right,{0.22,100,200});
    split.grow=true;
    ui::Form panel;
    panel.padding=6;
    panel.content=ui::column({ui::row({tool(back,L"Back",Glyph::back),tool(forward,L"Forward",Glyph::forward),
        tool(up,L"Parent Folder",Glyph::up),ui::label(L"Content",location)},4),
        split,ui::label(L"",status)},4);
    panel.onChange=[this](ui::FormView& view,int id) {
        if (id==folders) navigate(catalog->pathFor(view.selectedTreeId(folders)));
        else if (id==search || id==typeFilter || id==viewMode) {
            const int selection=selectedId(view);
            if (id==search) query=view.text(search);
            if (id==typeFilter) filter=view.selectedIndex(typeFilter);
            if (id==viewMode) tileMode=view.selectedIndex(viewMode)==0;
            showAssets(selection);
        }
    };
    panel.onAction=[this](ui::FormView&,int id) {
        if (id==assetGrid) {host.execute("content.openSelection");return;}
        if (id>=newFolder && id<=importFile) {dispatchAction(static_cast<Action>(id));return;}
        if (id==back || id==forward) moveInHistory(id==back?-1:1);
        else if (id==up) navigate(current.parent_path());
    };
    return panel;
}
}
