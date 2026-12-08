#include "level_views.h"
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
double coord(const Point3& point,int axis) {return point[std::abs(axis)-1]*(axis>0?1:-1);}
void set(Point3& point,int axis,double value) {point[std::abs(axis)-1]=axis>0?value:-value;}
}
Point3 OrthoView::world(const SurfacePoint& hit) const {
    Point3 result{};
    set(result,horizontal,centerX+(hit.x-hit.width/2)/zoom);
    set(result,vertical,centerY+(hit.height/2-hit.y)/zoom);
    return result;
}
bool OrthoView::input(LevelViews& views,const xn::dock::SurfaceInput& e) {
    namespace dock=xn::dock;
    using Kind=dock::InputKind;
    using Button=dock::MouseButton;
    const auto cursor=world({panel,e.x,e.y,e.width,e.height});
    if (e.kind==Kind::cancel || (e.kind==Kind::key && e.key==dock::Key::escape)) {
        panning=false;
        views.finish(panel,false);
        return true;
    }
    if (e.kind==Kind::wheel && !views.move && !panning) {
        zoom=std::clamp(zoom*std::pow(1.25,e.wheel),4.,256.);
        auto after=world({panel,e.x,e.y,e.width,e.height});
        centerX+=coord(cursor,horizontal)-coord(after,horizontal);
        centerY+=coord(cursor,vertical)-coord(after,vertical);
        return true;
    }
    if (e.kind==Kind::down) {
        downX=e.x;downY=e.y;
        if (e.button==Button::middle) {
            panning=true;panX=centerX;panY=centerY;
            return true;
        }
        if (e.button!=Button::primary) return false;
        std::string hit;
        double best=10./zoom; // Pivots remain selectable for missing assets.
        for (const auto& item:views.items) {
            const auto distance=std::hypot(coord(cursor,horizontal)-coord(item.transform.position,horizontal),
                                           coord(cursor,vertical)-coord(item.transform.position,vertical));
            if (distance<best) {best=distance;hit=item.id;}
        }
        if (views.tool==gizmo::Operation::translate) views.begin(panel,hit);
        else views.select(hit);
        return true;
    }
    if (e.kind==Kind::move || e.kind==Kind::up) {
        if (panning) {
            centerX=panX-(e.x-downX)/zoom;
            centerY=panY+(e.y-downY)/zoom;
            if (e.kind==Kind::up) panning=false;
            return true;
        }
        if (!views.move || views.move->panel!=panel) return false;
        Point3 delta{};
        set(delta,horizontal,(e.x-downX)/zoom);
        set(delta,vertical,(downY-e.y)/zoom);
        views.translate(panel,delta,!e.ctrl);
        if (e.kind==Kind::up) views.finish(panel,true);
        return true;
    }
    return false;
}
}
