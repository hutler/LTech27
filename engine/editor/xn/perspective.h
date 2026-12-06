#pragma once
#include "../tool_api.h"
#include "../world_document.h"
#include "../wicked_viewport.h"
#include <xn/dock.hpp>
#include <windows.h>

namespace editor {
class Perspective final : public ToolContext {
public:
    Perspective(WorldDocument& world, const std::filesystem::path& bin);
    ~Perspective();
    xn::dock::NativePanel panel();
    void changed(const std::string& id);
    bool cancel();
    void setGrid(float step);
    DocumentEdits& document() override { return world_; }
    std::string newObjectId() const override { return mapfile::guid(); }
    float gridStep() const override { return grid_; }
    void select(const std::string& id, int face = -1) override;
    std::function<void(const std::string&,int)> selected;
    std::exception_ptr failure;
    WickedViewport scene;
    HWND window = nullptr;
    int frames = 0;
private:
    WorldDocument& world_;
    struct Unload { void operator()(HMODULE module) const { FreeLibrary(module); } };
    std::unique_ptr<std::remove_pointer_t<HMODULE>,Unload> plugin_;
    const ViewportToolApi* api_;
    ViewportTool* tool_ = nullptr;
    std::set<std::string> pending_;
    float grid_ = .5f;
    bool dragging_ = false, looking_ = false, initialized_ = false;
    PixelPoint last_;
    std::optional<ToolPointer> pointer(PixelPoint at,bool test);
    LRESULT input(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp);
    static LRESULT CALLBACK dispatch(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR context);
};
}
