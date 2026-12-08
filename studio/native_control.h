#pragma once
#include <windows.h>

namespace studio {
// Optional Windows adapter for plugins decorating an existing XnWidgets control.
struct NativeControl {
    virtual HWND widgetWindow(int id) const = 0;
    virtual int tileAt(int id,int x,int y) const = 0;
protected:
    ~NativeControl()=default;
};
}
