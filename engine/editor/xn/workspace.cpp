#include "workspace.h"
#include "../box_record.h"
#include <windows.h>
#include <commdlg.h>
#include <cmath>
#include <iomanip>
#include <sstream>
#include "ui_text.h"
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace ui = xn::ui;
namespace dock = xn::dock;
namespace editor {
namespace {
std::string fileDialog(const wchar_t* filter, const wchar_t* ext, bool writing = false) {
    wchar_t file[32768]{};
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = GetActiveWindow();
    dialog.lpstrFilter = filter;
    dialog.lpstrDefExt = ext;
    dialog.lpstrFile = file;
    dialog.nMaxFile = DWORD(std::size(file));
    dialog.Flags = OFN_EXPLORER | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST |
        (writing ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    if (!(writing ? GetSaveFileNameW(&dialog) : GetOpenFileNameW(&dialog))) return {};
    return utf8(file);
}
constexpr wchar_t worldFilter[] = L"LTech world (*.ltmap)\0*.ltmap\0";
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
// A plugin may choose an object ID equal to an existing submap ID.
std::string objectKey(const std::string& id) { return "o/" + id; }
std::string mapKey(const std::string& id) { return "m/" + id; }
ObjectIds objectIds(const ui::KeyedTree::Keys& keys) {
    ObjectIds ids;
    for (const auto& key : keys) {
        if (key.compare(0,2,"o/") != 0) return {};
        ids.push_back(key.substr(2));
    }
    return ids;
}
}

Workspace::Workspace(const fs::path& bin) : perspective_(world_,bin) {
    require(ui_.setCommands({{{L'S'},[this]{ invoke(Save,true); }}, {{L'Z'},[this]{ invoke(Undo,true); }},
                             {{L'Y'},[this]{ invoke(Redo,true); }}, {{L'Q'},[this]{ invoke(Quit,true); }}}),
            "Could not register workspace shortcuts");
    require(ui_.addPanel({Viewport,L"Perspective",perspective_.panel()}),"Could not register the Wicked viewport");
    perspective_.selected = [this](const std::string& id,int face) {
        selection_ = id;
        selectionCount_ = id.empty() ? 0 : 1;
        face_ = face;
        inspect_ = true;
        pendingSelection_.clear();
        if (id.empty()) hierarchy_.select({});
        else if (!hierarchy_.select({objectKey(id)})) pendingSelection_ = id;
        ui_.repaint();
    };
    hierarchy_.onSelection = [this](const auto&) { pendingSelection_.clear(); reflectTreeSelection(); };
    hierarchy_.allowDrop = [this](const auto& keys,const std::string& target) {
        return target.compare(0,2,"m/") == 0 && world_.canMoveObjects(objectIds(keys),target.substr(2));
    };
    hierarchy_.onDrop = [this](const auto& keys,const std::string& target) {
        try { world_.moveObjects(objectIds(keys),target.substr(2)); }
        catch (const std::exception& e) { error_ = std::string(e.what()); }
    };
    require(ui_.addPanel({Hierarchy,L"Hierarchy",hierarchy_.surface()}),"Could not register the object hierarchy");
    auto install = [&](Panel id, const wchar_t* title, ui::Widget content) {
        ui::Form form;
        form.padding = 8;
        form.content = std::move(content);
        form.onAction = [this](ui::FormView&, int cmd) { invoke(cmd); };
        form.onChange = [this,id](ui::FormView& view, int control) {
            if (control == Name || control == NewName) undoneFields_.erase(GetFocus());
            if (control == Name && !inspectedId_.empty() && inspectedId_ == selection_) {
                const auto record = world_.record(inspectedId_);
                draftId_ = record && wide(textField(*record,"name")) != view.text(Name)
                    ? inspectedId_ : std::string{};
            }
            if (control == Grid) {
                constexpr float steps[] = {.25f,.5f,1.f,2.f};
                const int index = view.selectedIndex(Grid);
                if (index >= 0 && index < 4) perspective_.setGrid(steps[index]);
            }
            if (control != Tree) return;
            if (id == Submaps) {
                submap_.clear();
                for (const auto& [guid,key] : mapKeys_)
                    if (key == view.selectedTreeId(Tree)) { submap_ = guid; break; }
            }
        };
        require(ui_.addPanel({id, title, std::move(form)}), "Could not register editor panel");
    };
    auto tree = ui::treeView(Tree, {});
    tree.grow = true;
    install(Inspector, L"Inspector", ui::column({
        ui::toolbar({{NewWorld,L"New"}, {Open,L"Open…"}, {Save,L"Save",{},L"Save world (Ctrl+S)"},
            {Undo,L"Undo",{},L"Undo document edit (Ctrl+Z)"}, {Redo,L"Redo",{},L"Redo document edit (Ctrl+Y)"},
            {Quit,L"Quit",{},L"Quit editor (Ctrl+Q)"}}),
        ui::propertyGrid({{L"Name",ui::textField(Name,L"")}, {L"Class",ui::label(L"",Type)},
            {L"GUID",ui::label(L"",Guid)}, {L"Size (m)",ui::label(L"",Size)}, {L"Face",ui::label(L"",Face)}}),
        ui::button(Rename,L"Apply name"),
        ui::row({ui::label(L"Grid"),ui::comboBox(Grid,{L"0.25 m",L"0.5 m",L"1 m",L"2 m"},1)}),
        ui::label(L"", Status)}));
    install(Submaps, L"Submaps", ui::column({tree,
        ui::toolbar({{Edit,L"Edit"}, {Load,L"Load"}, {Unload,L"Unload"}, {Reload,L"Reload"}}),
        ui::row({ui::textField(NewName,L""), ui::button(NewSubmap,L"Add")}),
        ui::toolbar({{Attach,L"Attach…"}, {Remove,L"Remove"}, {SaveActive,L"Save active"}}),
        ui::button(Move,L"Move selection here"),
        ui::toolbar({{RunScript,L"Run script…"}, {StopScript,L"Stop script"}})}));
    ui_.setViewMenu(L"Panels", {Viewport,Hierarchy,Inspector,Submaps}, L"Reset layout");
    world_.changed = [this](const ObjectIds& ids) {
        for (const auto& id : ids) {
            perspective_.changed(id);
            if (auto record = world_.record(id)) {
                Row next{world_.owner(id),textField(*record,"name",id)};
                auto previous = visible_.find(id);
                if (previous == visible_.cend() || previous->second.owner != next.owner) rebuild_ = true;
                else if (previous->second.name != next.name) rename_.insert(id);
                visible_[id] = std::move(next);
            } else if (visible_.erase(id)) rebuild_ = true;
            if (id == selection_) inspect_ = true;
        }
    };
    world_.stateChanged = [this]{ mapsDirty_ = inspect_ = true; };
    world_.loadError = [this](const std::string& text){ error_ = text; };
}
int Workspace::key(const std::string& id, std::map<std::string,int>& keys) {
    auto it = keys.find(id);
    if (it != keys.end()) return it->second;
    const int value = nextKey_++;
    keys.emplace(id,value);
    return value;
}
void Workspace::refresh() {
    auto inspector = ui_.form(Inspector), maps = ui_.form(Submaps);
    if (!inspector || !maps) return;
    std::vector<ui::TreeNode> segments;
    const wchar_t* phases[] = {L"unloaded",L"loading",L"loaded",L"unloading",L"error"};
    if (mapsDirty_) {
        ObjectIds ids, names;
        for (const auto& ref : world_.segments()) {
            ids.push_back(ref.id);
            names.push_back(ref.name);
            const auto state = world_.phase(ref.id);
            const std::wstring phase = state == WorldDocument::Ready && world_.active() == ref.id ?
                L"editing" : phases[state];
            segments.push_back({-1,wide(ref.name) + (world_.modified(ref.id) ? L" *  ·  " : L"  ·  ") + phase,
                                {},{},key(ref.id,mapKeys_)});
        }
        rebuild_ |= ids != folders_ || names != folderNames_;
        folders_ = std::move(ids);
        folderNames_ = std::move(names);
        require(maps->setTreeNodes(Tree,std::move(segments)), "XnWidgets rejected the submap list");
        if (world_.phase(submap_) == WorldDocument::Missing) submap_ = world_.active();
        maps->setSelectedTreeId(Tree,mapKeys_.count(submap_) ? mapKeys_.at(submap_) : 0);
        inspector->setEnabled(Undo, world_.history().canUndo());
        inspector->setEnabled(Redo, world_.history().canRedo());
        mapsDirty_ = false;
    }
    if (rebuild_) {
        std::vector<ui::KeyedTreeItem> nodes;
        std::map<std::string,std::vector<ui::KeyedTreeItem>> children;
        for (auto it = visible_.cbegin(); it != visible_.cend(); ++it)
            children[it->second.owner].push_back({objectKey(it->first),mapKey(it->second.owner),wide(it->second.name)});
        for (int i = 0; i < folders_.size(); ++i) {
            nodes.push_back({mapKey(folders_[i]),{},wide(folderNames_[i])});
            auto& group = children[folders_[i]];
            nodes.insert(nodes.end(),std::make_move_iterator(group.begin()),std::make_move_iterator(group.end()));
        }
        require(hierarchy_.setItems(std::move(nodes)),"XnWidgets rejected the hierarchy");
        // A newly drawn brush can be selected before its row reaches the UI.
        if (!pendingSelection_.empty()) {
            hierarchy_.select({objectKey(pendingSelection_)});
            pendingSelection_.clear();
        }
        reflectTreeSelection();
        ui_.repaint();
    } else if (!rename_.empty()) {
        for (const auto& id : rename_)
            require(hierarchy_.setLabel(objectKey(id),wide(visible_.at(id).name)),"Missing hierarchy row");
        ui_.repaint();
    }
    rename_.clear();
    rebuild_ = false;
}
void Workspace::reflectTreeSelection() {
    const auto keys = hierarchy_.selected();
    const auto ids = objectIds(keys);
    const auto id = ids.size() == 1 ? ids.front() : std::string{};
    if (selection_ == id && selectionCount_ == keys.size()) return;
    selectionCount_ = keys.size();
    if (selection_ != id) face_ = -1;
    selection_ = id;
    perspective_.scene.highlight(id,face_);
    inspect_ = true;
}
void Workspace::inspect() {
    auto view = ui_.form(Inspector);
    if (!view) return;
    const auto value = world_.record(selection_);
    const auto box = boxGeometry(value);
    std::wostringstream dims;
    if (box) {
        dims << std::fixed << std::setprecision(2);
        for (int i=0;i<3;++i) {
            if (i) dims << L" × ";
            dims << box->high[i]-box->low[i];
        }
    }
    const bool editable = value && world_.owner(selection_) == world_.active();
    if (!editable || draftId_ != selection_) draftId_.clear();
    if (draftId_.empty()) {
        const auto text = selectionCount_ > 1 ? std::to_wstring(selectionCount_) + L" items selected" :
                          (value ? wide(textField(*value,"name")) : L"");
        if (inspectedId_ != selection_ || view->text(Name) != text) view->setTextSilently(Name,text);
    }
    inspectedId_ = selection_;
    view->setText(Type,value ? wide(textField(*value,"type")) : L"");
    view->setText(Guid,wide(selection_));
    view->setText(Size,dims.str());
    const wchar_t* faces[] = {L"−X",L"+X",L"−Y",L"+Y",L"−Z",L"+Z"};
    view->setText(Face,face_ >= 0 && face_ < 6 ? faces[face_] : L"");
    view->setEnabled(Name,editable);
    view->setEnabled(Rename,editable);
    inspect_ = false;
}
bool Workspace::save(bool onlyActive) {
    auto path = world_.path();
    if (path.empty()) path = fileDialog(worldFilter, L"ltmap", true);
    if (path.empty()) return false;
    if (!draftId_.empty() && draftId_ == selection_) applyName();
    world_.save(path,onlyActive);
    return true;
}
bool Workspace::canClose() {
    if (!world_.dirty() && (draftId_.empty() || draftId_ != selection_)) return true;
    const int choice = MessageBoxW(GetActiveWindow(),L"Save changes to the current world?", L"LTech27 World Editor",
                                   MB_YESNOCANCEL | MB_ICONQUESTION);
    return choice == IDNO || (choice == IDYES && save());
}
void Workspace::applyName() {
    auto value = world_.record(selection_);
    if (!value || inspectedId_ != selection_) return;
    const auto name = mapfile::trim(utf8(ui_.form(Inspector)->text(Name)));
    require(!name.empty(),"Enter a name before saving the object");
    if (textField(*value,"name") != name) {
        ScopedEdit edit;
        require(edit.begin(world_,"Rename object"),"Submap is unavailable");
        (*value)["name"]=name;
        require(edit.write(selection_,value),"Choose Edit on the object's submap first");
        edit.commit();
    }
    draftId_.clear();
    inspect_ = true;
}
bool Workspace::localHistory(int cmd) {
    const HWND field = GetFocus();
    wchar_t kind[32]{};
    if (!field || !GetClassNameW(field,kind,int(std::size(kind))) || _wcsicmp(kind,L"Edit") ||
        (GetWindowLongPtrW(field,GWL_STYLE) & ES_READONLY)) return false;
    // The standard Win32 EDIT toggles its last typing operation on EM_UNDO.
    // Track its direction so repeated Ctrl+Z cannot redo an edit.
    const bool redo = cmd == Redo;
    if (redo == bool(undoneFields_.count(field)) && SendMessageW(field,EM_CANUNDO,0,0)) {
        SendMessageW(field,EM_UNDO,0,0);
        if (redo) undoneFields_.erase(field);
        else undoneFields_.insert(field);
    }
    return true;
}
void Workspace::invoke(int cmd,bool fromKey) {
    try {
        if (fromKey && (cmd == Undo || cmd == Redo) && localHistory(cmd)) return;
        action(cmd);
    } catch (const std::exception& e) { error_ = std::string(e.what()); }
}
void Workspace::action(int cmd) {
    switch (cmd) {
    case NewWorld: case Open: {
        auto path = cmd == Open ? fileDialog(worldFilter,L"ltmap") : std::string{};
        if ((cmd == Open && path.empty()) || !canClose()) break;
        if (cmd == Open) world_.open(path); else world_.newWorld();
        draftId_.clear();
        inspectedId_.clear();
        undoneFields_.clear();
        perspective_.select({});
        script_.reset();
        break;
    }
    case Save: save(); break;
    case SaveActive: save(true); break;
    case Undo: if (!perspective_.cancel()) world_.undo(); break;
    case Redo: world_.redo(); break;
    case Rename: applyName(); break;
    case Quit: ui_.requestClose(); break;
    case Edit: case Load: require(world_.load(submap_,cmd == Edit),"Could not load submap"); break;
    case Unload: require(world_.unload(submap_),"Save the submap before unloading"); break;
    case Reload: {
        if (submap_.empty()) break;
        const bool dirty = world_.modified(submap_);
        if (dirty && MessageBoxW(GetActiveWindow(), L"Discard local changes to the selected submap?",
                L"Reload", MB_OKCANCEL | MB_DEFBUTTON2) != IDOK) break;
        require(world_.reload(submap_,dirty),"Could not reload submap");
        break;
    }
    case NewSubmap: submap_ = world_.add(utf8(ui_.form(Submaps)->text(NewName))); break;
    case Attach: {
        if (world_.path().empty() && !save()) break;
        auto path = fileDialog(L"LTech submap (*.ltsegment)\0*.ltsegment\0", L"ltsegment");
        if (!path.empty()) world_.attach(path);
        break;
    }
    case Remove: if (!submap_.empty()) world_.remove(submap_); break;
    case Move: {
        const auto ids = objectIds(hierarchy_.selected());
        if (world_.canMoveObjects(ids,submap_)) world_.moveObjects(ids,submap_);
        break;
    }
    case RunScript: {
        auto path = fileDialog(L"daScript (*.das)\0*.das\0",L"das");
        if (!path.empty()) script_ = std::make_unique<SubmapScript>(path);
        break;
    }
    case StopScript: script_.reset(); break;
    }
}
void Workspace::tick() {
    if (perspective_.failure) std::rethrow_exception(perspective_.failure);
    world_.tick();
    if (script_) {
        try { if (!script_->tick(world_)) script_.reset(); }
        catch (const std::exception& e) { script_.reset(); error_ = std::string(e.what()); }
    }
    if (mapsDirty_ || rebuild_ || !rename_.empty()) refresh();
    if (inspect_) inspect();
    if (!error_.empty()) {
        if (checkMode_ != CheckMode::none) throw std::runtime_error(error_);
        if (auto form = ui_.form(Inspector)) form->setText(Status,wide(error_));
        error_.clear();
    }
    if (checkMode_ == CheckMode::document) check();
    if (checkMode_ == CheckMode::commands || checkMode_ == CheckMode::discard) checkCommands();
}
int Workspace::run(const fs::path& file, const fs::path& script, const fs::path& layout, CheckMode mode) {
    world_.open(file.u8string());
    if (!script.empty()) script_ = std::make_unique<SubmapScript>(script.u8string());
    ui_.setLayoutFile(layout);
    const bool fresh = !fs::exists(layout);
    checkMode_ = mode;
    checkFile_ = file;
    std::exception_ptr failure;
    bool inTick = false;
    dock::WorkspaceEvents events;
    events.onTick = [&] {
        if (inTick) return;
        if (failure) { ui_.requestClose(); return; }
        inTick = true;
        try { tick(); } catch (...) {
            failure = std::current_exception();
            ui_.requestClose();
        }
        inTick = false;
    };
    events.onOpened = [&] {
        if (fresh) {
            ui_.dockPanel(Hierarchy,Viewport,dock::Placement::right);
            ui_.dockPanel(Inspector,Hierarchy,dock::Placement::bottom);
            ui_.dockPanel(Submaps,Inspector,dock::Placement::tabs);
        }
    };
    events.onCloseRequest = [&](dock::CloseRequest request) {
        if (failure || !request.exitsWorkspace) return dock::CloseDecision::proceed;
        try { if (canClose()) return dock::CloseDecision::proceed; }
        catch (const std::exception& e) { error_ = std::string(e.what()); }
        return dock::CloseDecision::cancel;
    };
    events.onClosing = [this]{ perspective_.cancel(); };
    const auto result = ui_.run({{Viewport,Hierarchy,Inspector,Submaps}},events);
    if (failure) std::rethrow_exception(failure);
    return result || (mode != CheckMode::none && !checkPassed_) ? 1 : 0;
}
void Workspace::check() {
    const auto west = world_.resolveName("West");
    switch (checkStep_) {
    case 0:
        if (world_.phase(world_.resolveName("Main")) != WorldDocument::Ready) return;
        require(world_.phase(west) == WorldDocument::Unloaded, "West loaded eagerly");
        if (perspective_.frames < 3) return;
        initialWindow_ = perspective_.window;
        {
            const std::string id = "92518546-fd2b-4613-b7f5-b187032f4189";
            const auto before = boxGeometry(world_.record(id));
            require(bool(before),"Main brush missing");
            auto pointer = [&](UINT msg, const std::array<float,3>& point) {
                RECT rect{};
                GetClientRect(initialWindow_,&rect);
                const auto uv = perspective_.scene.project(point);
                require(uv[0] >= 0 && uv[0] < 1 && uv[1] >= 0 && uv[1] < 1,"Brush gesture is outside the viewport");
                SendMessageW(initialWindow_,msg,msg == WM_LBUTTONUP ? 0 : MK_LBUTTON,
                    MAKELPARAM(std::lround(uv[0]*rect.right),std::lround(uv[1]*rect.bottom)));
            };
            pointer(WM_LBUTTONDOWN,{1.5f,1.5f,-2.f});
            pointer(WM_MOUSEMOVE,{1.5f,2.f,-2.f});
            pointer(WM_LBUTTONUP,{1.5f,2.f,-2.f});
            const auto after = boxGeometry(world_.record(id));
            require(after && after->low == before->low && after->high[1] == 2 && face_ == 3,
                    "Native input failed to move the top face using the Brush plugin");
            action(Undo);
            require(world_.record(id) && boxGeometry(world_.record(id))->high == before->high, "Brush undo failed");
            // Choose an exposed floor cell visible at this window's aspect ratio and DPI.
            std::array<float,3> start{}, end{};
            bool found = false;
            auto visible = [](const auto& uv) { return uv[0]>.05f && uv[0]<.95f && uv[1]>.05f && uv[1]<.95f; };
            for (float x=-3; x<=3 && !found; x+=.5f) {
                for (float z=-3; z<=2 && !found; z+=.5f) {
                    start={x,0,z};
                    end={x+.5f,0,z+.5f};
                    const auto uv = perspective_.scene.project(start);
                    if (!visible(uv) || !visible(perspective_.scene.project(end))) continue;
                    const auto ray = perspective_.scene.ray(uv[0],uv[1],true);
                    found = ray.ready && ray.hit && ray.object.empty() && std::abs(ray.position[1])<.02f &&
                            std::abs(ray.position[0]-x)<.1f && std::abs(ray.position[2]-z)<.1f;
                }
            }
            require(found,"Could not locate a visible floor cell for the brush gesture");
            pointer(WM_LBUTTONDOWN,start);
            pointer(WM_MOUSEMOVE,end);
            const auto preview = selection_;
            require(preview != id && boxGeometry(world_.record(preview)), "Brush preview missing");
            SendMessageW(initialWindow_,WM_KEYDOWN,VK_ESCAPE,0);
            pointer(WM_LBUTTONUP,end);
            require(!world_.record(preview) && !world_.dirty(), "Esc left a brush or undo entry");
            pointer(WM_LBUTTONDOWN,start);
            pointer(WM_MOUSEMOVE,end);
            pointer(WM_LBUTTONUP,end);
            const auto created = selection_;
            const auto record = world_.record(created);
            const auto bounds = boxGeometry(record);
            require(created.size() == 36 && bounds && bounds->low == start &&
                    bounds->high == std::array<float,3>{end[0],1,end[2]}, "New brush has incorrect GUID or grid bounds");
            action(Undo);
            require(!world_.record(created), "Undo left the new brush in the document");
            action(Redo);
            require(world_.record(created) == record, "Redo changed the new brush GUID or bounds");
            action(Save);
            const auto file = mapfile::resolve(world_.path(),world_.segments().front().file);
            require(mapfile::readSegment(file).records.at(created) == *record, "New brush did not survive saving");
            action(Undo);
            action(Save);
        }
        require(ui_.floatPanel(Viewport), "Could not float the DX12 viewport");
        hiddenFrame_ = perspective_.frames;
        checkStep_ = 4;
        break;
    case 4:
        if (perspective_.frames < hiddenFrame_ + 2) return;
        require(perspective_.window == initialWindow_, "Floating replaced the swap chain window");
        require(ui_.dockPanel(Viewport,Hierarchy,dock::Placement::left), "Could not redock the DX12 viewport");
        checkTreeDrop();
        require(ui_.setPanelVisible(Viewport,false), "Could not hide the DX12 viewport");
        hiddenFrame_ = perspective_.frames;
        submap_ = west;
        checkStep_ = 1;
        break;
    case 1: {
        if (world_.phase(west) != WorldDocument::Ready) return;
        require(perspective_.frames == hiddenFrame_,"DX12 presented while hidden");
        checkTransferred(west);
        ObjectIds moved;
        for (const auto& entry : transferRecords_) moved.push_back(entry.first);
        require(objectIds(hierarchy_.selected()) == moved,"Batch selection was lost after the drop");
        action(Undo);
        checkTransferred(world_.resolveName("Main"));
        action(Redo);
        checkTransferred(west);
        require(ui_.setPanelVisible(Viewport,true),"Could not restore the DX12 viewport");
        checkId_ = "e67ca9c8-4cf5-4851-a2a9-52108518c423";
        require(hierarchy_.select({objectKey(checkId_)}), "West brush missing in native tree");
        reflectTreeSelection();
        inspect();
        auto view = ui_.form(Inspector);
        require(view->text(Guid) == wide(checkId_) && view->text(Size) == L"1.00 × 0.50 × 1.00",
                "Inspector did not show streamed brush dimensions");
        view->setText(Name,L"Xn ledge");
        action(Rename); action(Undo);
        const auto undone = world_.record(checkId_);
        require(undone && undone->at("name") == "West ledge", "Undo lost original name");
        action(Redo); action(SaveActive);
        require(!world_.dirty(), "Document is dirty after save");
        world_.open(checkFile_.u8string());
        ++checkStep_;
        break;
    }
    case 2:
        if (world_.phase(world_.resolveName("Main")) != WorldDocument::Ready) return;
        for (const auto& entry : transferRecords_) require(!world_.record(entry.first), "Saved source still owns a moved object");
        submap_ = west;
        action(Load);
        ++checkStep_;
        break;
    case 3: {
        if (world_.phase(west) != WorldDocument::Ready) return;
        checkTransferred(west);
        const auto brush = world_.record(checkId_), lamp = world_.record("west-lamp");
        require(brush && brush->at("name") == "Xn ledge", "Edited brush was not restored by GUID");
        require(lamp && lamp->at("intensity") == 3, "Foreign plugin record lost");
        require(ui_.floatPanel(Inspector) && ui_.dockPanel(Inspector,Hierarchy,dock::Placement::right),
                "Inspector float/redock failed");
        checkStep_ = 5;
        break;
    }
    case 5: {
        if (perspective_.frames < hiddenFrame_ + 3) return;
        require(perspective_.window == initialWindow_,"Redocking replaced the swap chain window");
        require(perspective_.scene.capture((checkFile_.parent_path()/"redocked.png").u8string()),"No frame after redocking");
        checkPassed_ = ui_.requestClose();
        break;
    }
    }
}
}
