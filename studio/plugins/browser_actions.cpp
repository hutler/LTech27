#include "content_browser.h"
#include "scene_import.h"
#include "../asset_references.h"
#include "../layout.h"
#include "../native_control.h"
#include "../studio_theme.h"
#include "../write_lock.h"
#include <shlobj.h>
#include <fstream>
#include <algorithm>

namespace studio::content {
namespace ui=xn::ui;
namespace {
struct Tool {Action action;const char* command;const wchar_t* label;wchar_t key=0;};
struct Template {AssetType type;Entry::Kind kind;};
constexpr Template templates[]={{AssetType::folder,Entry::folder},{AssetType::scene,Entry::scene},
    {AssetType::prefab,Entry::prefab},{AssetType::das,Entry::das},{AssetType::lua,Entry::lua},{AssetType::map,Entry::map}};
constexpr Tool tools[]={
    {newFolder,"content.create.folder",L"Folder"},{newScene,"content.create.scene",L"Wicked Scene"},
    {newPrefab,"content.create.prefab",L"Prefab"},{newDas,"content.create.das",L"daScript"},
    {newLua,"content.create.lua",L"Lua Script"},{newMap,"content.create.map",L"Map"},
    {openItem,"content.item.open",L"Open"},{information,"content.item.info",L"Asset Details"},
    {renameItem,"content.item.rename",L"Rename…"},{duplicateItem,"content.item.duplicate",L"Duplicate",L'D'},
    {copyItem,"content.item.copy",L"Copy",L'C'},{cutItem,"content.item.cut",L"Cut",L'X'},
    {pasteItem,"content.item.paste",L"Paste Here",L'V'},{moveTo,"content.item.moveTo",L"Move To…"},
    {copyTo,"content.item.copyTo",L"Copy To…"},{trashItem,"content.item.trash",L"Move to Trash…"},
    {restoreItem,"content.item.restore",L"Restore Last Deleted"},{reimportItem,"content.item.reimport",L"Reimport From…"},
    {revealItem,"content.item.reveal",L"Show in Explorer"},{importFile,"content.import.file",L"Import Assets…"}
};
ui::Form dialog(const std::wstring& title) {
    ui::Form form;
    form.title=title;form.theme=studioTheme();
    return form;
}
std::optional<std::wstring> prompt(ui::FormView& parent,const std::wstring& title,const std::wstring& initial) {
    auto form=dialog(title);
    form.content=ui::column({ui::label(L"Name"),ui::textField(1,initial),
        ui::row({ui::space(),ui::button(2,L"Cancel",ui::ButtonRole::cancel),ui::button(3,L"OK",ui::ButtonRole::accept)})});
    std::optional<std::wstring> result;
    form.onAction=[&](ui::FormView& child,int id){if(id==3) result=child.text(1);child.close();};
    parent.showDialog(std::move(form));
    return result;
}
std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    if (!size) throw std::runtime_error("The script must be UTF-8");
    std::wstring out(size,L'\0');
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),size);
    return out;
}
std::string utf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0,nullptr,nullptr);
    if (!size) throw std::runtime_error("The text contains an invalid Unicode character");
    std::string out(size,'\0');
    WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,text.data(),int(text.size()),out.data(),size,nullptr,nullptr);
    return out;
}
}
Browser::Paths Browser::selection() const {
    auto* view=host.form(contentPanel);
    Paths paths;
    if (tileMode && view && view->tiles(assetGrid)) {
        for (auto id:view->tiles(assetGrid)->selectedIds()) paths.push_back(catalog->pathFor(id));
    } else if (auto* native=dynamic_cast<NativeControl*>(view);native && !tileMode) {
        const HWND list=native->widgetWindow(assets);
        for (int row=-1;(row=ListView_GetNextItem(list,row,LVNI_SELECTED))>=0;)
            if (size_t(row)<visible.size()) paths.push_back(catalog->pathFor(visible[row]));
    } else if (auto path=selected();!path.empty()) paths.push_back(path);
    return paths;
}
Browser::Paths Browser::actionItems() const {
    if (contextItems) return *contextItems;
    if (auto* native=dynamic_cast<NativeControl*>(host.form(contentPanel)))
        if (GetFocus()==native->widgetWindow(folders)) return {current};
    return selection();
}
fs::path Browser::actionTarget() const {
    const auto items=actionItems();
    return items.empty()?fs::path{}:items.front();
}
bool Browser::canPerform(Action action) const {
    if (project.empty() || current.empty()) return false;
    if (action<=newMap) return true;
    if (action==importFile) return dynamic_cast<EditorInteraction*>(&host)!=nullptr;
    if (action==pasteItem) return !clipboard.empty() && std::all_of(clipboard.begin(),clipboard.end(),[](const auto& p){return fs::exists(p);});
    if (action==restoreItem) {
        const auto dir=project.parent_path()/L".ltech-studio/Trash";
        std::error_code ec;
        return fs::is_directory(dir,ec) && !fs::is_empty(dir,ec);
    }
    const auto items=actionItems();
    if (items.empty()) return false;
    if (items.size()>1 && (action==openItem || action==information || action==revealItem || action==reimportItem)) return false;
    const auto& item=items.front();
    if (action==duplicateItem && std::any_of(items.begin(),items.end(),[&](const auto& path){
        return path.parent_path()!=item.parent_path();
    })) return false;
    const auto found=catalog->entries.find(item);
    if (found==catalog->entries.end()) return false;
    const auto kind=found->second.kind;
    if (action==reimportItem) return (kind==Entry::prefab || kind==Entry::scene) && dynamic_cast<EditorInteraction*>(&host);
    if (action==revealItem || action==information) return true;
    if (action==openItem) return kind!=Entry::sublevel && !(kind==Entry::folder && item==current);
    return item!=root;
}
void Browser::addCommands(Plugin& plugin) {
    plugin.commands.push_back({"content.placePrefab",L"Place Prefab",0,[this]{
        const auto id=assetId(pendingPrefab);
        if (id.empty() || !fs::is_regular_file(pendingPrefab) || resolvePrefab(id)!=pendingPrefab)
            throw std::runtime_error("Prefab changed on disk. Refresh Content and try again.");
        host.dropAsset(dropPoint.x,dropPoint.y,{"prefab",id,pendingPrefab.stem().stem().u8string()},true);
    },[this]{return !pendingPrefab.empty();},{},{},false});
    for (auto tool:tools) {
        plugin.commands.push_back({tool.command,tool.label,0,[this,tool]{perform(tool.action);},
            [this,tool]{return canPerform(tool.action);},{},{},false});
    }
    plugin.commands.push_back({"content.drop",L"Drop Asset",0,[this]{
        const auto op=pendingDrop;
        ContentFiles files(project);
        if (!op.copy) for (const auto& path:op.source) files.checkEditable(path,host.document());
        refresh(files.transfer(op.source,op.destination,!op.copy,op.copy));
    },[this]{return !pendingDrop.source.empty();},{},{},false});
}
void Browser::dispatchAction(Action action) {
    for (auto tool:tools) if (tool.action==action) {host.execute(tool.command);return;}
}
void Browser::contextPopup(Paths items,fs::path destination,HWND anchor,POINT screen) {
    contextItems=std::move(items);
    contextFolder=std::move(destination);
    struct Clear { Browser& browser; ~Clear(){browser.contextItems.reset();browser.contextFolder.clear();} } clear{*this};
    struct Menu { HMENU handle=CreatePopupMenu();~Menu(){if(handle) DestroyMenu(handle);} } menu;
    if (!menu.handle) return;
    AppendMenuW(menu.handle,MF_STRING|(canPerform(newFolder)?MF_ENABLED:MF_GRAYED),newFolder,L"New Folder…");
    HMENU create=CreatePopupMenu();
    if (create) {
        for (const auto& tool:tools) if (tool.action>=newScene && tool.action<=newMap)
            AppendMenuW(create,MF_STRING,tool.action,tool.label);
        if (!AppendMenuW(menu.handle,MF_POPUP|(canPerform(newScene)?MF_ENABLED:MF_GRAYED),
                         reinterpret_cast<UINT_PTR>(create),L"New Asset")) DestroyMenu(create);
    }
    AppendMenuW(menu.handle,MF_STRING|(canPerform(importFile)?MF_ENABLED:MF_GRAYED),importFile,L"Import Assets…");
    AppendMenuW(menu.handle,MF_SEPARATOR,0,nullptr);
    for (const auto& tool:tools) if (tool.action>newMap && tool.action!=importFile) {
        std::wstring label=tool.label;
        if (tool.key) {label+=L"\tCtrl+";label+=tool.key;}
        if (tool.action==renameItem) label+=L"\tF2";
        if (tool.action==trashItem) label+=L"\tDel";
        AppendMenuW(menu.handle,MF_STRING|(canPerform(tool.action)?MF_ENABLED:MF_GRAYED),tool.action,label.c_str());
    }
    const auto chosen=TrackPopupMenu(menu.handle,TPM_RETURNCMD|TPM_RIGHTBUTTON|TPM_NONOTIFY,screen.x,screen.y,0,
                                     GetAncestor(anchor,GA_ROOT),nullptr);
    if (chosen) dispatchAction(static_cast<Action>(chosen));
}
void Browser::bindActionMenus(ui::Widget& tree,ui::Widget& table) {
    drag.panelDrop=[this](const fs::path& path,POINT point,bool commit){
        const auto it=catalog->entries.find(path);
        if (it==catalog->entries.end() || it->second.asset.empty() || resolvePrefab(it->second.asset)!=path) return false;
        if (!commit) return host.dropAsset(point.x,point.y,{"prefab",it->second.asset,{}},false);
        pendingPrefab=path;dropPoint=point;
        struct Clear {fs::path& path;~Clear(){path.clear();}} clear{pendingPrefab};
        host.execute("content.placePrefab");
        return true;
    };
    drag.pathAt=[this](bool tree,int row) {
        const auto& ids=tree?folderRows:visible;
        if (!tree && row<0) return current;
        return row>=0 && size_t(row)<ids.size()?catalog->pathFor(ids[row]):fs::path{};
    };
    drag.listSelection=[this](int row) {
        auto items=selection();
        const auto pressed=catalog->pathFor(visible.at(row));
        if (std::find(items.begin(),items.end(),pressed)==items.end()) return Paths{pressed};
        return items;
    };
    drag.accepts=[this](const Paths& items,const fs::path& dest,bool copy){
        return catalog->isFolder(dest) && std::all_of(items.begin(),items.end(),[&](const auto& item){
            return item!=root && !containsPath(item,dest) && (copy || item.parent_path()!=dest);
        });
    };
    drag.drop=[this](const Paths& item,const fs::path& dest,bool copy){
        pendingDrop={item,dest,copy};
        struct Clear {Drop& op;~Clear(){op=Drop{};}} clear{pendingDrop};
        host.execute("content.drop");
    };
    // Scoped bindings run only when the corresponding collection has keyboard focus.
    for (auto tool:tools) if (tool.action>newMap && tool.action!=importFile) {
        ui::Command cmd{tool.action,tool.label,{tool.key}};
        tree.contextMenu.push_back(cmd);
        table.contextMenu.push_back(cmd);
    }
    drag.tileAt=[this](POINT pt){
        auto* native=dynamic_cast<NativeControl*>(host.form(contentPanel));
        return native?catalog->pathFor(native->tileAt(assetGrid,pt.x,pt.y)):fs::path{};
    };
    drag.editKey=[this](bool remove){dispatchAction(remove?trashItem:renameItem);};
    drag.context=[this](HWND target,POINT screen) {
        auto* native=dynamic_cast<NativeControl*>(host.form(contentPanel));
        if (!native) return false;
        const HWND list=native->widgetWindow(assets),tree=native->widgetWindow(folders);
        const HWND grid=native->widgetWindow(assetGrid);
        if (target!=list && target!=tree && target!=grid) return false;
        fs::path item;
        if (screen.x==-1 && screen.y==-1) {
            RECT r{};GetWindowRect(target,&r);screen={r.left+16,r.top+16};
            item=target==tree?current:selected();
        } else {
            POINT pt=screen;ScreenToClient(target,&pt);
            if (target==grid) {
                const int id=native->tileAt(assetGrid,pt.x,pt.y);
                auto* tiles=host.form(contentPanel)->tiles(assetGrid);
                const auto ids=tiles->selectedIds();
                if (id && std::find(ids.begin(),ids.end(),id)==ids.end()) tiles->select(id);
                item=catalog->pathFor(id);
            } else if (target==list) {
                LVHITTESTINFO hit{};hit.pt=pt;
                const int i=ListView_HitTest(list,&hit);
                if (i>=0 && !(ListView_GetItemState(list,i,LVIS_SELECTED)&LVIS_SELECTED)) host.form(contentPanel)->setSelectedIndex(assets,i);
                if (i>=0 && size_t(i)<visible.size()) item=catalog->pathFor(visible[i]);
            } else {
                TVHITTESTINFO hit{};hit.pt=pt;
                if (auto h=TreeView_HitTest(tree,&hit)) {
                    TVITEMW node{};node.hItem=h;node.mask=TVIF_PARAM;
                    if (TreeView_GetItem(tree,&node)) item=drag.pathAt(true,int(node.lParam));
                }
            }
        }
        const auto dest=item.empty()?current:catalog->isFolder(item)?item:item.parent_path();
        contextPopup(item.empty()?Paths{}:target==tree?Paths{item}:selection(),dest,target,screen);
        return true;
    };
}
void Browser::inspect(const fs::path& item) {
    auto sheet=dialog(L"Asset Details");
    const auto kind=catalog->entries.at(item).kind;
    const bool scene=kind==Entry::scene || kind==Entry::prefab;
    const bool managed=scene || kind==Entry::lua || kind==Entry::das || kind==Entry::texture || kind==Entry::sound;
    const auto id=managed?assetId(item):std::string{};
    std::vector<ui::PropertyRow> rows={{L"Name",ui::label(item.filename().wstring())},
        {L"Project path",ui::label(item.lexically_relative(project.parent_path()).generic_wstring())}};
    if (kind!=Entry::folder) rows.push_back({L"Size",ui::label(std::to_wstring(fs::file_size(item))+L" bytes")});
    if (managed) rows.push_back({L"Asset ID",ui::label(id.empty()?L"Unregistered":wide(id))});
    if (scene) {
        uint64_t version=0;std::ifstream input(item,std::ios::binary);
        if (input.read(reinterpret_cast<char*>(&version),sizeof(version))) rows.push_back({L"Archive version",ui::label(std::to_wstring(version))});
    }
    std::vector<ui::Widget> buttons;
    if (managed && id.empty()) buttons.push_back(ui::button(2,L"Register Asset"));
    if (scene && dynamic_cast<EditorInteraction*>(&host)) buttons.push_back(ui::button(3,L"Reimport From…"));
    buttons.push_back(ui::space());buttons.push_back(ui::button(1,L"Close",ui::ButtonRole::cancel));
    sheet.width=510;
    sheet.content=ui::column({ui::propertyGrid(std::move(rows)),ui::row(std::move(buttons))});
    int choice=0;
    sheet.onAction=[&](ui::FormView& child,int action){choice=action;child.close();};
    host.form(contentPanel)->showDialog(std::move(sheet));
    if (choice==2 && managed && id.empty()) {
        {const WriteLock lock(project);ensureAssetId(item);}refresh(item);
        inspect(item);
    } else if (choice==3 && scene) perform(reimportItem);
}
void Browser::editScript(const fs::path& item) {
    if (fs::file_size(item)>1024*1024) throw std::runtime_error("Scripts over 1 MiB can be opened via Show in Explorer");
    const auto original=readFile(item);
    const bool bom=original.compare(0,3,"\xef\xbb\xbf")==0;
    const auto text=wide(original.substr(bom?3:0));
    std::wstring display;
    for (size_t i=0;i<text.size();++i) {
        if (text[i]==L'\n' && (!i || text[i-1]!=L'\r')) display+=L'\r';
        display+=text[i];
    }
    auto form=dialog(item.filename().wstring());
    form.width=720;form.height=460;
    auto edit=ui::multilineField(1,display,1024*1024);edit.grow=true;
    form.content=ui::column({edit,ui::label(L"",4),ui::row({ui::space(),ui::button(2,L"Cancel",ui::ButtonRole::cancel),
                                         ui::button(3,L"Save",ui::ButtonRole::accept)})});
    form.onAction=[&](ui::FormView& child,int id) {
        if (id!=3) {child.close();return;}
        auto updated=child.text(1);
        if (updated==display) {child.close();return;}
        try {
            if (original.find("\r\n")==std::string::npos) {
                size_t pos=0;
                while ((pos=updated.find(L"\r\n",pos))!=std::wstring::npos) updated.erase(pos++,1);
            }
            const WriteLock lock(project);
            if (readFile(item)!=original) {
                child.setText(4,L"The file changed on disk. Copy your edits before reopening it.");
                return;
            }
            writeFile(item,(bom?"\xef\xbb\xbf":"")+utf8(updated),true);
            child.close();
        } catch (const std::exception&) {
            child.setText(4,L"Could not save this script. Check write access or retry.");
        }
    };
    host.form(contentPanel)->showDialog(std::move(form));
}
void Browser::beginNaming(Action action,const Paths& items,const fs::path& parent) {
    if (naming) return;
    auto& view=*host.form(contentPanel);
    auto* tiles=view.tiles(assetGrid);
    Naming edit;
    edit.previous=selectedId(view);
    if (!tileMode) {
        view.setSelectedIndex(viewMode,0);
        tileMode=true;
    }
    if (action==renameItem) {
        if (items.empty()) return;
        const auto& item=items.front();
        ContentFiles files(project);
        for (const auto& path:items) files.checkEditable(path,host.document());
        edit.tile=catalog->entries.at(item).id;
        edit.originals=items;
        if (!catalog->isFolder(item)) edit.suffix=isPrefab(item)?L".prefab.wiscene":item.extension().wstring();
        edit.initial=item.filename().wstring();
        edit.initial.resize(edit.initial.size()-edit.suffix.size());
        if (items.size()>1) edit.suffix.clear(); // The batch operation keeps each item's suffix.
        if (std::find(visible.begin(),visible.end(),edit.tile)==visible.end()) {
            visit(item.parent_path());
            resetFilter();
        }
    } else {
        const auto& asset=templates[action-newFolder];
        edit.type=asset.type;
        edit.kind=asset.kind;
        edit.tile=nextId++;
        edit.directory=parent;
        visit(parent);
        resetFilter();
        const auto base=L"New "+std::wstring(tools[action-newFolder].label);
        edit.initial=base;
        for (unsigned index=2;;++index) {
            const auto proposed=parent/(edit.initial+assetSuffix(edit.type));
            if (!fs::exists(proposed) && !fs::exists(metadataPath(proposed))) break;
            edit.initial=base+L" "+std::to_wstring(index);
        }
    }
    naming=std::move(edit);
    showAssets();
    const auto id=naming->tile;
    const auto selected=tiles->selectedIds();
    if (std::find(selected.begin(),selected.end(),id)==selected.end()) tiles->select(id);
    view.setText(status,items.size()>1 && action==renameItem
        ?L"Enter a base name for "+std::to_wstring(items.size())+L" items (Name_01, Name_02, …). Enter to confirm, Esc to cancel."
        :L"Enter to confirm, Esc to cancel.");
    ui::TileRename handlers;
    handlers.commit=[this](int tile,const std::wstring& name){return naming && naming->tile==tile && commitName(name);};
    handlers.cancel=[this](int tile){if (naming && naming->tile==tile) cancelName();};
    const auto initial=naming->initial;
    if (!tiles->beginRename(id,initial,std::move(handlers))) {
        cancelName();
        throw std::runtime_error("Could not start editing the tile name");
    }
}
void Browser::cancelName() {
    if (!naming) return;
    const auto previous=naming->previous;
    const bool draft=naming->originals.empty();
    naming.reset();
    if (host.form(contentPanel)) showAssets(draft?previous:0);
}
bool Browser::commitName(const std::wstring& name) {
    auto& view=*host.form(contentPanel);
    fs::path result;
    try {
        checkName(name);
        ContentFiles files(project);
        if (naming->originals.empty()) result=files.create(naming->directory,naming->type,name);
        else {
            for (const auto& path:naming->originals) files.checkEditable(path,host.document());
            result=files.rename(naming->originals,name+naming->suffix);
        }
    } catch (const std::exception& e) {
        try {view.setText(status,wide(e.what()));}
        catch (const std::runtime_error&) {view.setText(status,L"Could not save this name. Check the destination and try again.");}
        return false;
    }
    naming.reset();
    refresh(result,false);
    return true;
}
void Browser::perform(Action action) {
    if (!canPerform(action)) return;
    ContentFiles files(project);
    auto& view=*host.form(contentPanel);
    const auto items=actionItems();
    const auto item=items.empty()?fs::path{}:items.front();
    const auto dest=contextFolder.empty()?current:contextFolder;
    if ((action<=newMap || action==renameItem) && view.tiles(assetGrid)) {
        beginNaming(action,items,dest);
        return;
    }
    auto editable=[&](const Paths& paths){for (const auto& path:paths) files.checkEditable(path,host.document());};
    fs::path result;
    if (action<=newMap) {
        auto name=prompt(view,L"New "+std::wstring(tools[action-newFolder].label),L"");
        if (name) result=files.create(dest,templates[action-newFolder].type,*name);
    } else switch (action) {
    case openItem: activate();break;
    case information: inspect(item);break;
    case renameItem: {
        auto name=prompt(view,items.size()>1?L"Rename "+std::to_wstring(items.size())+L" items (Name_01, Name_02, …)":L"Rename",items.size()>1?L"":item.filename().wstring());
        if (name) {editable(items);result=files.rename(items,*name);}
        break;
    }
    case duplicateItem: result=files.transfer(items,item.parent_path(),false,true);break;
    case copyItem: case cutItem: clipboard=items;cutting=action==cutItem;break;
    case pasteItem: {
        if (cutting) editable(clipboard);
        result=files.transfer(clipboard,dest,cutting,!cutting);
        if (cutting) clipboard.clear();
        break;
    }
    case moveTo: case copyTo: {
        auto form=dialog(action==moveTo?L"Move To":L"Copy To");
        std::map<fs::path,int> indices;
        std::vector<ui::TreeNode> nodes;
        for (const auto& [path,e]:catalog->entries) if (e.kind==Entry::folder && std::none_of(items.begin(),items.end(),[&](const auto& p){return containsPath(p,path);})) {
            const int parent=path==root?-1:indices.at(path.parent_path());
            indices[path]=int(nodes.size());
            nodes.push_back({parent,path.filename().wstring(),{},{},e.id});
        }
        auto tree=ui::treeView(1,std::move(nodes),0);tree.grow=true;
        form.height=350;
        form.content=ui::column({tree,ui::row({ui::button(2,L"Cancel",ui::ButtonRole::cancel),
            ui::button(3,action==moveTo?L"Move":L"Copy",ui::ButtonRole::accept)})});
        fs::path target;
        form.onAction=[&](ui::FormView& child,int button){
            if (button==3) target=catalog->pathFor(child.selectedTreeId(1));
            child.close();
        };
        view.showDialog(std::move(form));
        if (!target.empty()) {
            if (action==moveTo) editable(items);
            result=files.transfer(items,target,action==moveTo,action==copyTo);
        }
        break;
    }
    case importFile: {
        auto* picker=dynamic_cast<EditorInteraction*>(&host);
        const auto sources=picker->chooseAssetFiles(L"Import Assets",L"*");
        for (size_t i=0;i<sources.size();++i) {
            const auto& source=sources[i];
            try {
                const auto* importer=host.importerFor(source);
                if (importer && importer->convert) result=files.convert(dest,source,importer->suffix,importer->convert);
                else if (!_wcsicmp(source.extension().c_str(),L".wiscene")) result=importWickedScene(project,source,dest,false);
                else result=files.importFile(dest,source);
            } catch (const std::exception& e) {
                if (!result.empty()) refresh(result);
                throw std::runtime_error("Imported "+std::to_string(i)+" of "+std::to_string(sources.size())+
                    ". Could not import "+source.filename().u8string()+": "+e.what());
            }
        }
        break;
    }
    case trashItem: {
        editable(items);
        const auto label=items.size()==1?item.filename().wstring():std::to_wstring(items.size())+L" selected items";
        auto form=dialog(L"Move to Trash");
        std::vector<ui::Widget> body{ui::label(L"Move "+label+L" to the project trash?")};
        std::set<std::string> ids;
        for (const auto& [path,entry]:catalog->entries) if (!entry.asset.empty() &&
            std::any_of(items.begin(),items.end(),[&](const auto& item){return containsPath(item,path);})) ids.insert(entry.asset);
        if (!ids.empty()) {
            const auto usage=prefabReferences(project,ids,host.document());
            std::vector<std::vector<std::wstring>> rows;
            for (const auto& ref:usage.at("references"))
                rows.push_back({wide(ref.at("map")),wide(ref.at("sublevel")),wide(ref.at("name"))});
            if (!rows.empty()) {
                body.push_back(ui::label(std::to_wstring(rows.size())+L" prefab instances will lose their source until restored."));
                auto list=ui::tableView(5,ui::TableModel{{{L"Map",230},{L"Sublevel",130},{L"Instance",140}},int(rows.size()),
                    [rows=std::move(rows)](int row,int column){return rows.at(row).at(column);}});
                list.grow=true;body.push_back(std::move(list));
                form.width=600;form.height=340;
            }
            for (const auto& path:usage.at("unreadableMaps")) body.push_back(ui::label(L"Could not check "+wide(path)));
        }
        body.push_back(ui::row({ui::button(1,L"Cancel",ui::ButtonRole::cancel),ui::button(2,L"Move to Trash")}));
        form.content=ui::column(std::move(body));
        bool confirmed=false;
        form.onAction=[&](ui::FormView& child,int id){confirmed=id==2;child.close();};
        view.showDialog(std::move(form));
        if (confirmed) {
            files.trash(items);
            clipboard.erase(std::remove_if(clipboard.begin(),clipboard.end(),[&](const auto& path) {
                return std::any_of(items.begin(),items.end(),[&](const auto& removed){return containsPath(removed,path);});
            }),clipboard.end());
            refresh();
        }
        break;
    }
    case restoreItem: result=files.restore();break;
    case reimportItem: {
        auto* picker=dynamic_cast<EditorInteraction*>(&host);
        const auto source=picker->chooseAssetFile(L"Reimport Wicked Scene",L"wiscene");
        if (!source.empty()) {reimportWickedScene(project,item,source);result=item;}
        break;
    }
    case revealItem: {
        PIDLIST_ABSOLUTE pidl=ILCreateFromPathW(item.c_str());
        if (!pidl) throw std::runtime_error("Could not locate the selected item in Explorer");
        const auto hr=SHOpenFolderAndSelectItems(pidl,0,nullptr,0);
        CoTaskMemFree(pidl);
        if (FAILED(hr)) throw std::runtime_error("Could not show the item in Explorer");
        break;
    }
    }
    if (!result.empty()) refresh(result);
}
}
