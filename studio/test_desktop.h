#pragma once
#include <windows.h>
#include <stdexcept>
#include <string>

namespace studio {
class TestDesktop {
    HDESK previous=GetThreadDesktop(GetCurrentThreadId());
    HDESK desktop=nullptr;
public:
    TestDesktop() {
        const auto name=L"LTech-Test-"+std::to_wstring(GetCurrentProcessId());
        desktop=CreateDesktopW(name.c_str(),nullptr,nullptr,0,GENERIC_ALL,nullptr);
        if (!desktop || !SetThreadDesktop(desktop)) {
            if (desktop) CloseDesktop(desktop);
            throw std::runtime_error("Cannot create isolated Windows test desktop");
        }
    }
    ~TestDesktop() {SetThreadDesktop(previous);CloseDesktop(desktop);}
    TestDesktop(const TestDesktop&)=delete;
};
}
