#include "submap_script.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QElapsedTimer>
#include <QThread>
#include <cstdio>
#include <stdexcept>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
void require(bool ok,const char* why) { if (!ok) throw std::runtime_error(why); }
void pump(WorldDocument& doc,const QString& id,WorldDocument::Phase target) {
    QElapsedTimer time; time.start();
    while (doc.phase(id)!=target && time.elapsed()<8000) { doc.tick(); QThread::msleep(1); }
    require(doc.phase(id)==target,"unexpected streaming state or timeout");
}
void edit(WorldDocument& doc,const QString& id,int n) {
    ScopedEdit tx; require(tx.begin(doc,"Edit plugin data"),"could not edit");
    require(tx.write(id,QJsonObject{{"type","future.plugin"},{"value",n},{"extra",QJsonObject{{"tag","keep"}}}}),"write rejected");
    tx.commit();
}
void readWorld(WorldDocument& doc,const QString& path) {
    doc.open(path); pump(doc,doc.resolveName("Main"),WorldDocument::Ready);
}
void streaming(const QString& script) {
    QTemporaryDir tmp; const auto path=tmp.filePath("room.ltmap");
    WorldDocument builder;
    edit(builder,"base",1);
    auto west=builder.add("West");
    for (int i=0;i<129;++i) edit(builder,QString("west-%1").arg(i),i);
    builder.save(path);
    WorldDocument world; readWorld(world,path);
    require(world.phase(west)==WorldDocument::Unloaded && !world.record("west-0"),"eagerly loaded West");
    // Make disk work unavailable until the test releases it. A synchronous load would hang here.
    QSemaphore started,gate;
    auto* pool=QThreadPool::globalInstance();
    const int previous=pool->maxThreadCount();
    pool->setMaxThreadCount(1);
    pool->start([&]{started.release(); gate.acquire();});
    started.acquire();
    struct Release { QSemaphore& gate; QThreadPool* pool; int previous; ~Release(){
        gate.release(); pool->waitForDone(); pool->setMaxThreadCount(previous);
    }} release{gate,pool,previous};
    SubmapScript das(script);
    require(das.tick(world) && world.phase(west)==WorldDocument::Loading,"script failed to queue load");
    for (int i=0;i<24;++i) {
        world.tick(); require(das.tick(world) && world.phase(west)==WorldDocument::Loading,"blocked worker stalled world");
        require(world.record("base") && !world.record("west-0"),"bad state while I/O pending");
    }
    gate.release();
    int applied=0, frames=0; bool reachedReady=false, finished=false;
    world.changed=[&](const QStringList& ids) { require(QThread::currentThread()==QCoreApplication::instance()->thread(),"worker touched scene"); applied+=int(ids.size()); };
    QElapsedTimer timeout; timeout.start();
    while (!finished && timeout.elapsed()<8000) {
        applied=0; world.tick();
        require(applied<=32,"uncapped frame integration");
        if (applied && world.phase(west)!=WorldDocument::Unloading) ++frames;
        if (world.phase(west)==WorldDocument::Ready) {
            require(world.record("west-128").has_value(),"published ready too early");
            reachedReady=true;
        }
        finished=!das.tick(world); QThread::msleep(1);
    }
    require(finished && reachedReady && frames>=5 && world.phase(west)==WorldDocument::Unloaded &&
            !world.record("west-0") && world.record("base"),"script did not unload all West records");
    require(world.load(west) && world.unload(west,true),"cancel read refused");
    pump(world,west,WorldDocument::Unloaded);
    pool->waitForDone();
    world.tick();
    require(world.phase(west)==WorldDocument::Unloaded && !world.record("west-0"),"cancelled read published stale objects");
    // A conflicting GUID late in a file must retire already admitted objects within the frame budget.
    world.reserve("west-99");
    require(world.load(west),"could not retry a cancelled load");
    timeout.restart();
    while (world.phase(west)!=WorldDocument::Failed && timeout.elapsed()<8000) {
        applied=0; world.tick();
        require(applied<=32,"uncapped rollback of partial submap");
        QThread::msleep(1);
    }
    require(world.phase(west)==WorldDocument::Failed && !world.record("west-0") && world.record("base"),
            "partial submap left stale records after a GUID conflict");
    std::printf("daScript: 24 responsive ticks with blocked worker; 129 objects integrated in %d ticks, then unloaded\n",frames);
}
void author(const QString& dir,const QString& name) {
    const auto path=QDir(dir).filePath("collaboration.ltmap");
    WorldDocument doc; readWorld(doc,path);
    const auto id=doc.resolveName(name);
    require(doc.load(id,true),"could not activate author submap"); pump(doc,id,WorldDocument::Ready);
    edit(doc,name+"-object",name=="West"?11:22);
    QFile ready(QDir(dir).filePath(name+".ready")); require(ready.open(QIODevice::WriteOnly),"barrier write failed"); ready.close();
    QElapsedTimer time; time.start();
    const auto peer=QDir(dir).filePath(name=="West"?"East.ready":"West.ready");
    while (!QFile::exists(peer) && time.elapsed()<6000) QThread::msleep(4);
    require(QFile::exists(peer),"peer did not reach save barrier");
    doc.save(path,true);
}
void verifyAuthors(const QString& path) {
    WorldDocument a,b; readWorld(a,path); readWorld(b,path);
    const auto west=a.resolveName("West"), east=a.resolveName("East");
    a.load(east); pump(a,east,WorldDocument::Ready);
    a.load(west,true); pump(a,west,WorldDocument::Ready);
    b.load(west,true); pump(b,west,WorldDocument::Ready);
    require(a.record("West-object")->value("value")==11 && a.record("East-object")->value("value")==22,"lost a submap update");
    require(a.record("West-object")->value("extra").toObject().value("tag")=="keep","lost unknown plugin fields");
    edit(a,"West-object",33); edit(b,"West-object",44);
    a.save(path,true);
    bool conflict=false;
    try { b.save(path,true); } catch (const std::exception& e) { conflict=QString::fromUtf8(e.what()).contains("conflict"); }
    require(conflict && b.dirty() && b.record("West-object")->value("value")==44,"silent overwrite or lost local conflict");
    require(!b.unload(west,true) && !b.reload(west),"dirty submap discarded");
    require(b.reload(west,true),"explicit reload refused"); pump(b,west,WorldDocument::Ready);
    require(b.record("West-object")->value("value")==33 && !b.dirty(),"fresh saved version was not restored");
}

