#include "../plugin.h"
#include "../layout.h"
#include "../toolbar_icons.h"
#include "level_views.h"
using namespace studio;
using namespace xn;

extern "C" __declspec(dllexport) bool ltechToolbarIcon(const char* id,ui::Icon& out) {
    return stockCommandIcon(id,out,{{"level.move",Glyph::move},{"level.rotate",Glyph::rotate},
                                     {"level.scale",Glyph::scale},{"level.grid",Glyph::grid}});
}

namespace {
enum { tree=1, mapName, selectedInfo };
std::wstring wide(const std::string& value) { return fs::u8path(value).wstring(); }

struct LevelView {
    EditorHost& host;
    std::vector<std::wstring> sceneInfo,levelInfo;
    LevelViews views;
    std::unique_ptr<ViewportRenderer> renderer;
    std::array<OrthoView,4> orthos{{
        {topView,L"Top",1,3},{bottomView,L"Bottom",1,-3},
        {leftView,L"Left",-3,2},{rightView,L"Right",3,2}
    }};
    LevelView(EditorHost& h,ViewportProvider& graphics):host(h),views{h},renderer(graphics.createViewports(views)) {}
    bool refreshing=false;
    std::vector<std::string> objectIds;
    std::map<std::string,fs::path> sources;

    void refresh() {
        refreshing=true;
        struct Reset {bool& flag;~Reset(){flag=false;}} reset{refreshing};
        sceneInfo.clear();
        levelInfo.clear();
        objectIds.clear();
        sources.clear();
        ++views.revision;
        views.items.clear();
        views.move.reset();
        std::vector<ui::TreeNode> objects,levels;
        auto* map=host.document();
        int selected=0,active=0;
        if (map) for (const auto& level:map->levels) {
            const auto label=wide(level.name);
            const int parent=int(objects.size());
            const auto info=label+L"\n"+wide(level.id);
            sceneInfo.push_back(info);
            levelInfo.push_back(info);
            if (level.id==map->activeLevel) active=int(levels.size()+1);
            levels.push_back({-1,label+(level.id==map->activeLevel?L"  ·  active":L"")+(level.id==map->manifest.at("startup")?L"  ·  startup":L""),
                              {},{},int(levels.size()+1)});
            objects.push_back({-1,label,{},{},parent+1});
            objectIds.emplace_back();
            for (const auto& entry:level.records.items()) {
                const auto& data=entry.value();
                const auto name=wide(data.value("name",entry.key()));
                objects.push_back({parent,name,{},{},int(objects.size()+1)});
                sceneInfo.push_back(name+L"  ·  "+wide(data.value("type",std::string{}))+L"\n"+wide(entry.key()));
                objectIds.push_back(entry.key());
                if (entry.key()==map->selectedObject) selected=int(objects.size());
                if (data.value("type",std::string{})=="PrefabInstance") {
                    const auto id=data.at("assetId").get<std::string>();
                    auto [it,first]=sources.try_emplace(id);
                    if (first) it->second=host.resolveAsset(id);
                    const auto& file=it->second;
                    std::error_code ec;
                    views.items.push_back({entry.key(),data.value("name",entry.key()),file,fs::last_write_time(file,ec),
                        PrefabTransform::read(data)});
                    sceneInfo.back()+=L"\nPrefab: "+(file.empty()?L"Missing asset":file.lexically_relative(host.projectFile().parent_path()).wstring())+
                        L"\nAsset ID: "+wide(id)+L"\nPosition: "+wide(data.at("position").dump())+
                        L"\nRotation (xyzw): "+wide(Json(views.items.back().transform.rotation).dump())+
                        L"\nScale: "+wide(Json(views.items.back().transform.scale).dump());
                }
            }
        }
        host.form(scenePanel)->setTreeNodes(tree,std::move(objects));
        host.form(levelsPanel)->setTreeNodes(tree,std::move(levels));
        host.form(scenePanel)->setSelectedTreeId(tree,selected);
        host.form(levelsPanel)->setSelectedTreeId(tree,active);
        auto* details=host.form(detailsPanel);
        details->setText(selectedInfo,selected?sceneInfo[selected-1]:L"Nothing selected");
        details->setTextSilently(mapName,map?wide(map->name()):L"");
        details->setEnabled(mapName,map!=nullptr);
    }

