#include "workspace_band.h"
#include "embedded_win32.hpp"
#include "layout.h"
#include "test_desktop.h"
#include <xn/dock.hpp>
#include <iostream>

namespace {
void check(bool ok,const char* message){if (!ok) throw std::runtime_error(message);}
int run() {
    using namespace studio;
    namespace dock=xn::dock;
    dock::Workspace ws(L"Studio headless surface test");
    dock::NativePanel native;
    check(ws.addPanel({viewport,L"Perspective",std::move(native)}),"Register native viewport");
    xn::ui::Form form;
    form.content=xn::ui::label(L"Content");
    check(ws.addPanel({contentPanel,L"Content",form}),"Register form");
    std::exception_ptr failure;
    dock::WorkspaceEvents events;
    events.onOpened=[&]{
        try {
            const auto view=dynamic_cast<xn::ui::win32::EmbeddedForm*>(ws.form(contentPanel));
            check(view!=nullptr,"Mounted native form");
            auto window=GetAncestor(view->window(),GA_ROOT);
            RECT r{};check(GetClientRect(window,&r),"Host client rect");
            POINT center{r.right/2,r.bottom/2};
            ClientToScreen(window,&center);
            auto p=SurfaceQuery::at(center.x,center.y);
            check(p.panel==viewport && p.x>=0 && p.x<p.width && p.y>=0 && p.y<p.height,"Actual dock body under the pointer");
            int scale=GetDpiForWindow(window);
            auto offset=SurfaceQuery::at(center.x+MulDiv(32,scale,96),center.y);
            check(offset.panel==viewport && offset.x-p.x==32 && offset.y==p.y,"Screen to logical viewport coordinates");
            POINT tab{r.right/2,4};ClientToScreen(window,&tab);
            check(!SurfaceQuery::at(tab.x,tab.y).panel,"Panel header excludes asset drops");
            check(ws.setPanelVisible(viewport,false),"Hide viewport");
            check(!SurfaceQuery::at(center.x,center.y).panel,"Covered or hidden viewport excludes asset drops");
        } catch (...) {failure=std::current_exception();}
        ws.requestClose();
    };
    const auto code=ws.run({{viewport,contentPanel}},events);
    if (failure) std::rethrow_exception(failure);
    return code;
}
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    try {studio::TestDesktop desktop;return run();}
    catch (const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
