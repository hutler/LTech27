#include "world_document.h"
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace {
[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }
}
std::future<mapfile::Segment> WorldDocument::readAsync(const std::string& path,const std::string& expected,bool metadataOnly) {
    auto task=std::make_shared<std::packaged_task<mapfile::Segment()>>([path,expected,metadataOnly,reader=reader_] {
        auto data=reader(path);
        if (!expected.empty() && data.id!=expected) fail("Submap GUID does not match manifest: "+path);
        if (metadataOnly) data.records.clear();
        return data;
    });
    auto future=task->get_future();
    worker_.post([task]{ (*task)(); });
    return future;
}
void WorldDocument::releaseRecords(mapfile::Records records) {
    if (!records.empty())
        worker_.post([records=std::move(records)]() mutable { records.clear(); });
}
WorldDocument::WorldDocument(Reader reader) : reader_(std::move(reader)) { newWorld(); }
WorldDocument::~WorldDocument() { changed={}; stateChanged={}; states_.clear(); }
void WorldDocument::notify() { if (stateChanged) stateChanged(); }
void WorldDocument::reset() {
    if (token_) fail("Finish the current edit first");
    ObjectIds removed;
    for (const auto& entry : owners_) removed.push_back(entry.first);
    owners_.clear(); active_.clear();
    states_.clear(); attachments_.clear(); manifest_={}; file_.clear(); compositionDirty_=false;
    pendingMoves_.clear(); saveTogether_.clear(); removing_.clear();
    if (changed && !removed.empty()) changed(removed);
}
void WorldDocument::newWorld() {
    reset(); manifest_.id=mapfile::guid(); manifest_.startup=add("Main"); compositionDirty_=false; notify();
}
const mapfile::Reference& WorldDocument::ref(const std::string& id) const {
    for (const auto& r:manifest_.segments) if (r.id==id) return r;
    fail("Unknown submap: "+id);
}
std::string WorldDocument::resolveName(const std::string& name) const {
    if (states_.count(name) && !removing_.count(name)) return name;
    std::string found;
    for (const auto& r:manifest_.segments) if (r.name==name) {
        if (!found.empty()) return {};
        found=r.id;
    }
    return found;
}
WorldDocument::Phase WorldDocument::phase(const std::string& id) const {
    auto it=states_.find(id); return it==states_.end() ? Missing : it->second.phase;
}
bool WorldDocument::modified(const std::string& id) const {
    const auto& s=states_.at(id); return s.doc && !s.doc->history().isClean();
}
bool WorldDocument::dirty() const {
    if (compositionDirty_ || !pendingMoves_.empty()) return true;
    for (const auto& entry:states_) if (modified(entry.first)) return true;
    return false;
}
Record WorldDocument::record(const std::string& id) const {
    auto it=owners_.find(id);
    return it==owners_.cend() ? Record{} : states_.at(it->second).doc->record(id);
}
void WorldDocument::setActive(const std::string& id) {
    if (token_ && active_!=id) fail("Finish the active edit before switching submaps");
    active_=id;
}
const EditHistory& WorldDocument::history() const {
    static const EditHistory empty;
    return active_.empty() ? empty : states_.at(active_).doc->history();
}
EditId WorldDocument::beginEdit(const std::string& label) {
    if (token_ || phase(active_)!=Ready) return 0;
    localToken_=states_.at(active_).doc->beginEdit(label);
    if (localToken_) token_=++serial_;
    return token_;
}
bool WorldDocument::write(EditId t,const std::string& id,const Record& value) {
    if (!t || t!=token_ || reserved_.count(id) || (owners_.count(id) && owners_[id]!=active_)) return false;
    return states_.at(active_).doc->write(localToken_,id,value);
}
void WorldDocument::commit(EditId t) {
    if (t && t==token_) { states_.at(active_).doc->commit(localToken_); token_=0; notify(); }
}
void WorldDocument::cancel(EditId t) {
    if (t && t==token_) { states_.at(active_).doc->cancel(localToken_); token_=0; notify(); }
}
void WorldDocument::undo() {
    if (token_) cancel(token_);
    else if (phase(active_)==Ready) stepHistory(false);
}
void WorldDocument::redo() {
    if (!token_ && phase(active_)==Ready) stepHistory(true);
}
void WorldDocument::installDocument(const std::string& id,mapfile::Records records) {
    auto& s=states_.at(id);
    discardDocument(s);
    s.doc=std::make_unique<EditorDocument>();
    s.doc->initialize(std::move(records));
    s.doc->changed=[this,id](const ObjectIds& ids) {
        auto& current=states_.at(id);
        for (const auto& key:ids) {
            if (current.doc->record(key)) { owners_.insert_or_assign(key,id); current.visible.insert(key); }
            else { owners_.erase(key); current.visible.erase(key); }
        }
        if (changed) changed(ids);
    };
}
void WorldDocument::discardDocument(State& s) {
    if (s.doc) {
        releaseRecords(s.doc->takeRecords());
        s.doc.reset();
    }
}
std::string WorldDocument::add(const std::string& name) {
    if (token_ || mapfile::trim(name).empty() || !resolveName(mapfile::trim(name)).empty()) fail("Choose a unique submap name");
    const auto id=mapfile::guid();
    manifest_.segments.push_back({id,mapfile::trim(name),"submaps/"+id+".ltsegment"});
    auto& s=states_[id];
    for (auto& entry:states_) entry.second.activateAfter=false;
    installDocument(id,{}); s.phase=Ready; setActive(id); compositionDirty_=true; notify(); return id;
}
void WorldDocument::attach(const std::string& path) {
    if (file_.empty()) fail("Save the world before attaching an existing submap");
    const auto relative=std::filesystem::relative(std::filesystem::u8path(path),std::filesystem::u8path(file_).parent_path()).generic_u8string();
    attachments_.push_back({relative,readAsync(mapfile::resolve(file_,relative),{},true)});
}
void WorldDocument::open(const std::string& path) {
    const auto full=std::filesystem::absolute(std::filesystem::u8path(path)).lexically_normal().generic_u8string();
    auto manifest=mapfile::readWorld(full);
    reset(); manifest_=std::move(manifest); file_=full;
    for (const auto& r:manifest_.segments) states_[r.id].published=true;
    load(manifest_.startup,true); notify();
}
void WorldDocument::remove(std::string id) {
    const auto& segment = ref(id);
    if (manifest_.segments.size() == 1) fail("Create another submap before removing the last one.");
    if (token_ || modified(id) || saveTogether_.count(id))
        fail("Save changes or undo the move before removing " + segment.name);
    const bool replacingActive = active_ == id || states_.at(id).activateAfter;
    beginUnload(id);
    removing_.insert(id);
    auto& segments = manifest_.segments;
    segments.erase(std::find_if(segments.begin(), segments.end(), [&](const auto& entry) { return entry.id == id; }));
    if (manifest_.startup == id) manifest_.startup = segments.front().id;
    compositionDirty_ = true;
    if (replacingActive) load(manifest_.startup, true);
    notify();
}
void WorldDocument::save(const std::string& path,bool onlyActive) {
    if (token_) fail("Finish the current edit before saving");
    if (!pendingMoves_.empty()) fail("A move is waiting for its destination submap to load. Save once the move finishes.");
    if (path.empty()) fail("Choose a map file");
    auto dest=std::filesystem::absolute(std::filesystem::u8path(path)).lexically_normal().generic_u8string();
    if (!file_.empty() && !mapfile::samePath(dest,file_)) fail("This world already has a file");
    const bool all = !onlyActive || file_.empty();
    std::set<std::string> included;
    if (auto it=saveTogether_.find(active_); it!=saveTogether_.end()) included=it->second;
    const bool newParticipant = std::any_of(included.begin(), included.end(), [this](const auto& id) {
        return !states_.at(id).published;
    });
    const bool composition = file_.empty() || (compositionDirty_ && (all || newParticipant));
    included.insert(active_);
    if (composition && !all) {
        // The new manifest also references any other newly authored submaps.
        for (const auto& segment : manifest_.segments) {
            if (states_.at(segment.id).published) continue;
            included.insert(segment.id);
            if (auto it=saveTogether_.find(segment.id); it!=saveTogether_.end())
                included.insert(it->second.begin(),it->second.end());
        }
    }
    if (onlyActive && phase(active_)!=Ready) fail("Choose a loaded submap");
    std::vector<mapfile::Write> writes;
    std::map<std::string,std::string> stamps;
    for (const auto& r:manifest_.segments) {
        auto& s=states_.at(r.id);
        const bool unsaved=s.stamp.empty() && s.doc && (s.phase==Ready);
        if (!modified(r.id) && !unsaved) continue;
        if (!all && !included.count(r.id)) continue;
        if (s.phase!=Ready) fail("Submap is busy: "+r.name);
        auto bytes=mapfile::encodeSegment(r.id,r.name,s.doc->records());
        stamps[r.id]=mapfile::digest(bytes);
        writes.push_back({mapfile::resolve(dest,r.file),s.stamp,std::move(bytes)});
    }
    std::string rootStamp;
    if (composition) {
        auto bytes=mapfile::encodeWorld(manifest_);
        rootStamp=mapfile::digest(bytes);
        writes.push_back({dest,manifest_.stamp,std::move(bytes)});
    }
    mapfile::publish(writes);
    for (auto it=stamps.cbegin();it!=stamps.cend();++it) {
        auto& s=states_.at(it->first); s.stamp=it->second; s.doc->stack().setClean();
    }
    if (composition) {
        file_=dest; manifest_.stamp=rootStamp; compositionDirty_=false;
        for (const auto& segment : manifest_.segments) states_.at(segment.id).published=true;
    }
    if (all) saveTogether_.clear();
    else for (const auto& id : included) saveTogether_.erase(id);
    notify();
}
void WorldDocument::startRead(const std::string& id) {
    auto& s=states_.at(id);
    const auto path=mapfile::resolve(file_,ref(id).file);
    // Discarding a packaged task's future never joins a worker on the frame thread.
    s.reading=readAsync(path,id); s.phase=Loading;
    notify();
}
bool WorldDocument::load(const std::string& id,bool activateAfter) {
    auto it=states_.find(id);
    if (it==states_.end() || removing_.count(id) || (activateAfter && token_)) return false;
    auto& s=it->second;
    if (activateAfter) for (auto& entry:states_) entry.second.activateAfter=false;
    if (s.phase==Ready) { if (activateAfter) {setActive(id); notify();} return true; }
    if (s.phase==Unloading || file_.empty()) return false;
    s.activateAfter |= activateAfter;
    if (s.phase!=Loading) startRead(id);
    return true;
}
bool WorldDocument::reload(const std::string& id,bool discard) {
    if (phase(id)!=Ready || saveTogether_.count(id) || (id==active_ && token_) || (modified(id) && !discard) || states_.at(id).stamp.empty()) return false;
    auto& s=states_.at(id);
    s.activateAfter=id==active_; startRead(id); return true;
}
bool WorldDocument::unload(const std::string& id,bool fromScript) {
    auto it=states_.find(id);
    if (it==states_.end()) return false;
    auto& s=it->second;
    if (modified(id) || saveTogether_.count(id) || (id==active_ && (token_ || fromScript)) || (s.doc && s.stamp.empty() && s.phase==Ready)) return false;
    if (s.phase==Unloaded || s.phase==Unloading) return true;
    beginUnload(id);
    notify(); return true;
}
void WorldDocument::beginUnload(const std::string& id) {
    auto& s = states_.at(id);
    if (id==active_) setActive({});
    s.reading = {};
    if (s.incoming) releaseRecords(std::move(s.incoming->records));
    s.incoming.reset(); s.integrating=false; s.activateAfter=false;
    s.afterRemoval=Unloaded;
    s.phase=Unloading;
}
void WorldDocument::tick() {
    using namespace std::chrono_literals;
    for (auto it=attachments_.begin();it!=attachments_.end();) {
        if (it->data.wait_for(0ms)!=std::future_status::ready) { ++it; continue; }
        try {
            auto data=it->data.get();
            if (states_.count(data.id) || !resolveName(data.name).empty()) fail("Submap name or GUID already in world");
            manifest_.segments.push_back({data.id,data.name,it->relative});
            states_[data.id].stamp=data.stamp; compositionDirty_=true; notify();
        } catch (const std::exception& e) { if (loadError) loadError(std::string(e.what())); }
        it=attachments_.erase(it);
    }
    const auto deadline = std::chrono::steady_clock::now() + 2500us;
    int budget=32;
    auto timeLeft=[&]{ return budget>0 && std::chrono::steady_clock::now()<deadline; };
    for (auto& [id,s]:states_) {
        if (s.phase!=Loading && s.phase!=Unloading) continue;
        try {
            if (s.reading.valid()) {
                if (s.reading.wait_for(0ms)!=std::future_status::ready) continue;
                s.incoming=s.reading.get();
            }
            // Keep the old scene through I/O failure. After successful I/O retire it in batches.
            if (s.phase==Unloading || (s.incoming && !s.integrating)) {
                while (!s.visible.empty() && timeLeft()) {
                    auto first=s.visible.begin(); const auto key=*first; owners_.erase(key);
                    s.visible.erase(first); --budget;
                    if (changed) changed({key});
                }
                if (!s.visible.empty()) continue;
                if (s.phase==Unloading) { discardDocument(s); s.phase=s.afterRemoval; notify(); continue; }
                installDocument(id,std::move(s.incoming->records));
                s.cursor=s.doc->records().cbegin(); s.integrating=true;
            }
            if (!s.integrating) continue;
            const auto& records=s.doc->records();
            while (s.cursor!=records.cend() && timeLeft()) {
                const auto& key=s.cursor->first;
                if (owners_.count(key) || reserved_.count(key)) fail("Duplicate object ID in "+ref(id).name+": "+key);
                owners_[key]=id; s.visible.insert(key); ++s.cursor; --budget;
                if (changed) changed({key});
            }
            if (s.cursor==records.cend()) {
                s.stamp=s.incoming->stamp; s.incoming.reset(); s.integrating=false; s.phase=Ready;
                if (s.activateAfter && !token_) setActive(id);
                s.activateAfter=false; notify();
            }
        } catch (const std::exception& e) {
            if (s.integrating) {
                if (id==active_) setActive({});
                // Retire partially published geometry within the same per-frame budget as an unload.
                s.phase=Unloading;
                s.afterRemoval=Failed;
            } else {
                s.phase=s.doc ? Ready : Failed;
            }
            s.incoming.reset(); s.integrating=false; s.activateAfter=false; notify();
            if (loadError) loadError(std::string(e.what()));
        }
        if (!timeLeft()) break;
    }
    for (auto it = removing_.begin(); it != removing_.end();) {
        if (phase(*it) != Unloaded) { ++it; continue; }
        states_.erase(*it);
        it = removing_.erase(it);
        notify();
    }
    finishPendingMoves();
}

