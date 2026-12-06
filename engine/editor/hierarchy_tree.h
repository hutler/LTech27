#pragma once
#include "world_document.h"
#include <QTreeWidget>

class HierarchyTree final : public QTreeWidget {
public:
    explicit HierarchyTree(WorldDocument& document);
    void syncSubmaps();
    QTreeWidgetItem* submap(const QString& id) const { return folders_.value(id); }
    QTreeWidgetItem* baseScene() const { return base_; }
    QMimeData* mimeData(const QList<QTreeWidgetItem*>& items) const override;
protected:
    QStringList mimeTypes() const override;
    void startDrag(Qt::DropActions) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;
    void contextMenuEvent(QContextMenuEvent*) override;
private:
    WorldDocument& world_;
    QMap<QString, QTreeWidgetItem*> folders_;
    QTreeWidgetItem* base_;
    QString targetAt(QPoint position) const;
    QStringList objectIds(const QList<QTreeWidgetItem*>& items) const;
    bool move(const QStringList& ids, const QString& destination);
};
