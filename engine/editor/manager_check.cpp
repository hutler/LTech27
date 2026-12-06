#include "host.h"
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QInputDialog>
#include <QMimeData>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <stdexcept>

namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
}

void checkSubmapManager(EditorHost& host, const QString& directory) {
    auto& doc = host.worldDocument();
    auto* list = host.findChild<QTreeWidget*>("submaps.list");
    auto* bar = host.findChild<QToolBar*>("submaps.toolbar");
    auto click = [&](const char* name) {
        auto* action = host.findChild<QAction*>(QString("submaps.") + name);
        auto* button = action && bar ? qobject_cast<QToolButton*>(bar->widgetForAction(action)) : nullptr;
        require(button && button->isEnabled(), "submap toolbar action unavailable");
        button->click();
    };
    auto wait = [&](const QString& id, WorldDocument::Phase phase) {
        QElapsedTimer clock;
        clock.start();
        while (doc.phase(id) != phase && clock.elapsed() < 5000) { doc.tick(); QThread::msleep(1); }
        require(doc.phase(id) == phase, "submap operation timed out");
    };

    const auto main = doc.active();
    const auto key = mapfile::guid();
    const QJsonObject original{{"type","example.prop"},{"name","Valve"},{"settings",QJsonObject{{"range",8}}}};
    ScopedEdit edit;
    require(edit.begin(doc, "Place valve") && edit.write(key, original), "failed to create test object");
    edit.commit();
    QTimer::singleShot(0, [] {
        if (auto* dialog = qobject_cast<QInputDialog*>(QApplication::activeModalWidget())) {
            dialog->setTextValue("Gallery");
            dialog->accept();
        }
    });
    click("new");
    const auto gallery = doc.resolveName("Gallery");
    require(!gallery.isEmpty() && list->currentItem()->data(0,Qt::UserRole)==gallery, "new submap not selected");
    QTemporaryDir tmp(directory + "/manager-XXXXXX");
    const auto path = tmp.filePath("room.ltmap");
    doc.save(path);
    const auto segmentPath = mapfile::resolve(path, doc.segments().back().file);
    click("unload");
    wait(gallery, WorldDocument::Unloaded);
    click("load");
    wait(gallery, WorldDocument::Ready);
    require(doc.active()!=gallery, "load changed editing target");
    click("unload");
    wait(gallery, WorldDocument::Unloaded);

    auto& tree = *host.objects;
    auto* entry = tree.submap(main)->child(0);
    require(entry && entry->data(0, Qt::UserRole)==key, "source row missing");
    tree.setCurrentItem(entry);
    std::unique_ptr<QMimeData> data(tree.mimeData(tree.selectedItems()));
    auto* target = tree.submap(gallery);
    tree.scrollToItem(target);
    const auto pos = tree.visualItemRect(target).center();
    QDragEnterEvent enter(pos, Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree.viewport(), &enter);
    QDragMoveEvent hover(pos, Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree.viewport(), &hover);
    QDropEvent drop(pos, Qt::MoveAction, data.get(), Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(tree.viewport(), &drop);
    require(enter.isAccepted() && hover.isAccepted() && drop.isAccepted(), "hierarchy rejected drag/drop");
    require(doc.phase(gallery)==WorldDocument::Loading && doc.owner(key)==main, "move did not wait for streaming");
    wait(gallery, WorldDocument::Ready);
    require(entry->parent()==target && tree.currentItem()==entry && doc.record(key)==original, "drop lost row, selection or data");
    doc.undo();
    require(entry->parent()==tree.submap(main), "Undo did not put the row back");
    doc.redo();
    require(entry->parent()==target && doc.owner(key)==gallery, "Redo did not move the row");
    doc.save(path, true);
    require(!mapfile::readSegment(mapfile::resolve(path, doc.segments().front().file)).records.contains(key)
        && mapfile::readSegment(segmentPath).records.value(key)==original, "Save Active split the transfer");
    click("remove");
    wait(gallery, WorldDocument::Missing);
    require(!tree.submap(gallery) && !doc.record(key) && QFile::exists(segmentPath), "removal left a stale row or deleted the file");
    doc.save(path);
    require(mapfile::readWorld(path).segments.size()==1, "removed map reappeared on disk");
    doc.attach(segmentPath);
    QElapsedTimer timeout; timeout.start();
    while (doc.resolveName("Gallery").isEmpty() && timeout.elapsed()<5000) { doc.tick(); QThread::msleep(1); }
    require(doc.load(gallery), "could not reattach saved submap");
    wait(gallery, WorldDocument::Ready);
    require(doc.owner(key)==gallery && doc.record(key)==original, "reattach did not restore original GUID and payload");
}
