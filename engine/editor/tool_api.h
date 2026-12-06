#pragma once
#include "document_edits.h"
#include <array>

struct PixelPoint { double x=0, y=0; };
using ToolVector = std::array<float,3>;

struct ToolPointer {
    PixelPoint pixels;
    ToolVector origin, direction, hitPosition, hitNormal;
    std::string hitId;
    bool hit = false;
};
class ToolContext {
public:
    virtual ~ToolContext() = default;
    virtual DocumentEdits& document() = 0;
    virtual std::string newObjectId() const = 0;
    virtual float gridStep() const = 0;
    // face = axis * 2 + side (min=0, max=1), or -1 for the entire object.
    virtual void select(const std::string& id, int face = -1) = 0;
};
class ViewportTool {
public:
    virtual ~ViewportTool() = default;
    virtual std::string title() const = 0;
    virtual std::string hint() const = 0;
    virtual bool press(ToolContext&, const ToolPointer&) = 0;
    virtual void move(ToolContext&, const ToolPointer&) = 0;
    virtual void release(ToolContext&, const ToolPointer&) = 0;
    virtual void cancel(ToolContext&) = 0;
};
// Native C++ ABI. Build host and plugins with matching headers, toolchain and shared CRT.
inline constexpr std::uint32_t viewportToolVersion = 1;
struct ViewportToolApi {
    std::uint32_t version;
    ViewportTool* (*create)();
    void (*destroy)(ViewportTool*) noexcept;
};
using GetViewportToolApi = const ViewportToolApi* (*)(std::uint32_t) noexcept;
