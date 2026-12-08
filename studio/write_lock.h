#pragma once
#include "document.h"
#include <windows.h>

namespace studio {
class WriteLock {
    HANDLE handle;
public:
    explicit WriteLock(fs::path path) {
        path+=L".lock";
        handle=CreateFileW(path.c_str(),GENERIC_WRITE|DELETE,0,nullptr,OPEN_ALWAYS,
                           FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if (handle==INVALID_HANDLE_VALUE) throw std::runtime_error("Another writer is updating "+path.u8string());
    }
    WriteLock(const WriteLock&)=delete;
    ~WriteLock() {CloseHandle(handle);}
};
}
