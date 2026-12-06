#include "viewport.h"
#include <QKeyEvent>
#include <QMouseEvent>

WorldViewport::WorldViewport(const std::filesystem::path& scene) : renderer_(scene) {
    setAttribute(Qt::WA_NativeWindow);
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(160, 120);
}
WorldViewport::~WorldViewport() = default;
bool WorldViewport::renderFrame() {
    if (!isVisible() || visibleRegion().isEmpty() || window()->isMinimized()) return false;
    const bool starting = renderer_.objects().empty();
    const bool rendered = renderer_.render(reinterpret_cast<void*>(winId()));
    if (starting && sceneLoaded) sceneLoaded(renderer_.objects());
    return rendered;
}
bool WorldViewport::capture(const QString& path) {
    return renderer_.capture(path.toStdString());
}
float WorldViewport::yaw() const { return renderer_.yaw(); }
void WorldViewport::mousePressEvent(QMouseEvent* e) {
    setFocus(Qt::MouseFocusReason);
    lastPointer_ = e->position();
    if (e->button() == Qt::LeftButton && tool_) {
        if (auto p = pointer(e->position(),true); p && (!canEditHit || canEditHit(p->hitId))) {
            dragging_ = tool_->press(*context_,*p);
        }
    }
    e->accept();
}
void WorldViewport::mouseMoveEvent(QMouseEvent* e) {
    if (dragging_) {
        if (auto p = pointer(e->position(),false)) tool_->move(*context_,*p);
        return;
    }
    if (e->buttons() & Qt::RightButton) {
        const auto delta = e->position() - lastPointer_;
        renderer_.turn(float(delta.x()) * .004f, -float(delta.y()) * .004f);
    }
    lastPointer_ = e->position();
}
void WorldViewport::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && cancelGesture()) { e->accept(); return; }
    if (dragging_) { e->ignore(); return; }
    float x = 0, z = 0;
    switch (e->key()) {
        case Qt::Key_W: z = 1; break;
        case Qt::Key_S: z = -1; break;
        case Qt::Key_A: x = -1; break;
        case Qt::Key_D: x = 1; break;
        default: QWidget::keyPressEvent(e); return;
    }
    renderer_.move(.25f * x, .25f * z);
    e->accept();
}
std::optional<ToolPointer> WorldViewport::pointer(QPointF pixels,bool hitTest) const {
    if (!width() || !height()) return {};
    const auto r = renderer_.ray(float(pixels.x()/width()),float(pixels.y()/height()),hitTest);
    if (!r.ready) return {};
    const auto vec = [](auto a) { return QVector3D(a[0],a[1],a[2]); };
    return ToolPointer{pixels,vec(r.origin),vec(r.direction),vec(r.position),vec(r.normal),
                       QString::fromStdString(r.object),r.hit};
}
QPointF WorldViewport::project(const std::array<float,3>& p) const {
    const auto uv = renderer_.project(p);
    return {uv[0]*width(),uv[1]*height()};
}
void WorldViewport::setTool(ViewportTool* tool, ToolContext* context) {
    cancelGesture();
    tool_ = tool;
    context_ = context;
}
bool WorldViewport::cancelGesture() {
    if (!dragging_) return false;
    dragging_ = false;
    tool_->cancel(*context_);
    return true;
}
void WorldViewport::mouseReleaseEvent(QMouseEvent* e) {
    if (dragging_ && e->button() == Qt::LeftButton) {
        dragging_ = false;
        if (auto p = pointer(e->position(),false)) tool_->release(*context_,*p);
        else tool_->cancel(*context_);
        e->accept();
    } else QWidget::mouseReleaseEvent(e);
}
void WorldViewport::focusOutEvent(QFocusEvent* event) {
    cancelGesture();
    QWidget::focusOutEvent(event);
}

