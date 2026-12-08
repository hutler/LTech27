#pragma once
#include "registry.h"
#include "toolbar_icons.h"
#include "workspace_band.h"
#include "embedded_win32.hpp"
#include <map>

namespace studio {
class Toolbar final : public WorkspaceBand {
public:
    Toolbar(Registry& registry,EditorHost& host,const CommandIcons& icons):registry(registry),host(host),icons(icons) {}
    ~Toolbar() { if (current==this) current=nullptr; }
    bool arrange(HWND parent,UINT dpi,const xn::ui::Theme& theme) override;
    bool preTranslate(MSG& message) override;
    void refresh();
    void modeChanged() { if (parent && !arrange(parent,dpi,theme)) throw std::runtime_error("Cannot mount mode toolbar"); }
    // Both wide and compact forms can be composed before any window exists.
    xn::ui::Form makeForm(const std::string& mode,bool compact);
private:
    using View=xn::ui::win32::EmbeddedForm;
    struct Page {
        std::unique_ptr<View> wide,compact;
        int width=0;
        UINT dpi=0;
    };
    Registry& registry;
    EditorHost& host;
    const CommandIcons& icons;
    std::map<std::string,Page> pages;
    View* visible=nullptr;
    HWND parent=nullptr;
    UINT dpi=96;
    xn::ui::Theme theme;
    bool compact=false;
    void menu(const std::vector<const Command*>& commands);
};
}
