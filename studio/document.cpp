#include "document.h"
#include "write_lock.h"
#include <windows.h>
#include <objbase.h>
#include <algorithm>
#include <fstream>
#include <set>

namespace studio {
bool validAssetId(std::string_view id) {
    if (id.size()!=36) return false;
    for (size_t i=0;i<id.size();++i) {
        const bool dash=i==8 || i==13 || i==18 || i==23;
        if (dash?id[i]!='-':std::string_view("0123456789abcdef").find(id[i])==std::string_view::npos) return false;
    }
    return true;
}
std::string newId() {
    GUID value{};
    wchar_t text[39]{};
    if (FAILED(CoCreateGuid(&value)) || !StringFromGUID2(value,text,39))
        throw std::runtime_error("Could not allocate a GUID");
    const std::wstring id(text+1,36);
    std::string result(id.begin(),id.end());
    std::transform(result.begin(),result.end(),result.begin(),[](char c){ return c>='A'&&c<='F'?char(c+32):c; });
    return result;
}
namespace {
void checkFormat(const Json& data,const char* format) {
    if (data.at("format")!=format || data.at("version")!=1)
        throw std::runtime_error("Unsupported document format or version");
}
fs::path checkedFile(const fs::path& file,const wchar_t* extension) {
    if (_wcsicmp(file.extension().c_str(),extension)!=0 || file.stem().empty())
        throw std::runtime_error("Unexpected file extension");
    return fs::weakly_canonical(fs::absolute(file));
}
bool inside(const fs::path& file,const fs::path& root) {
    const auto relative=fs::relative(file,root);
    return !relative.empty() && !relative.has_root_path() && *relative.begin()!=L".." && relative!=L".";
}
fs::path mapPath(const fs::path& project,const fs::path& file) {
    const auto result=checkedFile(file,L".ltmap");
    if (!inside(result,project.parent_path()/L"Content"))
        throw std::runtime_error("Choose a map inside the project's Content folder");
    return result;
}
}

std::string readFile(const fs::path& file) {
    std::ifstream input(file,std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open "+file.u8string());
    return {std::istreambuf_iterator<char>(input),{}};
}

void writeFile(const fs::path& file,const std::string& bytes,bool replace) {
    fs::create_directories(file.parent_path());
    const auto tmp=file.parent_path()/fs::u8path(newId()+".tmp");
    try {
        std::ofstream output;
        output.exceptions(std::ios::failbit|std::ios::badbit);
        output.open(tmp,std::ios::binary);
        output.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_WRITE_THROUGH|(replace?MOVEFILE_REPLACE_EXISTING:0)))
            throw std::system_error(GetLastError(),std::system_category(),"Cannot save "+file.u8string());
    } catch (...) {
        std::error_code ec;
        fs::remove(tmp,ec);
        throw;
    }
}

