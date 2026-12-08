#pragma once
#include "dock.hpp"
#include "surface_point.h"
#include <xn/ui.hpp>
#include <windows.h>
#include <algorithm>

namespace studio {
struct SurfaceQuery {
    POINT screen;
    SurfacePoint hit;
    inline static thread_local SurfaceQuery* current=nullptr;
    static UINT message(){static const auto id=RegisterWindowMessageW(L"LTech27.Studio.SurfaceAt.v1");return id;}
    static SurfacePoint at(int x,int y) {
        SurfaceQuery q{{x,y},{}};
        HWND target=WindowFromPoint(q.screen);
        if (target && GetWindowThreadProcessId(target,nullptr)==GetCurrentThreadId()) {
            current=&q;
            SendMessageW(GetAncestor(target,GA_ROOT),message(),0,0);
            current=nullptr;
        }
        return q.hit;
    }
};
// Native menu popups use position-based notifications, separate from XnDock's View command IDs.
struct WorkspaceMenus {
    inline static thread_local WorkspaceMenus* current=nullptr;
    virtual bool prepend(HMENU bar)=0;
    virtual void update(HMENU popup)=0;
    virtual bool invoke(HMENU popup,UINT position)=0;
protected:
    ~WorkspaceMenus()=default;
};
// Optional fixed chrome for the primary XnWidgets Win32 host on this UI thread.
// The dock tree still owns the entire rectangle below the band.
struct WorkspaceBand {
    inline static thread_local WorkspaceBand* current=nullptr;
    static constexpr int height=46; // logical pixels
    virtual bool arrange(HWND parent,UINT dpi,const xn::ui::Theme& theme)=0;
    virtual bool preTranslate(MSG& message)=0;
protected:
    ~WorkspaceBand()=default;
};

inline xn::Rect dockAreaBelowToolbar(xn::Rect client,int footer,bool primary,bool installed) {
    const int top=primary && installed?std::min(WorkspaceBand::height,client.h):0;
    return {client.x,client.y+top,client.w,std::max(0,client.h-top-footer)};
}
}
