#include "map_store.h"
#include <algorithm>
#include <cctype>
#include <fstream>
#include <memory>
#include <stdexcept>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <bcrypt.h>

namespace fs = std::filesystem;
namespace mapfile {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::runtime_error(msg); }
std::string member(const Json& row,const char* key) {
    auto it=row.find(key);
    return it!=row.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
bool validGuid(const std::string& id) {
    auto text = fs::u8path(id).wstring();
    if (text.size()==36) text=L"{"+text+L"}";
    GUID value{};
    return text.size()==38 && SUCCEEDED(CLSIDFromString(text.c_str(),&value)) && !IsEqualGUID(value,GUID_NULL);
}
Json parse(const std::string& bytes,const std::string& format,const std::string& path) {
    auto obj=Json::parse(bytes,nullptr,false);
    if (!obj.is_object() || member(obj,"format")!=format || !obj.contains("version") ||
        obj.at("version")!=1 || !validGuid(member(obj,"id"))) fail("Invalid or unsupported "+format+" file: "+path);
    return obj;
}
struct WriterLock {
    HANDLE handle;
    explicit WriterLock(const fs::path& path) {
        fs::create_directories(path.parent_path());
        auto file=path;
        file+=L".lock";
        handle=CreateFileW(file.c_str(),DELETE,0,nullptr,CREATE_NEW,FILE_FLAG_DELETE_ON_CLOSE,nullptr);
        if (handle==INVALID_HANDLE_VALUE) fail("Cannot lock "+path.u8string()+" for saving. Retry shortly.");
    }
    ~WriterLock() { CloseHandle(handle); }
};
class StagedFile {
public:
    StagedFile(const fs::path& dest,const std::string& bytes) : temp_(dest) {
        temp_+=fs::u8path("."+guid()+".tmp");
        std::ofstream out(temp_,std::ios::binary|std::ios::trunc);
        out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) { cleanup(); fail("Cannot stage "+dest.u8string()); }
    }
    ~StagedFile() { cleanup(); }
    bool commit(const fs::path& dest) {
        if (!MoveFileExW(temp_.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
        temp_.clear();
        return true;
    }
private:
    fs::path temp_;
    void cleanup() const { if (!temp_.empty()) { std::error_code ec; fs::remove(temp_,ec); } }
};
}
std::string readBytes(const std::string& path) {
    std::ifstream in(fs::u8path(path),std::ios::binary|std::ios::ate);
    const auto size=in.tellg();
    if (size<0) fail("Cannot read "+path);
    std::string bytes(static_cast<size_t>(size),'\0');
    in.seekg(0);
    if (!in.read(bytes.data(),size)) fail("Incomplete read: "+path);
    return bytes;
}
std::string trim(const std::string& text) {
    auto wide=fs::u8path(text).wstring();
    auto space=[](wchar_t ch) {
        WORD classification{};
        return GetStringTypeW(CT_CTYPE1,&ch,1,&classification) && (classification&C1_SPACE);
    };
    auto first=std::find_if_not(wide.begin(),wide.end(),space);
    if (first==wide.end()) return {};
    auto last=std::find_if_not(wide.rbegin(),wide.rend(),space).base();
    return fs::path(std::wstring(first,last)).u8string();
}
bool samePath(const std::string& a,const std::string& b) {
    const auto left=fs::absolute(fs::u8path(a)).lexically_normal().make_preferred();
    const auto right=fs::absolute(fs::u8path(b)).lexically_normal().make_preferred();
    return CompareStringOrdinal(left.c_str(),-1,right.c_str(),-1,TRUE)==CSTR_EQUAL;
}
std::string guid() {
    GUID value{};
    if (FAILED(CoCreateGuid(&value))) fail("Cannot generate GUID");
    wchar_t buffer[39]{};
    StringFromGUID2(value,buffer,39);
    std::string id(buffer+1,buffer+37);
    std::transform(id.begin(),id.end(),id.begin(),[](unsigned char c){ return char(std::tolower(c)); });
    return id;
}
std::string digest(const std::string& bytes) {
    BCRYPT_ALG_HANDLE alg{};
    if (BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0) fail("Cannot initialize SHA-256");
    std::string result(32,'\0');
    const bool ok=bytes.size()<=MAXDWORD && BCryptHash(alg,nullptr,0,(PUCHAR)bytes.data(),ULONG(bytes.size()),
                                                     (PUCHAR)result.data(),ULONG(result.size()))>=0;
    BCryptCloseAlgorithmProvider(alg,0);
    if (!ok) fail("Cannot digest map file");
    return result;
}
std::string resolve(const std::string& worldFile,const std::string& relative) {
    auto path=fs::u8path(relative);
    if (path.has_root_path() || _wcsicmp(path.extension().c_str(),L".ltsegment")!=0)
        fail("Expected a relative .ltsegment path: "+relative);
    return (fs::absolute(fs::u8path(worldFile)).parent_path()/path).lexically_normal().generic_u8string();
}
World readWorld(const std::string& path) {
    auto bytes=readBytes(path);
    auto obj=parse(bytes,"ltech.world",path);
    if (member(obj,"baseScene")!="test-room.wiscene" || !obj.contains("segments") || !obj.at("segments").is_array())
        fail("Invalid base scene or segments in "+path);
    World result{member(obj,"id"),member(obj,"startup"),{},digest(bytes),member(obj,"script")};
    std::set<std::string> ids,names;
    std::vector<std::string> paths;
    for (const auto& row:obj.at("segments")) {
        Reference ref{member(row,"id"),member(row,"name"),member(row,"file")};
        auto full=resolve(path,ref.file);
        if (!validGuid(ref.id) || trim(ref.name).empty() || !ids.insert(ref.id).second ||
            !names.insert(ref.name).second || std::any_of(paths.begin(),paths.end(),[&](const auto& p){return samePath(p,full);}))
            fail("Invalid or duplicate submap reference in "+path);
        paths.push_back(full);
        result.segments.push_back(std::move(ref));
    }
    if (!ids.count(result.startup)) fail("Missing startup submap in "+path);
    return result;
}
Segment readSegment(const std::string& path) {
    auto bytes=readBytes(path);
    auto obj=parse(bytes,"ltech.segment",path);
    if (!obj.contains("records") || !obj.at("records").is_object() || trim(member(obj,"name")).empty())
        fail("Invalid submap in "+path);
    Segment result{member(obj,"id"),member(obj,"name"),{},digest(bytes)};
    for (auto& [key,value]:obj.at("records").items()) {
        if (key.empty() || !value.is_object()) fail("Invalid plugin record in "+path);
        result.records.emplace(key,std::move(value));
    }
    return result;
}
std::string encodeWorld(const World& world) {
    auto refs=Json::array();
    for (const auto& r:world.segments) refs.push_back({{"id",r.id},{"name",r.name},{"file",r.file}});
    Json data{{"format","ltech.world"},{"version",1},{"id",world.id},{"baseScene","test-room.wiscene"},
              {"startup",world.startup},{"segments",std::move(refs)}};
    if (!world.script.empty()) data["script"]=world.script;
    return data.dump(4)+"\n";
}
std::string encodeSegment(const std::string& id,const std::string& name,const Records& records) {
    return Json{{"format","ltech.segment"},{"version",1},{"id",id},{"name",name},{"records",records}}.dump(4)+"\n";
}
void publish(const std::vector<Write>& writes) {
    std::vector<std::unique_ptr<WriterLock>> locks;
    std::set<fs::path> paths;
    for (auto& w:writes) paths.insert(fs::absolute(fs::u8path(w.path)).lexically_normal());
    for (auto& path:paths) locks.push_back(std::make_unique<WriterLock>(path));
    struct Staged { fs::path dest; std::unique_ptr<StagedFile> next,previous; };
    std::vector<Staged> staged;
    for (const auto& w:writes) {
        auto path=fs::u8path(w.path);
        bool existed=fs::exists(path);
        auto original=existed ? readBytes(w.path) : std::string{};
        if (existed && original==w.bytes) continue;
        if ((existed ? digest(original) : std::string{})!=w.expected)
            fail("Save conflict: "+w.path+" changed on disk. Your local edits are still open.");
        staged.push_back({path,std::make_unique<StagedFile>(path,w.bytes),
                          writes.size()>1 && existed ? std::make_unique<StagedFile>(path,original) : nullptr});
    }
    for (size_t i=0;i<staged.size();++i) {
        if (staged[i].next->commit(staged[i].dest)) continue;
        auto reason="Cannot replace "+staged[i].dest.u8string()+" (Win32 "+std::to_string(GetLastError())+")";
        while (i) {
            auto& peer=staged[--i];
            bool restored=peer.previous ? peer.previous->commit(peer.dest) : DeleteFileW(peer.dest.c_str())!=FALSE;
            if (!restored) reason+="\nCould not restore "+peer.dest.u8string();
        }
        fail(reason);
    }
}
}
