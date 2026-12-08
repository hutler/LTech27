#include "asset_references.h"
#include "game_script.h"
#include <iostream>

namespace studio {void serveMcp(const fs::path& project);}

namespace {
studio::fs::path project;
vec4f references(das_context* context,das_node*,vec4f* args) {
    const auto id=das_argument_string(args[0]);
    std::string result;
    try {result=studio::savedPrefabReferences(project,id?id:"").dump();}
    catch (const std::exception& e) {result=studio::Json{{"error",e.what()}}.dump();}
    return das_result_string(das_allocate_string_n(context,result.data(),result.size()));
}
void bindStudio(das_module_group* group) {
    constexpr char module[]="ltech_studio",name[]="prefab_references",signature[]="s s";
    auto* mod=das_module_create_n(module,sizeof(module)-1);
    das_module_bind_interop_function_n(mod,group,references,name,sizeof(name)-1,name,sizeof(name)-1,
        SIDEEFFECTS_accessExternal,signature,sizeof(signature)-1);
    das_modulegroup_add_module(group,mod);
}
}
int wmain(int argc,wchar_t** argv) {
    try {
        if (argc==3 && std::wstring_view(argv[1])==L"--mcp") {
            studio::serveMcp(studio::openProject(argv[2]));
        } else if (argc==5 && std::wstring_view(argv[1])==L"--script") {
            project=studio::openProject(argv[2]);
            script::Function<std::string,const char*> run("run");
            script::Module module(argv[3],{&run},"Studio",{},false,bindStudio);
            const auto arg=studio::fs::path(argv[4]).u8string();
            std::cout<<run(arg.c_str())<<'\n';
        } else {
            std::cerr<<"Usage: ltech_studio_tools --mcp PROJECT | --script PROJECT SCRIPT ARG\n";
            return 2;
        }
    } catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
    return 0;
}
