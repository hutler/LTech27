#include "../box_record.h"
#include "../tool_api.h"
#include <algorithm>
#include <cmath>

namespace {
ToolVector operator+(ToolVector a,ToolVector b) { return {a[0]+b[0],a[1]+b[1],a[2]+b[2]}; }
ToolVector operator-(ToolVector a,ToolVector b) { return {a[0]-b[0],a[1]-b[1],a[2]-b[2]}; }
ToolVector operator*(float s,ToolVector a) { return {s*a[0],s*a[1],s*a[2]}; }
float dot(ToolVector a,ToolVector b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
float length(ToolVector a) { return std::sqrt(dot(a,a)); }
std::optional<ToolVector> floorPoint(const ToolPointer& p) {
    if (p.direction[1] >= -.001f) return {};
    const float t = -p.origin[1] / p.direction[1];
    if (t <= 0 || t > 250.f) return {};
    return p.origin + t * p.direction;
}
float snap(float v, float step) { return std::round(v / step) * step; }
}

class BrushTool final : public ViewportTool {
public:
    std::string title() const override { return "Brush"; }
    std::string hint() const override {
        return "Drag on the floor to draw a box. Drag a face to resize. Esc cancels.";
    }
    bool press(ToolContext& ctx, const ToolPointer& p) override {
        if (edit_) return false;
        original_ = ctx.document().record(p.hitId);
        auto bounds = boxGeometry(original_);
        grid_ = ctx.gridStep();
        startPixels_ = p.pixels;
        moved_ = false;
        face_ = -1;
        if (bounds) {
            startBox_ = *bounds;
            int axis = 0;
            for (int i=1; i<3; ++i)
                if (std::abs(p.hitNormal[i]) > std::abs(p.hitNormal[axis])) axis = i;
            face_ = axis*2 + (p.hitNormal[axis] > 0 ? 1 : 0);
            start_ = p.hitPosition;
            planeNormal_ = p.direction;
            planeNormal_[axis] = 0;
            endOn_ = dot(planeNormal_,planeNormal_) < .025f;
            if (!endOn_) planeNormal_ = (1.f/length(planeNormal_)) * planeNormal_;
            // The projected axis degenerates when looking straight at the face.
            metersPerPixel_ = std::max(.004f, length(p.origin-start_) * .002f);
            id_ = p.hitId;
        } else {
            auto floor = floorPoint(p);
            if (!floor || (p.hit && length(p.hitPosition-p.origin)+.04f < length(*floor-p.origin))) return false;
            start_ = *floor;
            id_ = ctx.newObjectId();
        }
        if (!edit_.begin(ctx.document(),face_ < 0 ? "Create brush" : "Move brush face")) return false;
        if (face_ >= 0) ctx.select(id_, face_);
        return true;
    }
    void move(ToolContext& ctx, const ToolPointer& p) override {
        if (!edit_) return;
        if (!moved_ && std::hypot(startPixels_.x-p.pixels.x,startPixels_.y-p.pixels.y) < 4.) return;
        moved_ = true;
        BoxBounds box;
        if (face_ < 0) {
            const auto floor = floorPoint(p);
            if (!floor) return;
            box.high[1] = 2 * grid_;
            for (int axis : {0,2}) {
                const float a = snap(start_[axis], grid_);
                float b = snap((*floor)[axis], grid_);
                if (b == a) b += (*floor)[axis] < start_[axis] ? -grid_ : grid_;
                box.low[axis] = std::min(a,b);
                box.high[axis] = std::max(a,b);
            }
        } else {
            box = startBox_;
            const int axis = face_/2;
            const bool high = face_%2 != 0;
            float delta;
            if (endOn_) {
                delta = float(startPixels_.y-p.pixels.y) * metersPerPixel_ * (high ? 1.f : -1.f);
            } else {
                const float denom = dot(p.direction,planeNormal_);
                if (std::abs(denom) < .001f) return;
                const float t = dot(start_-p.origin,planeNormal_) / denom;
                if (t <= 0 || t > 500.f) return;
                delta = (p.origin + t*p.direction - start_)[axis];
            }
            if (high) box.high[axis] = std::max(box.low[axis]+grid_,snap(startBox_.high[axis]+delta,grid_));
            else box.low[axis] = std::min(box.high[axis]-grid_,snap(startBox_.low[axis]+delta,grid_));
        }
        Json base = original_.value_or(Json{{"type","BoxBrush"},{"name","Box Brush"}});
        edit_.write(id_,withBounds(base,box));
        ctx.select(id_, face_);
    }
    void release(ToolContext& ctx, const ToolPointer& p) override {
        if (!edit_) return;
        move(ctx,p);
        edit_.commit();
    }
    void cancel(ToolContext&) override { edit_.cancel(); }
private:
    ScopedEdit edit_;
    std::string id_;
    Record original_;
    BoxBounds startBox_;
    ToolVector start_, planeNormal_;
    PixelPoint startPixels_;
    float grid_ = .5f, metersPerPixel_ = 0;
    int face_ = -1;
    bool endOn_ = false, moved_ = false;
};
extern "C" __declspec(dllexport) const ViewportToolApi* ltechGetViewportTool(std::uint32_t version) noexcept {
    static const ViewportToolApi api{viewportToolVersion, []() -> ViewportTool* { return new BrushTool; },
        [](ViewportTool* tool) noexcept { delete tool; }};
    return version == api.version ? &api : nullptr;
}

