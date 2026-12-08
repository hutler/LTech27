#include "editor_menus.h"

namespace studio {
namespace {
enum class Edit { undo,cut,copy,paste,selectAll };
HWND textField() {
    HWND field=GetFocus();
    wchar_t type[32]{};
    return field && IsWindowEnabled(field) && GetClassNameW(field,type,32) && _wcsicmp(type,L"Edit")==0?field:nullptr;
}
bool canEdit(Edit action) {
    HWND field=textField();
    if (!field) return false;
    const bool writable=(GetWindowLongPtrW(field,GWL_STYLE)&ES_READONLY)==0;
    DWORD first=0,last=0;
    switch (action) {
    case Edit::cut: case Edit::copy:
        SendMessageW(field,EM_GETSEL,reinterpret_cast<WPARAM>(&first),reinterpret_cast<LPARAM>(&last));
        return first!=last && (action==Edit::copy || writable);
    case Edit::undo: return writable && SendMessageW(field,EM_CANUNDO,0,0);
    case Edit::paste: return writable && IsClipboardFormatAvailable(CF_UNICODETEXT);
    case Edit::selectAll: return GetWindowTextLengthW(field)>0;
    }
    return false;
}
void edit(Edit action) {
    HWND field=textField();
    if (!field) return;
    switch (action) {
    case Edit::undo: SendMessageW(field,WM_UNDO,0,0); break;
    case Edit::cut: SendMessageW(field,WM_CUT,0,0); break;
    case Edit::copy: SendMessageW(field,WM_COPY,0,0); break;
    case Edit::paste: SendMessageW(field,WM_PASTE,0,0); break;
    case Edit::selectAll: SendMessageW(field,EM_SETSEL,0,-1); break;
    }
}
std::wstring menuLabel(const Command& command) {
    std::wstring text=command.label;
    auto key=command.shortcut;
    if (!key.key) return text;
    text+=L'\t';
    if (key.ctrl) text+=L"Ctrl+";
    if (key.alt) text+=L"Alt+";
    if (key.shift) text+=L"Shift+";
    return text+key.key;
}
}

Plugin workspaceCommands(MenuLocations& locations,std::function<void()> exit,EditorHost& host) {
    Plugin plugin;
    plugin.id="studio.workspace";
    plugin.commands.push_back({"workspace.exit",L"Exit",1000,std::move(exit),{},{},{},false});
    locations.emplace("workspace.exit",CommandMenu::file);
    auto add=[&](const char* id,const wchar_t* label,wchar_t key,Edit action) {
        plugin.commands.push_back({id,label,int(plugin.commands.size()*10),[action]{edit(action);},
            [action]{return canEdit(action);},{key},{},false});
        locations.emplace(id,CommandMenu::edit);
    };
    plugin.commands.push_back({"edit.undo",L"Undo",10,[&host]{
        if (textField()) edit(Edit::undo);
        else if (auto* map=host.document();map && map->undo()) host.changed(Change::objects);
    },[&host]{return textField()?canEdit(Edit::undo):host.document() && host.document()->canUndo();},{L'Z'},{},false});
    plugin.commands.push_back({"edit.redo",L"Redo",11,[&host]{
        if (auto* map=host.document();!textField() && map && map->redo()) host.changed(Change::objects);
    },[&host]{return !textField() && host.document() && host.document()->canRedo();},{L'Y'},{},false});
    locations.emplace("edit.undo",CommandMenu::edit);
    locations.emplace("edit.redo",CommandMenu::edit);
    add("edit.cut",L"Cut",L'X',Edit::cut);
    add("edit.copy",L"Copy",L'C',Edit::copy);
    add("edit.paste",L"Paste",L'V',Edit::paste);
    add("edit.selectAll",L"Select All",L'A',Edit::selectAll);
    return plugin;
}

bool EditorMenus::owns(HMENU menu) const {
    MENUINFO info{sizeof(info),MIM_MENUDATA};
    return menu && GetMenuInfo(menu,&info) && info.dwMenuData==reinterpret_cast<ULONG_PTR>(this);
}
bool EditorMenus::prepend(HMENU bar) {
    UINT position=0;
    for (auto group:{CommandMenu::file,CommandMenu::edit}) {
        HMENU popup=CreatePopupMenu();
        if (!popup) return false;
        MENUINFO info{sizeof(info),MIM_MENUDATA|MIM_STYLE};
        info.dwMenuData=reinterpret_cast<ULONG_PTR>(this);
        info.dwStyle=MNS_NOTIFYBYPOS;
        if (!SetMenuInfo(popup,&info) ||
            !InsertMenuW(bar,position++,MF_BYPOSITION|MF_POPUP,reinterpret_cast<UINT_PTR>(popup),
                         group==CommandMenu::file?L"&File":L"&Edit")) {
            DestroyMenu(popup);
            return false;
        }
        const auto& commands=registry.commands();
        for (size_t i=0;i<commands.size();++i) {
            const auto& cmd=*commands[i];
            const auto where=locations.find(cmd.id);
            if (where==locations.end() || where->second!=group) continue;
            if (cmd.id=="workspace.exit" && GetMenuItemCount(popup)>0 && !AppendMenuW(popup,MF_SEPARATOR,0,nullptr))
                return false;
            if (!AppendMenuW(popup,MF_STRING,i+1,menuLabel(cmd).c_str())) return false;
        }
    }
    return true;
}
void EditorMenus::update(HMENU menu) {
    if (!owns(menu)) return;
    for (int i=0;i<GetMenuItemCount(menu);++i) {
        const auto id=GetMenuItemID(menu,i);
        if (id==0 || id>registry.commands().size()) continue;
        const auto& cmd=*registry.commands()[id-1];
        EnableMenuItem(menu,i,MF_BYPOSITION|(!cmd.enabled || cmd.enabled()?MF_ENABLED:MF_GRAYED));
        if (cmd.checked) CheckMenuItem(menu,i,MF_BYPOSITION|(cmd.checked()?MF_CHECKED:MF_UNCHECKED));
    }
}
bool EditorMenus::invoke(HMENU menu,UINT position) {
    if (!owns(menu)) return false;
    const auto id=GetMenuItemID(menu,position);
    if (id && id<=registry.commands().size()) dispatch(*registry.commands()[id-1]);
    return true;
}
void EditorMenus::dispatch(const Command& cmd) {
    if (locations.count(cmd.id) && !cmd.mode.empty() && registry.mode()!=cmd.mode) {
        if (cmd.enabled && !cmd.enabled()) return;
        host.selectMode(cmd.mode);
    }
    host.execute(cmd.id);
}
}
