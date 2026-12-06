#include "workspace.h"
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include "ui_text.h"
#include <iostream>

namespace fs = std::filesystem;

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    auto wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return 2;
    std::vector<std::wstring> args(wide + 1, wide + count);
    LocalFree(wide);
    editor::CheckMode mode = editor::CheckMode::none;
    if (args.size() == 3 && args[0] == L"--check-document") mode = editor::CheckMode::document;
    if (args.size() == 3 && args[0] == L"--check-commands") mode = editor::CheckMode::commands;
    if (args.size() == 3 && args[0] == L"--check-discard") mode = editor::CheckMode::discard;
    const bool check = mode != editor::CheckMode::none;
    try {
        std::wstring executable(32768,L'\0');
        const auto size = GetModuleFileNameW(nullptr,executable.data(),DWORD(executable.size()));
        if (!size || size >= executable.size()) throw std::runtime_error("Cannot locate editor executable");
        executable.resize(size);
        const auto bin = fs::path(executable).parent_path();
        fs::path world = bin / "maps/BrushRoom/BrushRoom.ltmap", script;
        PWSTR config = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&config))) throw std::runtime_error("Cannot locate user configuration");
        fs::path state = fs::path(config)/L"LTech27"/L"XnWorldEditor";
        CoTaskMemFree(config);
        if (check) {
            state = fs::path(args[2]) / fs::u8path(mapfile::guid());
            fs::create_directories(state);
            world = state / "room.ltmap";
            fs::copy_file(args[1], world);
            fs::copy(fs::path(args[1]).parent_path() / "submaps", state / "submaps", fs::copy_options::recursive);
        } else if (!args.empty()) {
            if ((args.size() != 2 && args.size() != 4) || args[0] != L"--world") return 2;
            world = args[1];
            if (args.size() == 4) {
                if (args[2] != L"--script") return 2;
                script = args[3];
            }
        }
        fs::create_directories(state);
        editor::Workspace workspace(bin);
        return workspace.run(world, script, state / "layout.xndock", mode);
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        if (!check) MessageBoxW(nullptr, editor::wide(e.what()).c_str(),
                                L"LTech27 World Editor", MB_OK | MB_ICONERROR);
        return 1;
    }
}
