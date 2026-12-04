#pragma once
#include "wiRenderer.h"
#include <windows.h>
#include <cstdio>

namespace room {
struct WindowCheck { HWND terminal; bool found; };
inline BOOL CALLBACK findProcessWindow(HWND window, LPARAM result) {
    auto& check = *reinterpret_cast<WindowCheck*>(result);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId() && window != check.terminal) {
        check.found = true;
        char name[128]{};
        GetClassNameA(window, name, sizeof(name));
        std::fprintf(stderr, "Headless check found a top-level window of class %s\n", name);
    }
    return TRUE;
}
inline bool headless(bool allowTerminal = false) {
    WindowCheck check{allowTerminal ? GetConsoleWindow() : nullptr, false};
    return EnumWindows(findProcessWindow, reinterpret_cast<LPARAM>(&check)) && !check.found &&
           wi::graphics::GetDevice() == nullptr && !GetModuleHandleW(L"d3d12.dll") &&
           !GetModuleHandleW(L"vulkan-1.dll");
}
} // namespace room
