#include "layout.h"
#include "workspace_band.h"
#include "dock_layout_file.hpp"
#include <iostream>

int main() {
    using namespace studio;
    using namespace xn::dock::detail;
    const std::vector<int> panels{viewport, projectPanel, contentPanel, scenePanel, levelsPanel, detailsPanel,
        topView,bottomView,leftView,rightView};
    auto layout=decodeLayout(initialLayout,panels);
    if (layout.size()!=1) return 1;
    auto& host=layout.front();
    auto& root=host.root;
    const xn::Rect client{0,0,1360,800};
    const auto primary=dockAreaBelowToolbar(client,26,true,true);
    if (primary.y!=WorkspaceBand::height || primary.y+primary.h!=774 ||
        dockAreaBelowToolbar(client,26,false,true).y!=0 || dockAreaBelowToolbar(client,26,true,false).y!=0 ||
        dockAreaBelowToolbar({0,0,120,24},26,true,true).h!=0) return 1;
    for (const auto& pane:xn::layout(root,primary))
        if (pane.bounds.y<primary.y || pane.bounds.y+pane.bounds.h>774) return 1;
    auto* scene=root.findPanel(scenePanel);
    if (!scene || scene!=root.findPanel(levelsPanel) || !root.findPanel(viewport) || !root.findPanel(detailsPanel) ||
        !root.findPanel(projectPanel) || root.findPanel(projectPanel)!=root.findPanel(contentPanel)) return 1;
    // Hide the scene tab, activate sublevels and remember a resized inspector.
    scene->hidden.insert(scenePanel);
    scene->active=levelsPanel;
    root.ratio=.61;
    const auto saved=encodeLayout({{host.frame,root}});
    auto restored=decodeLayout(saved,panels);
    if (restored.size()!=1) return 1;
    auto& again=restored.front().root;
    auto* tabs=again.findPanel(levelsPanel);
    if (!tabs || !tabs->hidden.count(scenePanel) || tabs->active!=levelsPanel || again.ratio!=root.ratio) return 1;
    std::cout<<"Workspace layout survived save and restore\n";
}
