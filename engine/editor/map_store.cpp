
#include "map_store.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include <memory>
#include <stdexcept>

namespace mapfile {
namespace {
[[noreturn]] void fail(const QString& message) { throw std::runtime_error(message.toStdString()); }
QByteArray bytesAt(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) fail(path+": "+f.errorString());
    auto bytes=f.readAll();
    if (f.error()!=QFile::NoError) fail(path+": "+f.errorString());
    return bytes;
}
QJsonObject parse(const QByteArray& bytes,const QString& format,const QString& path) {
    QJsonParseError error;
    auto doc=QJsonDocument::fromJson(bytes,&error);
    const auto obj=doc.object();
    if (error.error!=QJsonParseError::NoError || obj["format"]!=format || obj["version"]!=1 ||
        QUuid(obj["id"].toString()).isNull()) fail("Invalid or unsupported "+format+" file: "+path);
    return obj;
}
}
QString guid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray digest(const QByteArray& bytes) { return QCryptographicHash::hash(bytes,QCryptographicHash::Sha256); }
QString resolve(const QString& worldFile,const QString& relative) {
    if (relative.isEmpty() || !QDir::isRelativePath(relative) || !relative.endsWith(".ltsegment",Qt::CaseInsensitive))
        fail("Expected a relative .ltsegment path: "+relative);
    return QDir::cleanPath(QFileInfo(worldFile).dir().absoluteFilePath(relative));
}
World readWorld(const QString& path) {
    const auto bytes=bytesAt(path);
    const auto obj=parse(bytes,"ltech.world",path);
    if (obj["baseScene"]!="test-room.wiscene") fail("Unsupported base scene in "+path);
    World result{obj["id"].toString(),obj["startup"].toString(),{},digest(bytes),obj["script"].toString()};
    QSet<QString> ids,paths,names;
    for (auto entry:obj["segments"].toArray()) {
        auto row=entry.toObject();
        Reference ref{row["id"].toString(),row["name"].toString(),row["file"].toString()};
        const auto absolute=resolve(path,ref.file).toCaseFolded();
        if (QUuid(ref.id).isNull() || ref.name.trimmed().isEmpty() || ids.contains(ref.id) || paths.contains(absolute) || names.contains(ref.name))
            fail("Invalid or duplicate submap reference in "+path);
        ids.insert(ref.id); paths.insert(absolute); names.insert(ref.name);
        result.segments.push_back(std::move(ref));
    }
    if (!ids.contains(result.startup)) fail("Missing startup submap in "+path);
    return result;
}
Segment readSegment(const QString& path) {
    const auto bytes=bytesAt(path);
    const auto obj=parse(bytes,"ltech.segment",path);
    if (!obj["records"].isObject() || obj["name"].toString().trimmed().isEmpty()) fail("Invalid submap in "+path);
    Segment result{obj["id"].toString(),obj["name"].toString(),{},digest(bytes)};
    const auto records=obj["records"].toObject();
    for (auto it=records.begin();it!=records.end();++it) {
        if (it.key().isEmpty() || !it.value().isObject()) fail("Invalid plugin record in "+path);
        result.records.insert(it.key(),it.value().toObject());
    }
    return result;
}
QByteArray encodeWorld(const World& world) {
    QJsonArray refs;
    for (const auto& r:world.segments) {
        QJsonObject row{{"id",r.id},{"name",r.name},{"file",r.file}};
        refs.append(row);
    }
    QJsonObject data{{"format","ltech.world"},{"version",1},{"id",world.id},
        {"baseScene","test-room.wiscene"},{"startup",world.startup},{"segments",refs}};
    if (!world.script.isEmpty()) data.insert("script",world.script);
    return QJsonDocument(data).toJson();
}
QByteArray encodeSegment(const QString& id,const QString& name,const Records& records) {
    QJsonObject data;
    for (auto it=records.cbegin();it!=records.cend();++it) data.insert(it.key(),it.value());
    return QJsonDocument(QJsonObject{{"format","ltech.segment"},{"version",1},{"id",id},
        {"name",name},{"records",data}}).toJson();
}
void publish(const std::vector<Write>& writes) {
    std::vector<std::unique_ptr<QLockFile>> locks;
    QStringList paths;
    for (const auto& w:writes) paths.append(w.path);
    paths.sort(Qt::CaseInsensitive);
    for (const auto& path:paths) {
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) fail("Cannot create folder for "+path);
        auto lock=std::make_unique<QLockFile>(path+".lock");
        if (!lock->tryLock(0)) fail("Another editor is saving "+path+". Retry shortly.");
        locks.push_back(std::move(lock));
    }
    struct StagedFile {
        QString path;
        std::unique_ptr<QSaveFile> next, previous;
    };
    auto stage = [](const QString& path, const QByteArray& bytes) {
        auto file = std::make_unique<QSaveFile>(path);
        if (!file->open(QIODevice::WriteOnly) || file->write(bytes) != bytes.size() || !file->flush())
            fail(path + ": " + file->errorString());
        return file;
    };
    std::vector<StagedFile> staged;
    for (const auto& w:writes) {
        const bool existed = QFileInfo::exists(w.path);
        const auto original = existed ? bytesAt(w.path) : QByteArray{};
        const auto current = existed ? digest(original) : QByteArray{};
        // Identical content also permits retry after a partial multi-file save.
        if (current==digest(w.bytes)) continue;
        if (current!=w.expected) fail("Save conflict: "+w.path+" changed on disk. Your local edits are still open.");
        staged.push_back({w.path,stage(w.path,w.bytes),
                          writes.size()>1 && existed ? stage(w.path,original) : nullptr});
    }
    for (size_t i=0; i<staged.size(); ++i) {
        if (staged[i].next->commit()) continue;
        auto reason = staged[i].path + ": " + staged[i].next->errorString();
        // A later rename may fail, e.g. an external Windows process holding a file open.
        // Restore the already published peers while their writer locks are still held.
        while (i) {
            auto& peer = staged[--i];
            const bool restored = peer.previous ? peer.previous->commit() : QFile::remove(peer.path);
            if (!restored) reason += "\nCould not restore " + peer.path;
        }
        fail(reason);
    }
}
}

