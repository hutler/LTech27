#include "perspective.h"
#include "../box_record.h"
#include <commctrl.h>
#include <windowsx.h>
#include <stdexcept>

namespace editor {
Perspective::Perspective(WorldDocument& world, const std::filesystem::path& bin)
    : scene(bin/"maps/test-room.wiscene"), world_(world),
      plugin_(LoadLibraryExW((bin/L"editor-plugins/ltech_brush_tool.dll").c_str(),nullptr,
                             LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS)) {
    if (!plugin_) throw std::runtime_error("Cannot load Brush Tool DLL (Win32 "+std::to_string(GetLastError())+")");
    auto factory = reinterpret_cast<GetViewportToolApi>(GetProcAddress(plugin_.get(),"ltechGetViewportTool"));
    api_ = factory ? factory(viewportToolVersion) : nullptr;
    if (!api_ || api_->version != viewportToolVersion || !api_->create || !api_->destroy)
        throw std::runtime_error("Incompatible Brush Tool plugin ABI");
    scene.showGrid(grid_);
    tool_ = api_->create();
    if (!tool_) throw std::runtime_error("Brush Tool creation failed");
}
Perspective::~Perspective() {
    cancel();
    api_->destroy(tool_);
}
xn::dock::NativePanel Perspective::panel() {
    xn::dock::NativePanel result;
    result.onCreate = [this](const auto& state) {
        window = static_cast<HWND>(state.handle.view);
        if (!SetWindowSubclass(window,dispatch,1,reinterpret_cast<DWORD_PTR>(this)))
            failure = std::make_exception_ptr(std::runtime_error("Could not attach viewport input"));
    };
    result.onChange = [this](const auto& state) { if (!state.visible) cancel(); };
    result.onFrame = [this](const auto& state) {
        if (failure) return;
        try {
            if (!scene.render(state.handle.view)) return;
            if (!initialized_) {
                for (const auto& item : scene.objects()) world_.reserve(item.guid);
                initialized_ = true;
            }
            for (const auto& id : pending_) scene.putBox(id,boxGeometry(world_.record(id)));
            pending_.clear();
            ++frames;
        } catch (...) { failure = std::current_exception(); }
    };
    result.onDestroy = [this](auto) {
        cancel();
        RemoveWindowSubclass(window,dispatch,1);
        scene.detach();
        window = nullptr;
    };
    return result;
}
void Perspective::changed(const std::string& id) { pending_.insert(id); }
bool Perspective::cancel() {
    const bool editing = dragging_;
    const bool captured = dragging_ || looking_;
    if (dragging_) tool_->cancel(*this);
    dragging_ = looking_ = false;
    if (captured && window && GetCapture() == window) ReleaseCapture();
    return editing;
}
void Perspective::setGrid(float step) { cancel(); grid_ = step; scene.showGrid(step); }
void Perspective::select(const std::string& id,int face) {
    scene.highlight(id,face);
    if (selected) selected(id,face);
}
std::optional<ToolPointer> Perspective::pointer(PixelPoint at,bool test) {
    RECT rect{};
    if (!GetClientRect(window,&rect) || !rect.right || !rect.bottom) return {};
    const auto r = scene.ray(float(at.x/rect.right),float(at.y/rect.bottom),test);
    if (!r.ready) return {};
    const auto vec = [](auto a){ return ToolVector{a[0],a[1],a[2]}; };
    const double scale = GetDpiForWindow(window)/96.;
    return ToolPointer{{at.x/scale,at.y/scale},vec(r.origin),vec(r.direction),vec(r.position),vec(r.normal),r.object,r.hit};
}
LRESULT CALLBACK Perspective::dispatch(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR ctx) {
    auto& view = *reinterpret_cast<Perspective*>(ctx);
    try { return view.input(hwnd,msg,wp,lp); }
    catch (...) { view.failure = std::current_exception(); return 0; }
}
LRESULT Perspective::input(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    const PixelPoint at{double(GET_X_LPARAM(lp)),double(GET_Y_LPARAM(lp))};
    switch (msg) {
    case WM_LBUTTONDOWN:
        SetFocus(hwnd);
        if (auto p = pointer(at,true)) {
            const auto owner = world_.owner(p->hitId);
            if (!owner.empty() && owner != world_.active()) select(p->hitId);
            else if (world_.phase(world_.active()) == WorldDocument::Ready && tool_->press(*this,*p)) {
                dragging_ = true;
                SetCapture(hwnd);
            }
        }
        return 0;
    case WM_RBUTTONDOWN:
        cancel(); SetFocus(hwnd); looking_ = true; last_ = at; SetCapture(hwnd); return 0;
    case WM_MOUSEMOVE:
        if (dragging_) { if (auto p = pointer(at,false)) tool_->move(*this,*p); }
        else if (looking_) {
            const auto scale = 96./GetDpiForWindow(hwnd);
            scene.turn(float((at.x-last_.x)*scale)*.004f,-float((at.y-last_.y)*scale)*.004f);
        }
        last_ = at;
        return 0;
    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            if (auto p = pointer(at,false)) tool_->release(*this,*p); else tool_->cancel(*this);
            if (GetCapture() == hwnd) ReleaseCapture();
        }
        return 0;
    case WM_RBUTTONUP: if (looking_) cancel(); return 0;
    case WM_KILLFOCUS: case WM_CANCELMODE: case WM_CAPTURECHANGED: cancel(); break;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { cancel(); return 0; }
        if (GetKeyState(VK_CONTROL) < 0 || dragging_) break;
        switch (wp) {
        case 'W': scene.move(0,.25f); return 0;
        case 'S': scene.move(0,-.25f); return 0;
        case 'A': scene.move(-.25f,0); return 0;
        case 'D': scene.move(.25f,0); return 0;
        }
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
}
