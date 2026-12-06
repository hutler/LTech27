#include "workspace.h"
#include "ui_text.h"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <stdexcept>

namespace editor {
namespace {
void expect(bool yes, const char* message) { if (!yes) throw std::runtime_error(message); }

// Get row centers from the public surface painter. This also checks the rows
// really are visible without hardcoding the widget's indentation or row height.
class RowCenters final : public xn::dock::Canvas {
public:
    std::map<std::wstring,int> rows;
    void fill(int,int,int,int,xn::ui::Color) override {}
    void text(int,int y,int,int h,std::wstring_view label,xn::ui::Color) override {
        rows[std::wstring(label)] = y+h/2;
    }
};
}

void Workspace::checkTransferred(const std::string& owner) const {
    for (auto it = transferRecords_.cbegin(); it != transferRecords_.cend(); ++it) {
        const auto record = world_.record(it->first);
        expect(world_.owner(it->first) == owner && record && *record == it->second,
               "Batch transfer changed the owner, GUID or plugin data unexpectedly");
    }
}
void Workspace::checkTreeDrop() {
    const auto main = world_.resolveName("Main"), west = world_.resolveName("West");
    for (auto it = visible_.cbegin(); it != visible_.cend(); ++it) {
        if (it->second.owner == main) transferRecords_.emplace(it->first,*world_.record(it->first));
    }
    expect(transferRecords_.size() == 2, "Expected two objects in Main");
    const auto observer = mapfile::guid();
    auto labelPeer = [&](const char* name) {
        ScopedEdit edit;
        expect(edit.begin(world_,"Edit another plugin record"),"Could not edit peer");
        auto value = world_.record(observer).value_or(Json{{"type","example.marker"}});
        value["name"] = name;
        expect(edit.write(observer,value),"Peer edit refused");
        edit.commit();
        refresh();
    };
    labelPeer("Marker");
    world_.save(world_.path());
    refresh();
    hierarchy_.expand("m/"+main,true);
    auto surface = hierarchy_.surface();
    RowCenters centers;
    surface.paint(centers,500,500,{});
    const auto first = wide(textField(transferRecords_.begin()->second,"name"));
    const auto second = wide(textField(transferRecords_.rbegin()->second,"name"));

    // The test just docked Perspective immediately left of Hierarchy in the same host.
    HWND viewport = perspective_.window, host = GetParent(viewport);
    RECT rect{};
    GetWindowRect(viewport,&rect);
    MapWindowPoints(nullptr,host,reinterpret_cast<POINT*>(&rect),2);
    const double scale = GetDpiForWindow(host)/96.;
    auto mouse = [&](UINT msg,const std::wstring& row) {
        const int x = rect.right + int(std::lround(60*scale));
        const int y = rect.top + int(std::lround(centers.rows.at(row)*scale));
        SendMessageW(host,msg,msg == WM_LBUTTONUP ? 0 : MK_LBUTTON,MAKELPARAM(x,y));
    };
    mouse(WM_LBUTTONDOWN,first);
    mouse(WM_LBUTTONUP,first);
    BYTE original[256]{}, control[256]{};
    expect(GetKeyboardState(original) != 0,"Could not read UI thread keyboard state");
    std::copy(std::begin(original),std::end(original),std::begin(control));
    control[VK_CONTROL] |= 0x80;
    expect(SetKeyboardState(control) != 0,"Could not set UI thread Ctrl modifier");
    mouse(WM_LBUTTONDOWN,second);
    mouse(WM_LBUTTONUP,second);
    SetKeyboardState(original);
    const auto group = hierarchy_.selected();
    expect(group.size() == 2,"Ctrl-click did not select both objects in the mounted hierarchy");
    inspect();
    auto drag = [&](const wchar_t* onto,bool escape) {
        mouse(WM_LBUTTONDOWN,first);
        mouse(WM_MOUSEMOVE,onto);
        if (escape) SendMessageW(host,WM_KEYDOWN,VK_ESCAPE,0);
        mouse(WM_LBUTTONUP,onto);
    };
    drag(L"West",true);
    checkTransferred(main);
    expect(world_.phase(west) == WorldDocument::Unloaded && hierarchy_.selected() == group && !world_.dirty(),
           "Esc queued a load, changed selection or dirtied the document");
    drag(L"Main",false);
    expect(!world_.dirty() && world_.phase(west) == WorldDocument::Unloaded,"Rejected drop changed the document");
    mouse(WM_LBUTTONDOWN,first);
    mouse(WM_MOUSEMOVE,L"West");
    labelPeer("Renamed during drag");
    RowCenters updated;
    surface.paint(updated,500,500,{});
    expect(updated.rows.count(L"Renamed during drag") && hierarchy_.selected() == group && GetCapture() == host,
           "Renaming a peer interrupted the active group drag");
    mouse(WM_LBUTTONUP,L"West");
    expect(world_.phase(west) == WorldDocument::Loading,"Accepted drop did not queue West");
    checkTransferred(main);
}
}