fs::path createProject(const fs::path& file) {
    const auto dest=checkedFile(file,L".ltproject");
    fs::create_directories(dest.parent_path());
    const WriteLock lock(dest.parent_path()/L".studio-project");
    for (const auto& entry:fs::directory_iterator(dest.parent_path()))
        if (_wcsicmp(entry.path().extension().c_str(),L".ltproject")==0)
            throw std::runtime_error("This folder already contains a project");
    fs::create_directories(dest.parent_path()/L"Content/Maps");
    Json data={{"format","ltech.project"},{"version",1},{"id",newId()}};
    writeFile(dest,data.dump(2)+"\n",false);
    return dest;
}
fs::path openProject(const fs::path& file) {
    const auto dest=checkedFile(file,L".ltproject");
    const auto data=Json::parse(readFile(dest));
    checkFormat(data,"ltech.project");
    if (data.at("id").get<std::string>().empty() || !fs::is_directory(dest.parent_path()/L"Content"))
        throw std::runtime_error("Incomplete project");
    return dest;
}
Map readMap(const fs::path& path) {
    Map map;
    map.file=path;
    map.original=readFile(path);
    map.manifest=Json::parse(map.original);
    map.saved=map.manifest;
    checkFormat(map.manifest,"ltech.world");
    if (map.manifest.at("id").get<std::string>().empty() || !map.manifest.at("segments").is_array())
        throw std::runtime_error("Invalid map");
    std::set<std::string> ids,names;
    for (const auto& ref:map.manifest.at("segments")) {
        const auto relative=fs::u8path(ref.at("file").get<std::string>());
        const auto file=checkedFile(path.parent_path()/relative,L".ltsegment");
        if (relative.has_root_path() || !inside(file,path.parent_path()))
            throw std::runtime_error("Invalid sublevel path");
        auto bytes=readFile(file);
        const auto segment=Json::parse(bytes);
        checkFormat(segment,"ltech.segment");
        Level level{ref.at("id"),ref.at("name"),segment.at("records")};
        if (level.id.empty() || level.name.empty() || !ids.insert(level.id).second ||
            !names.insert(level.name).second || segment.at("id")!=level.id || !level.records.is_object())
            throw std::runtime_error("Invalid sublevel");
        level.file=file;
        level.original=std::move(bytes);
        level.savedRecords=level.records;
        map.levels.push_back(std::move(level));
    }
    if (!ids.count(map.manifest.at("startup").get<std::string>())) throw std::runtime_error("Missing startup sublevel");
    map.activeLevel=map.manifest.at("startup").get<std::string>();
    return map;
}
Map openMap(const fs::path& project,const fs::path& file) { return readMap(mapPath(project,file)); }
Map createMap(const fs::path& project,const fs::path& file) {
    const auto dest=mapPath(project,file);
    const auto id=newId();
    const auto relative="Sublevels/"+id+".ltsegment";
    const auto segment=dest.parent_path()/fs::u8path(relative);
    if (!inside(fs::weakly_canonical(segment),dest.parent_path())) throw std::runtime_error("Invalid sublevel folder");
    Json level={{"format","ltech.segment"},{"version",1},{"id",id},{"name","Main"},{"records",Json::object()}};
    Json manifest={{"format","ltech.world"},{"version",1},{"id",newId()},{"baseScene","test-room.wiscene"},
        {"startup",id},{"segments",Json::array({{{"id",id},{"name","Main"},{"file",relative}}})}};
    writeFile(segment,level.dump(2)+"\n",false);
    try { writeFile(dest,manifest.dump(2)+"\n",false); }
    catch (...) {
        std::error_code ec;
        fs::remove(segment,ec);
        throw;
    }
    return readMap(dest);
}
bool Map::dirty() const {
    return manifest!=saved || std::any_of(levels.begin(),levels.end(),[](const Level& l){return l.records!=l.savedRecords;});
}
std::string Map::placePrefab(const std::string& asset,const std::string& label,const std::array<double,3>& position) {
    auto level=std::find_if(levels.begin(),levels.end(),[&](const Level& l){return l.id==activeLevel;});
    if (level==levels.end() || asset.empty()) throw std::runtime_error("Select an active sublevel and a registered prefab");
    const auto id=newId();
    edit(*level,id,nullptr,{{"type","PrefabInstance"},{"name",label},{"assetId",asset},{"position",position}});
    return id;
}
void Map::edit(Level& level,const std::string& id,Json before,Json after) {
    history.resize(cursor);
    history.push_back({level.id,id,std::move(before),after});
    level.records[id]=std::move(after);
    selectedObject=id;
    cursor=history.size();
}
bool Map::movePrefab(const std::string& id,const std::array<double,3>& position) {
    if (!std::all_of(position.begin(),position.end(),[](double v){return std::isfinite(v);})) return false;
    for (auto& level:levels) {
        auto it=level.records.find(id);
        if (it==level.records.end() || it->value("type","")!="PrefabInstance") continue;
        if (it->at("position")==position) return false;
        Json next=*it;
        next["position"]=position;
        edit(level,id,*it,std::move(next));
        return true;
    }
    return false;
}
PrefabTransform PrefabTransform::read(const Json& record) {
    PrefabTransform t;
    t.position=record.at("position").get<Point3>();
    t.rotation=record.value("rotation",t.rotation);
    t.scale=record.value("scale",t.scale);
    return t;
}
bool Map::transformPrefab(const std::string& id,const PrefabTransform& t) {
    auto finite=[](const auto& a){return std::all_of(a.begin(),a.end(),[](double v){return std::isfinite(v);});};
    if (!finite(t.position) || !finite(t.rotation) || !finite(t.scale)) return false;
    for (auto& level:levels) {
        auto it=level.records.find(id);
        if (it==level.records.end() || it->value("type","")!="PrefabInstance") continue;
        const auto old=PrefabTransform::read(*it);
        Json next=*it;
        if (old.position!=t.position) next["position"]=t.position;
        if (old.rotation!=t.rotation) next["rotation"]=t.rotation;
        if (old.scale!=t.scale) next["scale"]=t.scale;
        if (next==*it) return false;
        edit(level,id,*it,std::move(next));
        return true;
    }
    return false;
}
bool Map::replay(bool forward) {
    if (forward?!canRedo():!canUndo()) return false;
    const auto& change=history[forward?cursor:cursor-1];
    for (auto& level:levels) if (level.id==change.level) {
        const auto& value=forward?change.after:change.before;
        if (value.is_null()) level.records.erase(change.id);
        else level.records[change.id]=value;
        selectedObject=value.is_null()?std::string{}:change.id;
        if (forward) ++cursor; else --cursor;
        return true;
    }
    return false;
}
bool Map::undo() {return replay(false);}
bool Map::redo() {return replay(true);}
std::string Map::name() const { return manifest.value("name",file.stem().u8string()); }
void Map::setName(const std::string& value) {
    if (!saved.contains("name") && value==file.stem().u8string()) manifest.erase("name");
    else if (name()!=value) manifest["name"]=value;
}
void Map::save() {
    if (!dirty()) return;
    if (name().find_first_not_of(" \t\r\n")==std::string::npos) throw std::runtime_error("Enter a map name");
    const WriteLock lock(file);
    if (readFile(file)!=original) throw std::runtime_error("Map changed on disk. Reopen it before saving.");
    std::vector<std::unique_ptr<WriteLock>> locks;
    std::vector<std::pair<Level*,std::string>> changes;
    for (auto& level:levels) if (level.records!=level.savedRecords) {
        locks.push_back(std::make_unique<WriteLock>(level.file));
        if (readFile(level.file)!=level.original) throw std::runtime_error("Sublevel changed on disk: "+level.name);
        auto segment=Json::parse(level.original);
        segment["records"]=level.records;
        changes.emplace_back(&level,segment.dump(2)+"\n");
    }
    // Each sublevel is an independent document. Check all conflicts first and
    // advance its baseline only after an atomic write, including on a later retry.
    for (auto& [level,bytes]:changes) {
        writeFile(level->file,bytes,true);
        level->original=std::move(bytes);
        level->savedRecords=level->records;
    }
    if (manifest!=saved) {
        auto bytes=manifest.dump(2)+"\n";
        writeFile(file,bytes,true);
        original=std::move(bytes);
        saved=manifest;
    }
}
}
