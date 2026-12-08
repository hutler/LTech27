#pragma once
#include "../layout.h"
#include "../plugin.h"
#include "render_modes.h"
#include <xn/extensions/gizmo.hpp>
#include <cmath>
#include <map>
#include <optional>

namespace studio {
namespace gizmo=xn::gizmo;
struct ViewInstance {
    std::string id,name;
    fs::path source;
    fs::file_time_type stamp;
    PrefabTransform transform;
};
struct LevelViews {
    EditorHost& host;
    bool grid=true;
    std::uint64_t revision=0;
    std::vector<ViewInstance> items;
    gizmo::Operation tool=gizmo::Operation::translate;
    struct Move {
        int panel;
        std::string id;
        PrefabTransform start,preview;
        std::optional<gizmo::Manipulator> handle;
    };
    std::optional<Move> move;
    const PrefabTransform& transform(const ViewInstance& item) const {
        return move && move->id==item.id?move->preview:item.transform;
    }
    const Point3& position(const ViewInstance& item) const {
        return transform(item).position;
    }
    void select(const std::string& id) {
        auto* map=host.document();
        if (map && map->selectedObject!=id) {
            map->selectedObject=id;
            host.changed(Change::objects);
        }
    }
    void begin(int panel,const std::string& id) {
        select(id);
        for (const auto& item:items) if (item.id==id) {
            move=Move{panel,id,item.transform,item.transform};
            break;
        }
    }
    void translate(int panel,Point3 delta,bool snap) {
        if (!move || move->panel!=panel) return;
        const auto previous=move->preview.position;
        for (int i=0;i<3;++i) {
            const auto v=move->start.position[i]+delta[i];
            move->preview.position[i]=snap && delta[i]!=0?std::round(v):v;
        }
        if (previous!=move->preview.position) {++revision;host.repaint();}
    }
    void finish(int panel,bool commit) {
        if (!move || move->panel!=panel) return;
        auto gesture=std::move(*move);
        move.reset();
        ++revision;
        auto* map=host.document();
        if (commit && map && map->selectedObject==gesture.id && map->transformPrefab(gesture.id,gesture.preview)) host.changed(Change::objects);
        else host.repaint();
    }
};

struct OrthoView {
    int panel;
    const wchar_t* name;
    int horizontal,vertical; // Signed, one-based world axes.
    double zoom=32,centerX=0,centerY=0;
    int downX=0,downY=0;
    double panX=0,panY=0;
    bool panning=false;
    Point3 world(const SurfacePoint& hit) const;
    bool input(LevelViews& views,const xn::dock::SurfaceInput& event);
};
struct ViewportRenderer {
    virtual ~ViewportRenderer()=default;
    virtual xn::dock::NativePanel panel(OrthoView* ortho=nullptr)=0;
    virtual bool compilingPipelines() const=0;
    virtual bool capture(int panel,const fs::path& output) const=0;
    virtual std::optional<Point3> ground(const SurfacePoint&) const=0;
    virtual void documentChanged()=0;
};
inline constexpr int viewportModeControl=201,viewportRenderControl=202,viewportHeaderHeight=30;
struct ViewportProvider {
    virtual std::unique_ptr<ViewportRenderer> createViewports(LevelViews&)=0;
protected:
    ~ViewportProvider()=default;
};
std::unique_ptr<ViewportRenderer> makeWickedViewports(LevelViews&);
}
