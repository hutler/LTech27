#include "dock_check.h"
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QMouseEvent>
#include <QScreen>
#include <QWindow>
#include <set>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void turnCamera(WorldViewport& view) {
    auto send = [&](QEvent::Type type, QPointF pos, Qt::MouseButton changed, Qt::MouseButtons held) {
        QMouseEvent event(type, pos, view.mapToGlobal(pos), changed, held, Qt::NoModifier);
        QApplication::sendEvent(&view, &event);
    };
    const auto before = view.yaw();
    send(QEvent::MouseButtonPress, {28,28}, Qt::RightButton, Qt::RightButton);
    send(QEvent::MouseMove, {46,28}, Qt::NoButton, Qt::RightButton);
    send(QEvent::MouseButtonRelease, {46,28}, Qt::RightButton, Qt::NoButton);
    require(view.yaw() > before, "viewport did not receive mouse movement");
}
}
void DockCheck::sample(EditorHost& host, const QString& name) {
    const auto file = QDir(directory_).filePath(name + ".png");
    require(host.objects->baseScene()->childCount() > 2, "scene did not load");
    require(host.viewport->capture(file), "Wicked back buffer readback failed");
    QImage image(file);
    const auto expected = host.viewport->size() * host.viewport->devicePixelRatioF();
    require(!image.isNull() &&
        std::abs(image.width()-expected.width()) <= 1 && std::abs(image.height()-expected.height()) <= 1,
        "swap chain does not match native viewport dimensions");
    std::set<QRgb> colors;
    for (int y=0; y<image.height(); y+=11)
        for (int x=0; x<image.width(); x+=11) colors.insert(image.pixel(x,y));
    require(colors.size() > 16, "viewport image is blank");
}

bool DockCheck::advance(EditorHost& host) {
    if (++frames_ % 6) return false;
    const auto stage = frames_/6;
    if (restore_) {
        if (stage == 1) {
            require(host.restoredLayout && host.restoredAssets && host.world->isFloating(), "floating layout did not restore");
            require(host.tabifiedDockWidgets(host.hierarchy).contains(host.inspector), "tab group did not restore");
            require(host.dockWidgetArea(host.assets) == Qt::LeftDockWidgetArea, "late panel lost its dock area");
            sample(host, "restored-floating");
            host.world->setFloating(false);
            host.tabifyDockWidget(host.hierarchy, host.world);
            host.world->raise();
        } else {
            require(!host.world->isFloating() && host.tabifiedDockWidgets(host.hierarchy).contains(host.world),
                    "viewport did not return to tab group");
            turnCamera(*host.viewport);
            sample(host, "redocked");
            return true;
        }
    } else if (stage == 1) {
        sample(host, "docked");
        host.splitDockWidget(host.world, host.assets, Qt::Vertical);
        host.tabifyDockWidget(host.hierarchy, host.inspector);
        host.world->setFloating(true);
        host.world->resize(580, 400);
        targetScreen_ = host.screen();
        for (auto* screen : QGuiApplication::screens()) {
            if (screen != host.screen()) { targetScreen_ = screen; break; }
        }
        host.world->move(targetScreen_->availableGeometry().center() - host.world->rect().center());
        host.world->activateWindow();
        host.viewport->setFocus(Qt::OtherFocusReason);
    } else {
        require(host.world->isFloating() && host.viewport->window() == host.world, "viewport lacks a floating window");
        require(host.world->windowHandle()->screen() == targetScreen_, "floating viewport on wrong monitor");
        require(host.viewport->hasFocus(), "floating viewport lost keyboard focus");
        turnCamera(*host.viewport);
        sample(host, "floating");
        require(host.close(), "editor refused to close");
        return true;
    }
    return false;
}

