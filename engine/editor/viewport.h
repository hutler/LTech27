#pragma once
#include <QWidget>
#include <filesystem>
#include <functional>
#include <memory>
#include "wicked_viewport.h"
#include "tool_api.h"

class WorldViewport final : public QWidget {
public:
    explicit WorldViewport(const std::filesystem::path& scene);
    ~WorldViewport() override;
    bool renderFrame();
    bool capture(const QString& path);
    float yaw() const;
    WickedViewport& scene() { return renderer_; }
    void setTool(ViewportTool* tool, ToolContext* context);
    bool cancelGesture();
    QPointF project(const std::array<float,3>& p) const;
    std::function<void(const std::vector<EditorObject>&)> sceneLoaded;
    std::function<bool(const QString&)> canEditHit;

protected:
    QPaintEngine* paintEngine() const override { return nullptr; }
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void focusOutEvent(QFocusEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;

private:
    WickedViewport renderer_;
    std::optional<ToolPointer> pointer(QPointF pixels, bool hitTest) const;
    ViewportTool* tool_ = nullptr;
    ToolContext* context_ = nullptr;
    bool dragging_ = false;
    QPointF lastPointer_;
};

