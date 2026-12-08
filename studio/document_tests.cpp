#include "document.h"
#include <iostream>
#include <windows.h>

namespace {
using namespace studio;
void require(bool ok,const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Fn> void rejected(Fn fn) {
    try { fn(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error("Expected operation to be rejected");
}
void check(const fs::path& dir) {
    const auto project=createProject(dir/L"Игра/Coop.ltproject");
    const auto other=createProject(dir/L"Second/Game.ltproject");
    require(openProject(project)==project && openProject(other)==other,"Open project");
    rejected([&]{createProject(project);});
    const auto file=project.parent_path()/L"Content/Maps/Двор.ltmap";
    auto map=createMap(project,file);
    auto& main=map.levels.at(0);
    require(map.manifest.at("startup")==main.id && main.records.empty() && !map.dirty(),"Initial map");
    const auto sublevel=file.parent_path()/fs::u8path(map.manifest["segments"][0]["file"].get<std::string>());
    auto records=Json::parse(readFile(sublevel));
    records["records"]["lamp-1"]={{"name","Lamp"},{"type","PointLight"},{"extra",4}};
    writeFile(sublevel,records.dump(),true);
    auto source=map.manifest;
    source["outdoorLighting"]={{"custom",73}};
    writeFile(file,source.dump(),true);
    map=openMap(project,file);
    const auto segmentBytes=readFile(sublevel);
    auto stale=openMap(project,file);
    map.setName("");
    rejected([&]{map.save();});
    require(readFile(file)==source.dump(),"Invalid name overwrote document");
    map.setName(file.stem().u8string());
    require(!map.dirty(),"Reverting name did not clear dirty state");
    map.setName("Evening");
    require(map.dirty(),"Dirty before save");
    map.save();
    require(!map.dirty() && openMap(project,file).name()=="Evening","Save and reopen");
    source["name"]="Evening";
    require(Json::parse(readFile(file))==source && readFile(sublevel)==segmentBytes,"Lossless save");
    stale.setName("Other");
    rejected([&]{stale.save();});
    require(stale.dirty() && openMap(project,file).name()=="Evening","External edit conflict");
    rejected([&]{createMap(project,file);});
    require(std::distance(fs::directory_iterator(sublevel.parent_path()),{})==1,"Duplicate map leaked a segment");
    rejected([&]{openMap(other,file);});
    auto edit=openMap(project,file);
    auto conflict=openMap(project,file);
    const auto prefab=newId();
    const auto instance=edit.placePrefab(prefab,"Crate",{3,0,-2});
    edit.save();
    auto committed=readFile(sublevel);
    conflict.placePrefab(prefab,"Other",{5,0,9});
    conflict.setName("Conflicting edit");
    rejected([&]{conflict.save();});
    require(readFile(sublevel)==committed && openMap(project,file).name()=="Evening" && conflict.dirty(),
        "Conflict in a dirty sublevel preserves both the published records and manifest");
    require(openMap(project,file).levels[0].records.at(instance).at("assetId")==prefab,"Existing prefab link survives concurrent edit");
    rejected([&]{createMap(project,dir/L"outside.ltmap");});
    require(!fs::exists(dir/L"outside.ltmap"),"Map escaped project");
    source["segments"][0]["file"]="../outside.ltsegment";
    writeFile(file,source.dump(),true);
    rejected([&]{openMap(project,file);});
}
}

int wmain(int argc,wchar_t** argv) {
    try {
        if (argc==2) {
            const auto project=createProject(fs::path(argv[1])/L"Test.ltproject");
            createMap(project,project.parent_path()/L"Content/Maps/Test.ltmap");
            return 0;
        }
        const auto dir=fs::temp_directory_path()/(L"LTechStudio-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        if (!fs::create_directory(dir)) throw std::runtime_error("Cannot create isolated test directory");
        try { check(dir); }
        catch (...) { std::cerr<<"Test files: "<<dir<<"\n"; throw; }
        fs::remove_all(dir);
        std::cout<<"Project and map checks passed\n";
        return 0;
    } catch (const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
}
