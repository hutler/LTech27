
#pragma once
#include <QMap>
#include <QJsonObject>
#include <QStringList>
#include <vector>

namespace mapfile {
using Records = QMap<QString,QJsonObject>;
struct Reference { QString id, name, file; };
struct World { QString id, startup; std::vector<Reference> segments; QByteArray stamp; QString script; };
struct Segment { QString id, name; Records records; QByteArray stamp; };
struct Write { QString path; QByteArray expected, bytes; };
QString guid();
QString resolve(const QString& worldFile,const QString& relative);
QByteArray digest(const QByteArray& bytes);
World readWorld(const QString& path);
Segment readSegment(const QString& path);
QByteArray encodeWorld(const World& world);
QByteArray encodeSegment(const QString& id,const QString& name,const Records& records);
// Validate all file revisions under their locks before publishing. The manifest is written last.
void publish(const std::vector<Write>& writes);
}

