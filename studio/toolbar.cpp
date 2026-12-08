#include "toolbar.h"
#include <algorithm>
using namespace xn;

namespace studio {
namespace {
enum { modeSelector=1, overflow, firstAction };
std::wstring shortcutCaption(const Command& command) {
    const auto key=command.shortcut;
    if (!key.key) return command.label;
    std::wstring caption=command.label+L"  (";
    if (key.ctrl) caption+=L"Ctrl+";
    if (key.alt) caption+=L"Alt+";
    if (key.shift) caption+=L"Shift+";
    return caption+key.key+L")";
}
int requiredWidth(HWND form,UINT dpi) {
    int right=0;
    // Xn rows place controls at their measured minimum when none grows.
    for (HWND item=GetWindow(form,GW_CHILD);item;item=GetWindow(item,GW_HWNDNEXT)) {
        RECT r{};
        GetWindowRect(item,&r);
        MapWindowPoints(nullptr,form,reinterpret_cast<POINT*>(&r),2);
        right=std::max<int>(right,r.right);
    }
    return right+MulDiv(8,dpi,96);
}
}

ui::Form Toolbar::makeForm(const std::string& mode,bool small) {
    const auto tools=registry.toolbar(mode);
    std::vector<std::wstring> labels;
    int index=0;
    for (const auto* item:registry.modes()) {
        if (item->id==mode) index=int(labels.size());
        labels.push_back(item->label);
    }
    std::vector<ui::Widget> row;
    if (!labels.empty()) {
        row.push_back(ui::label(L"Mode"));
        row.push_back(ui::comboBox(modeSelector,std::move(labels),index));
    }
    if (!tools.empty()) {
        static const auto more=std::make_shared<const ui::Icon>(drawGlyph(Glyph::more));
        static const auto fallback=std::make_shared<const ui::Icon>(drawGlyph(Glyph::tool));
        std::vector<ui::Command> actions;
        if (small) actions.push_back({overflow,L"Tools…",{},L"Tools",more});
        else for (size_t i=0;i<tools.size();++i) {
            const auto& tool=*tools[i];
            const auto icon=icons.find(tool.id);
            actions.push_back({firstAction+int(i),tool.label,{},shortcutCaption(tool),
                               icon==icons.end()?fallback:icon->second});
        }
        auto strip=ui::toolbar(std::move(actions),ui::ToolbarDisplay::iconsOnly,4);
        if (!small) for (size_t i=0;i<tools.size();++i) {
            if (tools[i]->checked) {
                auto& toggle=strip.children[i];
                toggle.type=ui::Type::toggleButton;
                toggle.checked=tools[i]->checked();
                auto style=std::make_shared<ui::ControlStyle>();
                style->checked.background=ui::darkPalette.selection;
                toggle.style=std::move(style);
            }
        }
        row.push_back(std::move(strip));
    }
    ui::Form form;
    form.padding=6;
    form.content=ui::row(std::move(row),6);
    form.onAction=[this,tools](ui::FormView&,ui::Id id){
        if (id==overflow) menu(tools);
        else if (id>=firstAction && size_t(id-firstAction)<tools.size()) host.execute(tools[id-firstAction]->id);
    };
    form.onChange=[this,tools](ui::FormView& form,ui::Id id){
        if (id==modeSelector) {
            const int next=form.selectedIndex(id);
            if (next>=0 && size_t(next)<registry.modes().size()) {
                host.selectMode(registry.modes()[next]->id);
                if (visible) visible->focus(modeSelector);
            }
        } else if (id>=firstAction && size_t(id-firstAction)<tools.size() && tools[id-firstAction]->checked)
            host.execute(tools[id-firstAction]->id);
    };
    return form;
}

bool Toolbar::arrange(HWND window,UINT scale,const ui::Theme& appearance) {
    parent=window;
    dpi=scale;
    theme=appearance;
    RECT client{};
    GetClientRect(parent,&client);
    const int pixels=MulDiv(height,dpi,96);
    auto& page=pages[registry.mode()];
    auto mount=[&](bool small) {
        auto form=makeForm(registry.mode(),small);
        form.theme=theme;
        return ui::win32::embed(parent,std::move(form));
    };
    if (!page.wide) page.wide=mount(false);
    if (!page.wide) return false;
    if (dpi!=page.dpi) {
        SetWindowPos(page.wide->window(),nullptr,0,0,30000,pixels,SWP_NOZORDER|SWP_NOACTIVATE);
        page.width=requiredWidth(page.wide->window(),dpi);
        page.dpi=dpi;
    }
    compact=client.right<page.width;
    if (compact && !page.compact) page.compact=mount(true);
    auto* next=compact?page.compact.get():page.wide.get();
    if (!next) return false;
    if (visible && visible!=next) ShowWindow(visible->window(),SW_HIDE);
    visible=next;
    SetWindowPos(visible->window(),nullptr,0,0,client.right,pixels,SWP_NOZORDER|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    refresh();
    return true;
}

void Toolbar::refresh() {
    if (!visible || !visible->window()) return;
    const auto& modes=registry.modes();
    const auto it=std::find_if(modes.begin(),modes.end(),[&](const Mode* m){return m->id==registry.mode();});
    if (it!=modes.end()) visible->setSelectedIndex(modeSelector,int(it-modes.begin()));
    if (compact) return;
    const auto tools=registry.toolbar(registry.mode());
    for (size_t i=0;i<tools.size();++i) {
        const int id=firstAction+int(i);
        visible->setEnabled(id,registry.available(*tools[i]));
        if (tools[i]->checked) visible->setChecked(id,tools[i]->checked());
    }
}

void Toolbar::menu(const std::vector<const Command*>& commands) {
    HMENU popup=CreatePopupMenu();
    if (!popup) return;
    for (size_t i=0;i<commands.size();++i) {
        auto& command=*commands[i];
        UINT flags=registry.available(command)?MF_STRING:MF_GRAYED;
        if (command.checked && command.checked()) flags|=MF_CHECKED;
        AppendMenuW(popup,flags,i+1,shortcutCaption(command).c_str());
    }
    POINT at{6,MulDiv(height,dpi,96)};
    ClientToScreen(parent,&at);
    RECT anchor{};
    const HWND focused=GetFocus();
    if (visible && IsChild(visible->window(),focused) && GetWindowRect(focused,&anchor))
        at={anchor.left,anchor.bottom};
    const auto selected=TrackPopupMenu(popup,TPM_RETURNCMD|TPM_NONOTIFY,at.x,at.y,0,parent,nullptr);
    DestroyMenu(popup);
    if (selected>0 && size_t(selected)<=commands.size()) host.execute(commands[selected-1]->id);
}

bool Toolbar::preTranslate(MSG& msg) {
    if (!visible) return false;
    HWND form=visible->window();
    return form && (form==msg.hwnd || IsChild(form,msg.hwnd)) && IsDialogMessageW(form,&msg);
}
}
