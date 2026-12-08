#pragma once
#include "../document.h"
#include <windows.h>
namespace studio {
inline void runWickedWorker(const wchar_t* mode,const fs::path& input,const fs::path& output) {
    std::wstring exe(32768,L'\0');
    auto n=GetModuleFileNameW(nullptr,exe.data(),DWORD(exe.size()));
    if (!n || n>=exe.size()) throw std::runtime_error("Cannot locate Studio's Wicked importer");
    exe.resize(n);
    auto worker=fs::path(exe).parent_path()/L"tools/studio_wicked_import.exe";
    auto command=L"\""+worker.wstring()+L"\" "+mode+L" \""+input.wstring()+L"\" \""+output.wstring()+L"\"";
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(worker.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,
                        output.parent_path().c_str(),&start,&process))
        throw std::system_error(GetLastError(),std::system_category(),"Starting Wicked importer");
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess,INFINITE);
    DWORD code=1;GetExitCodeProcess(process.hProcess,&code);CloseHandle(process.hProcess);
    if (code || !fs::is_regular_file(output)) {
        auto detail=output.parent_path()/L"import-error.txt";
        throw std::runtime_error(fs::is_regular_file(detail)?readFile(detail):"Wicked could not convert "+input.u8string());
    }
}
}
