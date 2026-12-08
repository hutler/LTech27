#include "wiArchive.h"
#include "wiScene.h"
#include "wiJobSystem.h"
#include "LUA/lua.hpp"
#include <filesystem>
#include <iostream>
#include <fstream>

namespace fs=std::filesystem;

int wmain(int argc,wchar_t** argv) {
    if (argc!=3) return 2;
    const bool generate=std::wstring(argv[1])==L"--generate";
    if (!generate && std::wstring(argv[1])!=L"--check") return 2;
    const fs::path folder=argv[2];
    wi::jobsystem::Initialize(2);
    for (const bool prefab:{false,true}) {
        const auto path=(folder/(prefab?"Prefab.wiscene":"Empty.wiscene")).u8string();
        if (generate) {
            fs::create_directories(folder);
            wi::scene::Scene source;
            if (prefab) source.Entity_CreateTransform("Prefab Root");
            wi::Archive output;
            source.Serialize(output);
            if (!output.SaveFile(path)) return 1;
        }
        wi::Archive input(path,true,false);
        if (!input.IsOpen()) return 1;
        wi::scene::Scene loaded;
        loaded.Serialize(input);
        if (loaded.transforms.GetCount()!=(prefab?1:0)) return 1;
        if (prefab) {
            if (loaded.Entity_FindByName("Prefab Root")==wi::ecs::INVALID_ENTITY) return 1;
            wi::scene::Scene world;
            const auto first=world.Instantiate(loaded,true);
            const auto second=world.Instantiate(loaded,true);
            if (first==second || !world.transforms.Contains(first) || !world.transforms.Contains(second) ||
                world.hierarchy.GetCount()!=2) return 1;
        }
    }
    if (!generate) {
        std::ifstream script(folder/L"Behaviour.lua",std::ios::binary);
        if (!script) return 1;
        const std::string source(std::istreambuf_iterator<char>{script},{});
        auto* lua=luaL_newstate();
        if (!lua) return 1;
        const int status=luaL_loadbuffer(lua,source.data(),source.size(),"Behaviour.lua") || lua_pcall(lua,0,0,0);
        lua_close(lua);
        if (status) return 1;
    }
    std::cout<<"Wicked read both templates and instantiated the prefab twice.\n";
}
