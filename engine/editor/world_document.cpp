#include "world_document.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThreadPool>
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace {
[[noreturn]] void fail(const QString& message) { throw std::runtime_error(message.toStdString()); }
std::future<mapfile::Segment> readAsync(const QString& path,const QString& expected={},bool metadataOnly=false) {
    auto task=std::make_shared<std::packaged_task<mapfile::Segment()>>([path,expected,metadataOnly] {
        auto data=mapfile::readSegment(path);
        if (!expected.isEmpty() && data.id!=expected) fail("Submap GUID does not match manifest: "+path);
        if (metadataOnly) data.records.clear();
        return data;
    });
    auto future=task->get_future();
    QThreadPool::globalInstance()->start([task]{ (*task)(); });
    return future;
}
void releaseRecords(mapfile::Records records) {
    if (!records.empty())
        QThreadPool::globalInstance()->start([records=std::move(records)]() mutable { records.clear(); });
}
}
WorldDocument::WorldDocument() { newWorld(); }
WorldDocument::~WorldDocument() { changed={}; stateChanged={}; states_.clear(); }
void WorldDocument::notify() { if (stateChanged) stateChanged(); }
void WorldDocument::reset() {
    if (token_) fail("Finish the current edit first");
    auto removed=owners_.keys();
    owners_.clear(); active_.clear(); history_.setActiveStack(nullptr);
    states_.clear(); attachments_.clear(); manifest_={}; file_.clear(); compositionDirty_=false;
    pendingMoves_.clear(); saveTogether_.clear(); removing_.clear();
    if (changed && !removed.isEmpty()) changed(removed);
}
void WorldDocument::newWorld() {
    reset(); manifest_.id=mapfile::guid(); manifest_.startup=add("Main"); compositionDirty_=false; notify();
}
const mapfile::Reference& WorldDocument::ref(const QString& id) const {
    for (const auto& r:manifest_.segments) if (r.id==id) return r;
    fail("Unknown submap: "+id);
}
QString WorldDocument::resolveName(const QString& name) const {
    if (states_.count(name) && !removing_.contains(name)) return name;
    QString found;
    for (const auto& r:manifest_.segments) if (r.name==name) {
        if (!found.isEmpty()) return {};
        found=r.id;
    }
    return found;
}
WorldDocument::Phase WorldDocument::phase(const QString& id) const {
    auto it=states_.find(id); return it==states_.end() ? Missing : it->second.phase;
}
bool WorldDocument::modified(const QString& id) const {
    const auto& s=states_.at(id); return s.doc && !s.doc->history().isClean();
}
bool WorldDocument::dirty() const {
    if (compositionDirty_ || !pendingMoves_.empty()) return true;
    for (const auto& entry:states_) if (modified(entry.first)) return true;
    return false;
}
Record WorldDocument::record(const QString& id) const {
    auto it=owners_.constFind(id);
    return it==owners_.cend() ? Record{} : states_.at(*it).doc->record(id);
}
void WorldDocument::setActive(const QString& id) {
    if (token_ && active_!=id) fail("Finish the active edit before switching submaps");
    active_=id;
    history_.setActiveStack(id.isEmpty() ? nullptr : &states_.at(id).doc->stack());
}
EditId WorldDocument::beginEdit(const QString& label) {
    if (token_ || phase(active_)!=Ready) return 0;
    localToken_=states_.at(active_).doc->beginEdit(label);
    if (localToken_) token_=++serial_;
    return token_;
}
bool WorldDocument::write(EditId t,const QString& id,const Record& value) {
    if (!t || t!=token_ || reserved_.contains(id) || (owners_.contains(id) && owners_[id]!=active_)) return false;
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
void WorldDocument::installDocument(const QString& id,mapfile::Records records) {
    auto& s=states_.at(id);
    discardDocument(s);
    s.doc=std::make_unique<EditorDocument>();
    s.doc->initialize(std::move(records));
    history_.addStack(&s.doc->stack());
    s.doc->changed=[this,id](const QStringList& ids) {
        auto& current=states_.at(id);
        for (const auto& key:ids) {
            if (current.doc->record(key)) { owners_.insert(key,id); current.visible.insert(key); }
            else { owners_.remove(key); current.visible.remove(key); }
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
QString WorldDocument::add(const QString& name) {
    if (token_ || name.trimmed().isEmpty() || !resolveName(name.trimmed()).isEmpty()) fail("Choose a unique submap name");
    const auto id=mapfile::guid();
    manifest_.segments.push_back({id,name.trimmed(),"submaps/"+id+".ltsegment"});
    auto& s=states_[id];
    for (auto& entry:states_) entry.second.activateAfter=false;
    installDocument(id,{}); s.phase=Ready; setActive(id); compositionDirty_=true; notify(); return id;
}
void WorldDocument::attach(const QString& path) {
    if (file_.isEmpty()) fail("Save the world before attaching an existing submap");
    const auto relative=QFileInfo(file_).dir().relativeFilePath(QFileInfo(path).absoluteFilePath());
    attachments_.push_back({relative,readAsync(mapfile::resolve(file_,relative),{},true)});
}
void WorldDocument::open(const QString& path) {
    const auto full=QFileInfo(path).absoluteFilePath();
    auto manifest=mapfile::readWorld(full);
    reset(); manifest_=std::move(manifest); file_=full;
    for (const auto& r:manifest_.segments) states_[r.id].published=true;
    load(manifest_.startup,true); notify();
}
void WorldDocument::remove(QString id) {
    const auto& segment = ref(id);
    if (manifest_.segments.size() == 1) fail("Create another submap before removing the last one.");
    if (token_ || modified(id) || saveTogether_.contains(id))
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
void WorldDocument::save(const QString& path,bool onlyActive) {
    if (token_) fail("Finish the current edit before saving");
    if (!pendingMoves_.empty()) fail("A move is waiting for its destination submap to load. Save once the move finishes.");
    if (path.isEmpty()) fail("Choose a map file");
    auto dest=QFileInfo(path).absoluteFilePath();
    if (!file_.isEmpty() && QFileInfo(dest)!=QFileInfo(file_)) fail("This world already has a file");
    const bool all = !onlyActive || file_.isEmpty();
    auto included = saveTogether_.value(active_);
    const bool newParticipant = std::any_of(included.begin(), included.end(), [this](const auto& id) {
        return !states_.at(id).published;
    });
    const bool composition = file_.isEmpty() || (compositionDirty_ && (all || newParticipant));
    included.insert(active_);
    if (composition && !all) {
        // The new manifest also references any other newly authored submaps.
        for (const auto& segment : manifest_.segments) {
            if (states_.at(segment.id).published) continue;
            included.insert(segment.id);
            included.unite(saveTogether_.value(segment.id));
        }
    }
    if (onlyActive && phase(active_)!=Ready) fail("Choose a loaded submap");
    std::vector<mapfile::Write> writes;
    QMap<QString,QByteArray> stamps;
    for (const auto& r:manifest_.segments) {
        auto& s=states_.at(r.id);
        const bool unsaved=s.stamp.isEmpty() && s.doc && (s.phase==Ready);
        if (!modified(r.id) && !unsaved) continue;
        if (!all && !included.contains(r.id)) continue;
        if (s.phase!=Ready) fail("Submap is busy: "+r.name);
        auto bytes=mapfile::encodeSegment(r.id,r.name,s.doc->records());
        stamps[r.id]=mapfile::digest(bytes);
        writes.push_back({mapfile::resolve(dest,r.file),s.stamp,std::move(bytes)});
    }
    QByteArray rootStamp;
    if (composition) {
        auto bytes=mapfile::encodeWorld(manifest_);
        rootStamp=mapfile::digest(bytes);
        writes.push_back({dest,manifest_.stamp,std::move(bytes)});
    }
    mapfile::publish(writes);
    for (auto it=stamps.cbegin();it!=stamps.cend();++it) {
        auto& s=states_.at(it.key()); s.stamp=*it; s.doc->stack().setClean();
    }
    if (composition) {
        file_=dest; manifest_.stamp=rootStamp; compositionDirty_=false;
        for (const auto& segment : manifest_.segments) states_.at(segment.id).published=true;
    }
    if (all) saveTogether_.clear();
    else for (const auto& id : included) saveTogether_.remove(id);
    notify();
}
void WorldDocument::startRead(const QString& id) {
    auto& s=states_.at(id);
    const auto path=mapfile::resolve(file_,ref(id).file);
    // Discarding a packaged task's future never joins a worker on the frame thread.
    s.reading=readAsync(path,id); s.phase=Loading;
    notify();
}
bool WorldDocument::load(const QString& id,bool activateAfter) {
    auto it=states_.find(id);
    if (it==states_.end() || removing_.contains(id) || (activateAfter && token_)) return false;
    auto& s=it->second;
    if (activateAfter) for (auto& entry:states_) entry.second.activateAfter=false;
    if (s.phase==Ready) { if (activateAfter) {setActive(id); notify();} return true; }
    if (s.phase==Unloading || file_.isEmpty()) return false;
    s.activateAfter |= activateAfter;
    if (s.phase!=Loading) startRead(id);
    return true;
}
bool WorldDocument::reload(const QString& id,bool discard) {
    if (phase(id)!=Ready || saveTogether_.contains(id) || (id==active_ && token_) || (modified(id) && !discard) || states_.at(id).stamp.isEmpty()) return false;
    auto& s=states_.at(id);
    s.activateAfter=id==active_; startRead(id); return true;
}
bool WorldDocument::unload(const QString& id,bool fromScript) {
    auto it=states_.find(id);
    if (it==states_.end()) return false;
    auto& s=it->second;
    if (modified(id) || saveTogether_.contains(id) || (id==active_ && (token_ || fromScript)) || (s.doc && s.stamp.isEmpty() && s.phase==Ready)) return false;
    if (s.phase==Unloaded || s.phase==Unloading) return true;
    beginUnload(id);
    notify(); return true;
}
void WorldDocument::beginUnload(const QString& id) {
    auto& s = states_.at(id);
    if (id==active_) setActive({});
    if (s.reading.valid()) {
        QThreadPool::globalInstance()->start([retired=std::move(s.reading)]() mutable { retired={}; });
    }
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
            if (states_.count(data.id) || !resolveName(data.name).isEmpty()) fail("Submap name or GUID already in world");
            manifest_.segments.push_back({data.id,data.name,it->relative});
            states_[data.id].stamp=data.stamp; compositionDirty_=true; notify();
        } catch (const std::exception& e) { if (loadError) loadError(QString::fromUtf8(e.what())); }
        it=attachments_.erase(it);
    }
    QElapsedTimer clock; clock.start();
    int budget=32;
    auto timeLeft=[&]{ return budget>0 && clock.nsecsElapsed()<2500000; };
    for (auto& [id,s]:states_) {
        if (s.phase!=Loading && s.phase!=Unloading) continue;
        try {
            if (s.reading.valid()) {
                if (s.reading.wait_for(0ms)!=std::future_status::ready) continue;
                s.incoming=s.reading.get();
            }
            // Keep the old scene through I/O failure. After successful I/O retire it in batches.
            if (s.phase==Unloading || (s.incoming && !s.integrating)) {
                while (!s.visible.isEmpty() && timeLeft()) {
                    auto first=s.visible.begin(); const auto key=*first; owners_.remove(key);
                    s.visible.erase(first); --budget;
                    if (changed) changed({key});
                }
                if (!s.visible.isEmpty()) continue;
                if (s.phase==Unloading) { discardDocument(s); s.phase=s.afterRemoval; notify(); continue; }
                installDocument(id,std::move(s.incoming->records));
                s.cursor=s.doc->records().cbegin(); s.integrating=true;
            }
            if (!s.integrating) continue;
            const auto& records=s.doc->records();
            while (s.cursor!=records.cend() && timeLeft()) {
                const auto& key=s.cursor.key();
                if (owners_.contains(key) || reserved_.contains(key)) fail("Duplicate object ID in "+ref(id).name+": "+key);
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
            if (loadError) loadError(QString::fromUtf8(e.what()));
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

