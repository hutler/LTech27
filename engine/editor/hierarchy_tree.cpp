#include "hierarchy_tree.h"
#include <QContextMenuEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QMenu>
#include <QMimeData>
#include <QSignalBlocker>
#include <algorithm>

namespace {
constexpr int submapRole = Qt::UserRole + 1;
constexpr auto objectMime = "application/x-ltech-world-objects";
class ObjectDrag final : public QMimeData {
public:
    ObjectDrag(const HierarchyTree* tree, QStringList keys) : source(tree), ids(std::move(keys)) {
        setData(objectMime, {});
    }
    const HierarchyTree* source;
    QStringList ids;
};
}

HierarchyTree::HierarchyTree(WorldDocument& document) : world_(document) {
    setHeaderLabels({tr("Object"), tr("Class")});
    setSelectionMode(ExtendedSelection);
    setDragDropMode(DragDrop);
    setDefaultDropAction(Qt::MoveAction);
    setDragEnabled(true);
    setAcceptDrops(true);
    setDropIndicatorShown(true);
    base_ = new QTreeWidgetItem(this, {tr("Base scene"), "test-room.wiscene"});
    base_->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
}

void HierarchyTree::syncSubmaps() {
    const QSignalBlocker blocked(this);
    QSet<QString> present;
    for (const auto& map : world_.segments()) {
        present.insert(map.id);
        auto*& folder = folders_[map.id];
        if (!folder) {
            folder = new QTreeWidgetItem(this);
            folder->setData(0, submapRole, map.id);
            folder->setExpanded(true);
        }
        folder->setText(0, map.name);
        const auto phase = world_.phase(map.id);
        const auto busy = phase == WorldDocument::Unloading;
        folder->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | (busy ? Qt::NoItemFlags : Qt::ItemIsDropEnabled));
        static const QStringList labels{tr("Unloaded"), tr("Loading"), tr("Loaded"), tr("Unloading"), tr("Error")};
        folder->setText(1, map.id == world_.active() && phase == WorldDocument::Ready ? tr("Editing") : labels.at(phase));
    }
    for (auto it = folders_.begin(); it != folders_.end();) {
        if (present.contains(it.key())) { ++it; continue; }
        if (it.value()->childCount()) {
            it.value()->setText(1, tr("Removing…"));
            it.value()->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
            ++it;
            continue;
        }
        delete it.value();
        it = folders_.erase(it);
    }
}

QStringList HierarchyTree::objectIds(const QList<QTreeWidgetItem*>& items) const {
    QStringList result;
    for (const auto* item : items) {
        const auto id = item->data(0, Qt::UserRole).toString();
        if (world_.phase(world_.owner(id)) != WorldDocument::Ready) return {};
        result.append(id);
    }
    return result;
}

QMimeData* HierarchyTree::mimeData(const QList<QTreeWidgetItem*>& items) const {
    return new ObjectDrag(this, objectIds(items));
}
QStringList HierarchyTree::mimeTypes() const { return {objectMime}; }

void HierarchyTree::startDrag(Qt::DropActions) {
    const auto ids = objectIds(selectedItems());
    if (ids.isEmpty()) return;
    QDrag drag(this);
    drag.setMimeData(new ObjectDrag(this, ids));
    drag.exec(Qt::MoveAction);
    setState(NoState);
}

QString HierarchyTree::targetAt(QPoint position) const {
    const auto* item = itemAt(position);
    if (!item || !(item->flags() & Qt::ItemIsDropEnabled)) return {};
    return item->data(0, submapRole).toString();
}

void HierarchyTree::dragEnterEvent(QDragEnterEvent* event) {
    const auto* data = dynamic_cast<const ObjectDrag*>(event->mimeData());
    if (!data || data->source != this || data->ids.isEmpty()) { event->ignore(); return; }
    QTreeWidget::dragEnterEvent(event);
}

void HierarchyTree::dragMoveEvent(QDragMoveEvent* event) {
    QTreeWidget::dragMoveEvent(event);
    if (targetAt(event->position().toPoint()).isEmpty()) event->ignore();
    else event->acceptProposedAction();
}

void HierarchyTree::dropEvent(QDropEvent* event) {
    stopAutoScroll();
    setState(NoState);
    viewport()->update();
    const auto* data = dynamic_cast<const ObjectDrag*>(event->mimeData());
    const auto destination = targetAt(event->position().toPoint());
    if (!data || data->source != this || destination.isEmpty()) { event->ignore(); return; }
    if (move(data->ids, destination)) event->acceptProposedAction();
    else event->ignore();
}

bool HierarchyTree::move(const QStringList& ids, const QString& destination) {
    try { world_.moveObjects(ids, destination); return true; }
    catch (const std::exception& e) {
        if (world_.loadError) world_.loadError(QString::fromUtf8(e.what()));
        return false;
    }
}

void HierarchyTree::contextMenuEvent(QContextMenuEvent* event) {
    if (auto* item = itemAt(event->pos()); item && !item->isSelected()) setCurrentItem(item);
    const auto ids = objectIds(selectedItems());
    if (ids.isEmpty()) return;
    QMenu menu(this);
    auto* targets = menu.addMenu(tr("Move to Submap"));
    for (const auto& map : world_.segments()) {
        auto* action = targets->addAction(map.name);
        const bool different = std::any_of(ids.begin(), ids.end(), [&](const QString& id) { return world_.owner(id) != map.id; });
        action->setEnabled(different && world_.phase(map.id) != WorldDocument::Unloading);
        connect(action, &QAction::triggered, this, [this, ids, dest=map.id] { move(ids, dest); });
    }
    menu.exec(event->globalPos());
}
