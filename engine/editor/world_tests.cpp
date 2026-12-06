#include "submap_script.h"
#include <cstdio>
#include <fstream>
#include <chrono>
#include <thread>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace fs=std::filesystem;
using namespace std::chrono_literals;
namespace {
using Clock=std::chrono::steady_clock;
struct TempFolder {
    fs::path path = fs::temp_directory_path()/mapfile::guid();
    TempFolder() { fs::create_directories(path); }
    ~TempFolder() { std::error_code ec; fs::remove_all(path,ec); }
    std::string file(const char* name) const { return (path/name).u8string(); }
};
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
void pump(WorldDocument& doc,const std::string& id,WorldDocument::Phase target) {
    auto time=Clock::now();
    while (doc.phase(id)!=target && Clock::now()-time < 8000ms) { doc.tick(); std::this_thread::sleep_for(1ms); }
    require(doc.phase(id)==target,"unexpected streaming state or timeout");
}
void edit(WorldDocument& doc,const std::string& id,int n) {
    ScopedEdit tx; require(tx.begin(doc,"Edit plugin data"),"could not edit");
    require(tx.write(id,Json{{"type","future.plugin"},{"value",n},{"extra",Json{{"tag","keep"}}}}),"write rejected");
    tx.commit();
}
void readWorld(WorldDocument& doc,const std::string& path) {
    doc.open(path); pump(doc,doc.resolveName("Main"),WorldDocument::Ready);
}
void streaming(const std::string& script) {
    TempFolder tmp; const auto path=tmp.file("room.ltmap");
    WorldDocument builder;
    edit(builder,"base",1);
    auto west=builder.add("West");
    for (int i=0;i<129;++i) edit(builder,"west-"+std::to_string(i),i);
    builder.save(path);
    std::promise<void> gate,started;
    auto ready=gate.get_future().share();
    const auto westFile=mapfile::resolve(path,builder.segments().back().file);
    bool first=true;
    WorldDocument world([&](const std::string& file) {
        if (first && mapfile::samePath(file,westFile)) {
            first=false;
            started.set_value();
            if (ready.wait_for(5s)!=std::future_status::ready) throw std::runtime_error("Worker release timeout");
        }
        return mapfile::readSegment(file);
    });
    readWorld(world,path);
    require(world.phase(west)==WorldDocument::Unloaded && !world.record("west-0"),"eagerly loaded West");
    SubmapScript das(script);
    require(das.tick(world) && world.phase(west)==WorldDocument::Loading,"script failed to queue load");
    require(started.get_future().wait_for(2s)==std::future_status::ready,"load did not reach background reader");
    for (int i=0;i<24;++i) {
        world.tick(); require(das.tick(world) && world.phase(west)==WorldDocument::Loading,"blocked worker stalled world");
        require(world.record("base") && !world.record("west-0"),"bad state while I/O pending");
    }
    gate.set_value();
    const auto frameThread=std::this_thread::get_id();
    int applied=0, frames=0; bool reachedReady=false, finished=false;
    world.changed=[&](const ObjectIds& ids) { require(std::this_thread::get_id()==frameThread,"worker touched scene"); applied+=int(ids.size()); };
    auto timeout=Clock::now();
    while (!finished && Clock::now()-timeout < 8000ms) {
        applied=0; world.tick();
        require(applied<=32,"uncapped frame integration");
        if (applied && world.phase(west)!=WorldDocument::Unloading) ++frames;
        if (world.phase(west)==WorldDocument::Ready) {
            require(world.record("west-128").has_value(),"published ready too early");
            reachedReady=true;
        }
        finished=!das.tick(world); std::this_thread::sleep_for(1ms);
    }
    require(finished && reachedReady && frames>=5 && world.phase(west)==WorldDocument::Unloaded &&
            !world.record("west-0") && world.record("base"),"script did not unload all West records");
    require(world.load(west) && world.unload(west,true),"cancel read refused");
    pump(world,west,WorldDocument::Unloaded);
    world.tick();
    require(world.phase(west)==WorldDocument::Unloaded && !world.record("west-0"),"cancelled read published stale objects");
    // A conflicting GUID late in a file must retire already admitted objects within the frame budget.
    world.reserve("west-99");
    require(world.load(west),"could not retry a cancelled load");
    timeout=Clock::now();
    while (world.phase(west)!=WorldDocument::Failed && Clock::now()-timeout < 8000ms) {
        applied=0; world.tick();
        require(applied<=32,"uncapped rollback of partial submap");
        std::this_thread::sleep_for(1ms);
    }
    require(world.phase(west)==WorldDocument::Failed && !world.record("west-0") && world.record("base"),
            "partial submap left stale records after a GUID conflict");
    std::printf("daScript: 24 responsive ticks with blocked worker; 129 objects integrated in %d ticks, then unloaded\n",frames);
}
void author(const std::string& dir,const std::string& name) {
    const auto path=(fs::u8path(dir)/("collaboration.ltmap")).u8string();
    WorldDocument doc; readWorld(doc,path);
    const auto id=doc.resolveName(name);
    require(doc.load(id,true),"could not activate author submap"); pump(doc,id,WorldDocument::Ready);
    edit(doc,name+"-object",name=="West"?11:22);
    std::ofstream ready(fs::u8path(dir)/fs::u8path(name+".ready")); require(bool(ready),"barrier write failed"); ready.close();
    auto time=Clock::now();
    const auto peer=(fs::u8path(dir)/(name=="West"?"East.ready":"West.ready")).u8string();
    while (!fs::exists(fs::u8path(peer)) && Clock::now()-time < 6000ms) std::this_thread::sleep_for(4ms);
    require(fs::exists(fs::u8path(peer)),"peer did not reach save barrier");
    doc.save(path,true);
}
void verifyAuthors(const std::string& path) {
    WorldDocument a,b; readWorld(a,path); readWorld(b,path);
    const auto west=a.resolveName("West"), east=a.resolveName("East");
    a.load(east); pump(a,east,WorldDocument::Ready);
    a.load(west,true); pump(a,west,WorldDocument::Ready);
    b.load(west,true); pump(b,west,WorldDocument::Ready);
    require(a.record("West-object")->at("value")==11 && a.record("East-object")->at("value")==22,"lost a submap update");
    require(a.record("West-object")->at("extra").at("tag")=="keep","lost unknown plugin fields");
    edit(a,"West-object",33); edit(b,"West-object",44);
    a.save(path,true);
    bool conflict=false;
    try { b.save(path,true); } catch (const std::exception& e) { conflict=std::string(e.what()).find("conflict")!=std::string::npos; }
    require(conflict && b.dirty() && b.record("West-object")->at("value")==44,"silent overwrite or lost local conflict");
    require(!b.unload(west,true) && !b.reload(west),"dirty submap discarded");
    require(b.reload(west,true),"explicit reload refused"); pump(b,west,WorldDocument::Ready);
    require(b.record("West-object")->at("value")==33 && !b.dirty(),"fresh saved version was not restored");
}

void transfers() {
    TempFolder tmp;
    const auto path = tmp.file("Перенос объектов.ltmap");
    WorldDocument doc;
    const auto main = doc.active();
    const auto key = mapfile::guid(), other = mapfile::guid();
    edit(doc,key,41);
    const auto west = doc.add("West");
    edit(doc,other,42);
    const auto east = doc.add("East");
    doc.save(path);
    const auto westFile = mapfile::resolve(path,doc.segments()[1].file);
    const auto eastFile = mapfile::resolve(path,doc.segments()[2].file);
    doc.moveObjects({key, other}, east);
    require(doc.owner(key)==east && doc.owner(other)==east,"batch move lost objects");
    doc.load(main,true);
    edit(doc,"later-edit",1);
    doc.load(east,true);
    doc.undo();
    require(doc.owner(key)==east && doc.owner(other)==east,"undo crossed a later edit on a peer");
    doc.load(main,true); doc.undo(); doc.undo();
    require(doc.owner(key)==main && doc.owner(other)==west && !doc.dirty(),"batch undo split a move");
    doc.redo();
    doc.save(path,true);
    require(mapfile::readSegment(westFile).records.empty() && mapfile::readSegment(eastFile).records.size()==2,
            "partial save after redo");

    WorldDocument peer; readWorld(peer,path);
    peer.load(east,true); pump(peer,east,WorldDocument::Ready);
    edit(peer,key,99); peer.save(path,true);
    doc.moveObjects({key, other},west);
    bool conflict=false;
    try { doc.save(path,true); } catch (const std::exception& e) { conflict=std::string(e.what()).find("conflict")!=std::string::npos; }
    require(conflict && doc.owner(key)==west && doc.dirty() && mapfile::readSegment(westFile).records.empty()
        && mapfile::readSegment(eastFile).records.at(key).at("value")==99,"conflict partially published a transfer");
    doc.undo();
    require(doc.owner(key)==east && !doc.dirty(),"undo after conflict lost clean state");
    require(doc.reload(east),"reload of saved peer version refused"); pump(doc,east,WorldDocument::Ready);
    require(doc.record(key)->at("value")==99,"could not recover peer edits");

    // Saving a move into a newly added map must publish the new manifest too.
    const auto annex=doc.add("　Пристройка　");
    doc.moveObjects({other},annex); doc.save(path,true);
    WorldDocument reopened; readWorld(reopened,path);
    require(reopened.resolveName("Пристройка")==annex,"destination absent from saved manifest");
    reopened.load(annex); pump(reopened,annex,WorldDocument::Ready);
    reopened.load(east); pump(reopened,east,WorldDocument::Ready);
    require(reopened.owner(other)==annex && reopened.owner(key)==east,"reopened world has wrong owners");

    reopened.moveObjects({key},west);
    require(reopened.phase(west)==WorldDocument::Loading && reopened.unload(west),"could not cancel pending transfer");
    pump(reopened,west,WorldDocument::Unloaded);
    require(reopened.owner(key)==east && !reopened.dirty(),"cancelled move changed owner or left dirty state");
    reopened.remove(main); pump(reopened,main,WorldDocument::Missing);
    reopened.save(path);
    const auto manifest=mapfile::readWorld(path);
    require(manifest.startup==west && manifest.segments.size()==3,"invalid startup after removing Main");
    reopened.remove(annex); reopened.remove(east);
    bool refused=false;
    try { reopened.remove(west); } catch (const std::exception&) { refused=true; }
    require(refused && reopened.segments().size()==1,"removed the last startup submap");
}
#ifdef _WIN32
void failedTransferSave() {
    TempFolder tmp;
    const auto first=tmp.file("first.ltsegment"), last=tmp.file("last.ltsegment");
    const auto extra=tmp.file("new.ltsegment");
    mapfile::publish({{first,{},"old source"},{last,{},"old target"}});
    const auto handle=CreateFileW(fs::u8path(last).c_str(),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(handle!=INVALID_HANDLE_VALUE,"could not lock destination for rename test");
    const std::vector<mapfile::Write> writes{{extra,{},"new"},{first,mapfile::digest("old source"),"source"},
                                            {last,mapfile::digest("old target"),"target"}};
    bool failed=false;
    try { mapfile::publish(writes); } catch (const std::exception&) { failed=true; }
    CloseHandle(handle);
    auto read=mapfile::readBytes;
    require(failed && !fs::exists(fs::u8path(extra)) && read(first)=="old source" && read(last)=="old target",
            "late save failure left a partial transfer");
    mapfile::publish(writes);
    require(read(first)=="source" && read(last)=="target","retry after rollback failed");
}
#endif
}
int main(int argc,char** argv) {
    try {
        if (argc<2) return 2;
        const std::string mode=argv[1],arg=argc>2 ? argv[2] : "";
        if (mode=="stream") streaming(arg);
        else if (mode=="transfers") {
            transfers();
#ifdef _WIN32
            failedTransferSave();
#endif
        }
        else if (mode=="prepare") { WorldDocument doc; doc.add("West"); doc.add("East"); doc.save((fs::u8path(arg)/("collaboration.ltmap")).u8string()); }
        else if (mode=="verify") verifyAuthors((fs::u8path(arg)/("collaboration.ltmap")).u8string());
        else author(arg,mode);
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    return 0;
}