    ui::Form outliner(Panel id) {
        ui::Form panel;
        panel.padding=8;
        auto list=ui::treeView(tree,{});
        list.grow=true;
        panel.content=ui::column({list});
        panel.onChange=[this,id](ui::FormView& form,ui::Id control){
            if (control!=tree || refreshing) return;
            const int index=form.selectedTreeId(tree);
            const auto& rows=id==scenePanel?sceneInfo:levelInfo;
            if (index>0 && size_t(index)<=rows.size()) {
                auto* map=host.document();
                if (!map) return;
                if (id==levelsPanel) {
                    const auto& active=map->levels[index-1].id;
                    if (map->activeLevel!=active) {
                        map->activeLevel=active;map->selectedObject.clear();
                        refresh();host.repaint();
                    }
                } else {map->selectedObject=objectIds[index-1];++views.revision;host.repaint();}
                host.form(detailsPanel)->setText(selectedInfo,rows[index-1]);
            } else if (auto* detail=host.form(detailsPanel)) detail->setText(selectedInfo,L"Nothing selected");
        };
        return panel;
    }

};
}

extern "C" __declspec(dllexport) bool ltechRegisterPlugin(std::uint32_t version,EditorHost& host,Plugin& p) {
    if (version!=pluginApiVersion) return false;
    auto* graphics=dynamic_cast<ViewportProvider*>(&host);
    if (!graphics) return false;
    auto view=std::make_shared<LevelView>(host,*graphics);
    p.drop=[view,&host](const SurfacePoint& hit,const DragAsset& asset,bool commit) {
        auto* map=host.document();
        if (!map || asset.type!="prefab" || asset.id.empty() ||
            hit.x<0 || hit.y<0 || hit.x>=hit.width || hit.y>=hit.height) return false;
        auto body=hit;
        body.y-=viewportHeaderHeight;
        body.height-=viewportHeaderHeight;
        if (body.y<0 || body.height<=0) return false;
        std::optional<Point3> position;
        if (hit.panel==viewport) position=view->renderer->ground(body);
        else for (const auto& ortho:view->orthos) if (ortho.panel==hit.panel) position=ortho.world(body);
        if (!position) return false;
        if (commit) {
            for (auto& v:*position) v=std::round(v);
            map->placePrefab(asset.id,asset.name,*position);
            host.changed(Change::objects);
        }
        return true;
    };
    p.id="studio.level";
    p.modes={{"level.edit",L"Level",10}};
    p.commands={
        {"level.grid",L"Grid",100,[view,&host]{view->views.grid=!view->views.grid;host.repaint();},
            {},{},"level.edit",true,[view]{return view->views.grid;}},
        {"level.rename",L"Map Name",0,[&]{
            host.document()->setName(fs::path(host.form(detailsPanel)->text(mapName)).u8string());
            host.changed(Change::properties);
        },[&]{return host.document()!=nullptr;},{},{},false}
    };
    auto addTool=[&](const char* id,const wchar_t* label,int order,gizmo::Operation tool) {
        p.commands.push_back({id,label,order,[view,tool]{
            view->views.tool=tool;++view->views.revision;view->host.repaint();
        },[view]{return !view->views.move;},{},"level.edit",true,[view,tool]{return view->views.tool==tool;}});
    };
    addTool("level.move",L"Move (W)",90,gizmo::Operation::translate);
    addTool("level.rotate",L"Rotate (E)",91,gizmo::Operation::rotate);
    addTool("level.scale",L"Scale (R)",92,gizmo::Operation::scale);
    ui::Form details;
    details.padding=8;
    details.content=ui::column({ui::label(L"Map Name"),ui::textField(mapName,L""),
                                ui::label(L"Selection"),ui::label(L"",selectedInfo)});
    details.onChange=[&](ui::FormView&,ui::Id id){ if (id==mapName) host.execute("level.rename"); };
    p.panels={{viewport,L"Perspective",view->renderer->panel()},{scenePanel,L"Scene Outliner",view->outliner(scenePanel)},
              {levelsPanel,L"Sublevels",view->outliner(levelsPanel)},{detailsPanel,L"Details",std::move(details)}};
    for (auto& ortho:view->orthos) p.panels.push_back({ortho.panel,ortho.name,view->renderer->panel(&ortho)});
    p.refresh=[view](Change change){
        if (change==Change::document) view->renderer->documentChanged();
        if (change==Change::document || change==Change::objects || change==Change::assets) view->refresh();
    };
    return true;
}
