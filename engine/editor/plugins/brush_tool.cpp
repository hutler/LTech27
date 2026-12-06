#include "../box_record.h"
#include <QLineF>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace {
std::optional<QVector3D> floorPoint(const ToolPointer& p) {
    if (p.direction.y() >= -.001f) return {};
    const float t = -p.origin.y() / p.direction.y();
    if (t <= 0 || t > 250.f) return {};
    return p.origin + t * p.direction;
}
float snap(float v, float step) { return std::round(v / step) * step; }
}

class BrushTool final : public QObject, public ViewportTool {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID LTECH_VIEWPORT_TOOL_IID)
    Q_INTERFACES(ViewportTool)
public:
    QString title() const override { return tr("Brush"); }
    QString hint() const override {
        return tr("Drag on the floor to draw a box. Drag a face to resize. Esc cancels.");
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
            endOn_ = planeNormal_.lengthSquared() < .025f;
            planeNormal_.normalize();
            // The projected axis degenerates when looking straight at the face.
            metersPerPixel_ = std::max(.004f, (p.origin-start_).length() * .002f);
            id_ = p.hitId;
        } else {
            auto floor = floorPoint(p);
            if (!floor || (p.hit && (p.hitPosition-p.origin).length()+.04f < (*floor-p.origin).length())) return false;
            start_ = *floor;
            id_ = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        if (!edit_.begin(ctx.document(),face_ < 0 ? tr("Create brush") : tr("Move brush face"))) return false;
        if (face_ >= 0) ctx.select(id_, face_);
        return true;
    }
    void move(ToolContext& ctx, const ToolPointer& p) override {
        if (!edit_) return;
        if (!moved_ && QLineF(startPixels_, p.pixels).length() < 4.) return;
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
                delta = float(startPixels_.y()-p.pixels.y()) * metersPerPixel_ * (high ? 1.f : -1.f);
            } else {
                const float denom = QVector3D::dotProduct(p.direction,planeNormal_);
                if (std::abs(denom) < .001f) return;
                const float t = QVector3D::dotProduct(start_-p.origin,planeNormal_) / denom;
                if (t <= 0 || t > 500.f) return;
                delta = (p.origin + t*p.direction - start_)[axis];
            }
            if (high) box.high[axis] = std::max(box.low[axis]+grid_,snap(startBox_.high[axis]+delta,grid_));
            else box.low[axis] = std::min(box.high[axis]-grid_,snap(startBox_.low[axis]+delta,grid_));
        }
        QJsonObject base = original_.value_or(QJsonObject{{"type","BoxBrush"},{"name",tr("Box Brush")}});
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
    QString id_;
    Record original_;
    BoxBounds startBox_;
    QVector3D start_, planeNormal_;
    QPointF startPixels_;
    float grid_ = .5f, metersPerPixel_ = 0;
    int face_ = -1;
    bool endOn_ = false, moved_ = false;
};
#include "brush_tool.moc"

