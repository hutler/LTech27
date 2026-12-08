#include "registry.h"
#include "layout.h"
#include "workspace_band.h"
#include "dock_layout_file.hpp"
#include "dock_tab.hpp"
#include <algorithm>
#include <iostream>

namespace studio {
namespace {
void check(bool value,const char* message) {
    if (!value) throw std::runtime_error(message);
}

void checkLayout(const std::vector<int>& menu,int project,bool rearranged) {
    using namespace xn::dock::detail;
    auto windows=decodeLayout(initialLayout,menu);
    check(windows.size()==1,"Expected the Studio primary window");
    auto& host=windows.front();
    auto* group=host.root.findPanel(project);
    check(group && group==host.root.findPanel(contentPanel) && group->active==project &&
          group->tabs==std::vector<int>{project,contentPanel},"Expected Project and Content in one tab group");
    if (rearranged) {
        std::reverse(group->tabs.begin(),group->tabs.end());
        host.root.ratio=0.61;
    }
    const auto original=encodeLayout({{host.frame,host.root}});
    const auto tabs=group->tabs;
    const auto areas=xn::layout(host.root,dockAreaBelowToolbar({0,0,1360,800},26,true,true));
    const auto area=std::find_if(areas.begin(),areas.end(),[&](const xn::Area& a){return a.group==group;});
    check(area!=areas.end(),"Project area missing from dock layout");

    // Same geometry, menu-derived policy and hit test used by the Win32 workspace.
    constexpr int maxTabWidth=112, tabHeight=34;
    const int slot=int(std::find(tabs.begin(),tabs.end(),project)-tabs.begin());
    const auto tab=tabBounds(*area,slot,maxTabWidth,tabHeight);
    const TabClosePolicy closePolicy;
    const auto close=tabCloseBounds(tab,closePolicy.enabled(project,menu));
    check(close.w>0 && close.h>0,"Project tab has no close button");
    const xn::Point pointer{close.x+close.w/2,close.y+close.h/2};
    const auto hit=hitTab(areas,pointer,maxTabWidth,tabHeight);
    check(hit.panel==project && tabCloseBounds(hit.bounds,closePolicy.enabled(hit.panel,menu)).contains(pointer),
          "The close button did not hit Project");
    group->setTabVisible(hit.panel,false);
    check(group->hidden.count(project) && group->tabs==tabs && group->visibleTabs()==1 &&
          group->active==contentPanel,"Closing Project lost its slot or did not activate Content");

    // Reload while hidden, then apply the View-menu visibility toggle to its registered panel ID.
    auto restored=decodeLayout(encodeLayout({{host.frame,host.root}}),menu);
    check(restored.size()==1,"Cannot reload the hidden tab layout");
    auto& reopened=restored.front();
    auto* target=reopened.root.findPanel(project);
    check(target && target->tabs==tabs && target->hidden.count(project) && target->active==contentPanel,
          "Hidden state or tab order lost on reload");
    target->setTabVisible(project,target->hidden.count(project)!=0);
    check(target->active==project && !target->hidden.count(project) &&
          encodeLayout({{reopened.frame,reopened.root}})==original,"Showing Project changed the original dock layout");
}
}

void testProjectTab(const Registry& registry) {
    std::vector<int> menu;
    int project=0;
    for (const auto& plugin:registry.plugins()) for (const auto& panel:plugin.panels) {
        menu.push_back(panel.id);
        if (panel.title==L"Project" && plugin.id=="studio.project") project=panel.id;
    }
    std::sort(menu.begin(),menu.end());
    check(project==projectPanel,"Missing Project panel from the stock plugin");
    checkLayout(menu,project,false);
    checkLayout(menu,project,true);
    std::cout<<"Project close hit and View restore preserve both original and reordered layouts\n";
}
}