void transfers() {
    QTemporaryDir tmp;
    const auto path = tmp.filePath("transfer.ltmap");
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
    require(mapfile::readSegment(westFile).records.isEmpty() && mapfile::readSegment(eastFile).records.size()==2,
            "partial save after redo");

    WorldDocument peer; readWorld(peer,path);
    peer.load(east,true); pump(peer,east,WorldDocument::Ready);
    edit(peer,key,99); peer.save(path,true);
    doc.moveObjects({key, other},west);
    bool conflict=false;
    try { doc.save(path,true); } catch (const std::exception& e) { conflict=QString::fromUtf8(e.what()).contains("conflict"); }
    require(conflict && doc.owner(key)==west && doc.dirty() && mapfile::readSegment(westFile).records.isEmpty()
        && mapfile::readSegment(eastFile).records.value(key).value("value")==99,"conflict partially published a transfer");
    doc.undo();
    require(doc.owner(key)==east && !doc.dirty(),"undo after conflict lost clean state");
    require(doc.reload(east),"reload of saved peer version refused"); pump(doc,east,WorldDocument::Ready);
    require(doc.record(key)->value("value")==99,"could not recover peer edits");

    // Saving a move into a newly added map must publish the new manifest too.
    const auto annex=doc.add("Annex");
    doc.moveObjects({other},annex); doc.save(path,true);
    WorldDocument reopened; readWorld(reopened,path);
    require(reopened.resolveName("Annex")==annex,"destination absent from saved manifest");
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
#ifdef Q_OS_WIN
void failedTransferSave() {
    QTemporaryDir tmp;
    const auto first=tmp.filePath("first.ltsegment"), last=tmp.filePath("last.ltsegment");
    const auto extra=tmp.filePath("new.ltsegment");
    mapfile::publish({{first,{},"old source"},{last,{},"old target"}});
    const auto handle=CreateFileW(reinterpret_cast<LPCWSTR>(last.utf16()),GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    require(handle!=INVALID_HANDLE_VALUE,"could not lock destination for rename test");
    const std::vector<mapfile::Write> writes{{extra,{},"new"},{first,mapfile::digest("old source"),"source"},
                                            {last,mapfile::digest("old target"),"target"}};
    bool failed=false;
    try { mapfile::publish(writes); } catch (const std::exception&) { failed=true; }
    CloseHandle(handle);
    auto read=[](const QString& path) {
        QFile f(path); require(f.open(QIODevice::ReadOnly),"cannot read saved submap"); return f.readAll();
    };
    require(failed && !QFile::exists(extra) && read(first)=="old source" && read(last)=="old target",
            "late save failure left a partial transfer");
    mapfile::publish(writes);
    require(read(first)=="source" && read(last)=="target","retry after rollback failed");
}
#endif
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        auto args=app.arguments(); const auto mode=args.value(1),arg=args.value(2);
        if (mode=="stream") streaming(arg);
        else if (mode=="transfers") {
            transfers();
#ifdef Q_OS_WIN
            failedTransferSave();
#endif
        }
        else if (mode=="prepare") { WorldDocument doc; doc.add("West"); doc.add("East"); doc.save(QDir(arg).filePath("collaboration.ltmap")); }
        else if (mode=="verify") verifyAuthors(QDir(arg).filePath("collaboration.ltmap"));
        else author(arg,mode);
    } catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
    return 0;
}

