#include "submap_stream.h"
#include "json.hpp"
#include <chrono>
#include <cmath>
#include <fstream>
#include <future>
#include <optional>
#include <set>
#include <vector>

namespace streaming {
using Json=nlohmann::json;
namespace fs=std::filesystem;
namespace {
Json read(const fs::path& path,const char* format,const World::OpenFile& openFile) {
    auto in=openFile(path);
    if (!in || !*in) throw std::runtime_error("Cannot open "+path.u8string());
    auto data=Json::parse(*in);
    if (data.at("format")!=format || data.at("version")!=1) throw std::runtime_error("Unsupported map format: "+path.u8string());
    return data;
}
fs::path relativeFile(const fs::path& world,const std::string& file,const char* extension) {
    auto path=fs::u8path(file);
    if (path.has_root_path() || path.extension()!=extension) throw std::runtime_error("Invalid asset reference: "+file);
    return (world.parent_path()/path).lexically_normal();
}
struct Segment { std::vector<Object> objects; std::string revision; };
Segment parseSegment(const fs::path& file,const std::string& id,const World::OpenFile& openFile) {
    const auto json=read(file,"ltech.segment",openFile);
    if (json.at("id")!=id || !json.at("records").is_object()) throw std::runtime_error("Invalid submap: "+file.u8string());
    Segment result;
    // Fingerprint canonical JSON so line endings and indentation do not affect peer compatibility.
    uint64_t hash=14695981039346656037ull;
    for (unsigned char c:json.dump()) { hash^=c; hash*=1099511628211ull; }
    result.revision=std::to_string(hash);
    for (auto& [key,record]:json.at("records").items()) {
        const auto type=record.value("type",std::string{});
        if (type!="BoxBrush" && type!="StreamTrigger") continue;
        Object obj{type=="BoxBrush"?Object::Brush:Object::Trigger,key,record.value("name",key),record.value("target",std::string{})};
        if (key.empty() || (obj.kind==Object::Trigger && obj.target.empty())) throw std::runtime_error("Invalid stream object: "+key);
        for (const auto* field:{"min","max"}) {
            const auto& xyz=record.at(field);
            if (!xyz.is_array() || xyz.size()!=3) throw std::runtime_error("Invalid bounds: "+key);
        }
        obj.low=record.at("min").get<std::array<float,3>>();
        obj.high=record.at("max").get<std::array<float,3>>();
        for (int i=0;i<3;++i) if (!std::isfinite(obj.low[i]) || !std::isfinite(obj.high[i]) || obj.low[i]>=obj.high[i])
            throw std::runtime_error("Invalid bounds: "+key);
        result.objects.push_back(std::move(obj));
    }
    return result;
}
}

struct World::Impl {
    struct Part {
        fs::path file;
        bool wanted=false;
        std::string expected;
        std::future<Segment> io;
        std::optional<Segment> data;
        size_t installed=0;
    };
    fs::path script;
    OpenFile openFile;
    std::string id,startup;
    std::map<std::string,Part> parts;
    std::map<std::string,std::string> names;
    Revisions ready;
    std::set<std::string> objects;
    std::string resolve(const std::string& key) const {
        if(parts.count(key)) return key;
        auto it=names.find(key);
        return it==names.end()?std::string{}:it->second;
    }
};
World::World(const fs::path& manifest, OpenFile openFile) : impl(std::make_unique<Impl>()) {
    if (!openFile) openFile=[](const fs::path& path){return std::make_unique<std::ifstream>(path,std::ios::binary);};
    impl->openFile=std::move(openFile);
    const auto json=read(manifest,"ltech.world",impl->openFile);
    if (json.at("baseScene")!="test-room.wiscene") throw std::runtime_error("Unsupported runtime base scene");
    impl->id=json.at("id"); impl->startup=json.at("startup");
    if (json.contains("script")) impl->script=relativeFile(manifest,json.at("script"),".das");
    for (auto& ref:json.at("segments")) {
        const auto guid=ref.at("id").get<std::string>(), name=ref.at("name").get<std::string>();
        if (guid.empty() || name.empty() || !impl->names.emplace(name,guid).second || impl->parts.count(guid))
            throw std::runtime_error("Duplicate or empty submap reference: "+name);
        impl->parts[guid].file=relativeFile(manifest,ref.at("file"),".ltsegment");
    }
    if (!impl->parts.count(impl->startup)) throw std::runtime_error("Missing runtime startup submap");
}
World::~World()=default;
const std::string& World::id() const { return impl->id; }
const std::string& World::startup() const { return impl->startup; }
const fs::path& World::scriptFile() const { return impl->script; }
const Revisions& World::ready() const { return impl->ready; }
int World::state(const std::string& key) const {
    auto id=impl->resolve(key);
    if (id.empty()) return -1;
    const auto& part=impl->parts.at(id);
    if (!part.wanted) return part.installed ? 3 : 0;
    return impl->ready.count(id) ? 2 : 1;
}
bool World::request(const std::string& key,bool wanted) {
    auto id=impl->resolve(key);
    if (id.empty()) return false;
    impl->parts.at(id).wanted=wanted;
    if (!wanted) impl->ready.erase(id);
    return true;
}
void World::follow(const Revisions& authoritative) {
    for (const auto& entry:authoritative) if (!impl->parts.count(entry.first))
        throw std::runtime_error("Server requires unknown submap "+entry.first);
    for (auto& [id,p]:impl->parts) {
        auto it=authoritative.find(id);
        request(id,it!=authoritative.end());
        p.expected=it==authoritative.end()?std::string{}:it->second;
    }
}
void World::tick(const std::function<void(const Object&)>& add,const std::function<void(const Object&)>& remove) {
    using namespace std::chrono;
    const auto deadline=steady_clock::now()+microseconds(2500);
    unsigned budget=32, workers=0;
    for (const auto& entry:impl->parts) if (entry.second.io.valid()) ++workers;
    for (auto& [id,p]:impl->parts) {
        if (p.wanted && !p.data && !p.io.valid() && workers<2) {
            p.io=std::async(std::launch::async,parseSegment,p.file,id,impl->openFile);
            ++workers;
        }
        if (p.io.valid() && p.io.wait_for(milliseconds(0))==std::future_status::ready) {
            p.data=p.io.get(); --workers;
        }
        if (!p.data) continue;
        if (p.wanted && !p.expected.empty() && p.data->revision!=p.expected)
            throw std::runtime_error("Client and server submap contents differ: "+id);
        const auto& records=p.data->objects;
        while (budget && steady_clock::now()<deadline) {
            if (p.wanted && p.installed<records.size()) {
                const auto& obj=records[p.installed];
                if (!impl->objects.insert(obj.guid).second) throw std::runtime_error("Duplicate streamed object "+obj.guid);
                add(obj); ++p.installed;
            } else if (!p.wanted && p.installed) {
                const auto& obj=records[--p.installed];
                remove(obj); impl->objects.erase(obj.guid);
            } else break;
            --budget;
        }
        if (p.wanted && p.installed==records.size()) impl->ready[id]=p.data->revision;
        if (!p.wanted && !p.installed) p.data.reset();
    }
}
}
