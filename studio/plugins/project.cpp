#include "../plugin.h"
#include "../layout.h"
#include "../toolbar_icons.h"
using namespace studio;
using namespace xn;

extern "C" __declspec(dllexport) CommandMenu ltechCommandMenu(const char* id) {
    const std::string_view command=id;
    return command=="project.new" || command=="project.open"?CommandMenu::file:CommandMenu::none;
}

extern "C" __declspec(dllexport) bool ltechToolbarIcon(const char* id,ui::Icon& out) {
    return stockCommandIcon(id,out,{{"project.new",Glyph::newProject},{"project.open",Glyph::openProject}});
}

extern "C" __declspec(dllexport) bool ltechRegisterPlugin(std::uint32_t version, EditorHost& host, Plugin& p) {
    if (version != pluginApiVersion) return false;
    enum { title=1, tree, openRecent };
    p.id="studio.project";
    p.commands={
        {"project.new",L"New Project",10,[&]{host.chooseProject(true);},{},{L'N',true,false,true}},
        {"project.open",L"Open Project",20,[&]{host.chooseProject(false);},{},{L'O',true,false,true}},
        {"project.recent",L"Open Selected",0,[&]{
            const auto idx=host.form(projectPanel)->selectedTreeId(tree);
            host.openProjectFile(host.recentProjects().at(idx-1));
        },[&]{
            auto* form=host.form(projectPanel);
            const int idx=form?form->selectedTreeId(tree):0;
            return idx>0 && size_t(idx)<=host.recentProjects().size();
        },{},{},false}
    };
    auto list=ui::treeView(tree,{});
    list.grow=true;
    ui::Form panel;
    panel.padding=8;
    panel.content=ui::column({ui::label(L"",title),ui::label(L"Recent Projects"),list,
                               ui::button(openRecent,L"Open Selected")});
    panel.onAction=[&](ui::FormView&,ui::Id id){ if (id==openRecent) host.execute("project.recent"); };
    panel.onChange=[](ui::FormView& view,ui::Id id){ if(id==tree) view.setEnabled(openRecent,view.selectedTreeId(tree)>0); };
    p.panels.push_back({projectPanel,L"Project",std::move(panel)});
    p.refresh=[&](Change change){
        if (change!=Change::document) return;
        auto* view=host.form(projectPanel);
        view->setText(title,host.projectFile().empty()?L"No project open":host.projectFile().wstring());
        std::vector<ui::TreeNode> rows;
        for (const auto& file:host.recentProjects()) rows.push_back({-1,file.wstring(),{},{},int(rows.size()+1)});
        view->setTreeNodes(tree,std::move(rows));
        view->setEnabled(openRecent,view->selectedTreeId(tree)>0);
    };
    return true;
}
