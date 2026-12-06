#include "host.h"
#include "box_record.h"
#include <QActionGroup>
#include <QComboBox>
#include <QCoreApplication>
#include <QPluginLoader>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QToolBar>
#include <QCloseEvent>
#include <QDir>
#include <QFormLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>

EditorHost::EditorHost(QSettings& settings, const std::filesystem::path& maps) : settings_(settings) {
    setWindowTitle("LTech27 | World Editor");
    resize(1120, 720);
    setDockOptions(AllowNestedDocks | AllowTabbedDocks | GroupedDragging);
    panels_ = menuBar()->addMenu(tr("Panels"));
    viewport = new WorldViewport(maps/"test-room.wiscene");
    viewport->setToolTip(tr("Right-drag to look. WASD to move."));
    world = addPanel("world.viewport", tr("Perspective"), viewport, Qt::LeftDockWidgetArea);
    objects = new HierarchyTree(doc_);
    hierarchy = addPanel("scene.hierarchy", tr("Hierarchy"), objects, Qt::RightDockWidgetArea);
    auto* properties = new QWidget;
    auto* form = new QFormLayout(properties);
    name_ = new QLabel;
    type_ = new QLabel;
    guid_ = new QLabel;
    size_ = new QLabel;
    faceLabel_ = new QLabel;
    size_->setObjectName("inspector.dimensions");
    faceLabel_->setObjectName("inspector.face");
    guid_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    guid_->setWordWrap(true);
    form->addRow(tr("Name"), name_);
    form->addRow(tr("Class"), type_);
    form->addRow(tr("GUID"), guid_);
    form->addRow(tr("Size X × Y × Z (m)"), size_);
    form->addRow(tr("Face"), faceLabel_);
    inspector = addPanel("scene.inspector", tr("Inspector"), properties, Qt::RightDockWidgetArea);
    connect(objects, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        viewport->cancelGesture();
        const auto id = item ? item->data(0,Qt::UserRole).toString() : QString();
        selection_ = id;
        face_ = -1;
        viewport->scene().highlight(id.toStdString(),face_);
        updateInspector();
    });
    doc_.changed = [this](const QStringList& ids) { refreshRecords(ids); };
    viewport->canEditHit = [this](const QString& id) {
        const auto owner = doc_.owner(id);
        if (doc_.phase(doc_.active())==WorldDocument::Ready && (owner.isEmpty() || owner==doc_.active())) return true;
        if (!owner.isEmpty()) select(id);
        statusBar()->showMessage(tr("Select the submap in Submaps and choose Edit."),5000);
        return false;
    };
    viewport->sceneLoaded = [this](const std::vector<EditorObject>& entries) {
        for (const auto& entry : entries) {
            auto* item = new QTreeWidgetItem(objects->baseScene(), {QString::fromStdString(entry.name), QString::fromStdString(entry.type)});
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            const auto id = QString::fromStdString(entry.guid);
            item->setData(0,Qt::UserRole,id);
            rows_.insert(id,item);
            doc_.reserve(id);
        }
        objects->resizeColumnToContents(0);
        objects->setCurrentItem(objects->baseScene()->child(0));
    };
    resizeDocks({world, hierarchy}, {820, 300}, Qt::Horizontal);
    loadTools();
    setupMapFiles();
    restoreGeometry(settings_.value("geometry").toByteArray());
    const auto state = settings_.value("layout").toByteArray();
    if (!state.isEmpty()) restoredLayout = restoreState(state, 1);

    // Independent tools can register after the host has restored its window.
    auto* files = new QListWidget;
    files->addItems(QDir(QString::fromStdWString(maps.wstring())).entryList({"*.wiscene"}, QDir::Files));
    assets = addPanel("assets.browser", tr("Maps"), files, Qt::BottomDockWidgetArea, &restoredAssets);
    if (!restoredLayout) resizeDocks({world, assets}, {510, 120}, Qt::Vertical);
}

QDockWidget* EditorHost::addPanel(const QString& id, const QString& title, QWidget* content, Qt::DockWidgetArea area, bool* restored) {
    auto* dock = new QDockWidget(title, this);
    dock->setObjectName(id);
    dock->setWidget(content);
    const bool placed = restoredLayout && restoreDockWidget(dock);
    if (!placed) addDockWidget(area, dock);
    if (restored) *restored = placed;
    panels_->addAction(dock->toggleViewAction());
    return dock;
}
void EditorHost::saveLayout() {
    settings_.setValue("geometry", saveGeometry());
    settings_.setValue("layout", saveState(1));
    settings_.sync();
}
void EditorHost::closeEvent(QCloseEvent* event) {
    viewport->cancelGesture();
    if (!saveChanges()) { event->ignore(); return; }
    saveLayout(); QMainWindow::closeEvent(event);
}
EditorHost::~EditorHost() {
    viewport->setTool(nullptr,nullptr);
    disconnect(objects,nullptr,this,nullptr);
}
void EditorHost::loadTools() {
    auto* edit = menuBar()->addMenu(tr("Edit"));
    auto* undo = edit->addAction(tr("Undo"));
    auto* redo = edit->addAction(tr("Redo"));
    undo->setShortcuts(QKeySequence::Undo);
    redo->setShortcuts(QKeySequence::Redo);
    for (auto action : {undo,redo}) {
        action->setShortcutContext(Qt::ApplicationShortcut);
        addAction(action);
    }
    connect(undo,&QAction::triggered,this,[this] { if (!viewport->cancelGesture()) doc_.undo(); });
    connect(redo,&QAction::triggered,this,[this] { doc_.redo(); });
    auto label = [](QAction* action,const QString& verb,const QString& command) {
        action->setText(command.isEmpty() ? verb : verb + " " + command);
    };
    connect(&doc_.history(),&QUndoGroup::undoTextChanged,this,[=](const QString& text){ label(undo,tr("Undo"),text); });
    connect(&doc_.history(),&QUndoGroup::redoTextChanged,this,[=](const QString& text){ label(redo,tr("Redo"),text); });
    connect(&doc_.history(),&QUndoGroup::canRedoChanged,redo,&QAction::setEnabled);
    redo->setEnabled(false);

    auto* bar = addToolBar(tr("World tools"));
    bar->setObjectName("world.tools");
    auto* group = new QActionGroup(this);
    auto* navigate = bar->addAction(tr("Navigate"));
    navigate->setCheckable(true);
    group->addAction(navigate);
    connect(navigate,&QAction::triggered,this,[this] {
        viewport->setTool(nullptr,nullptr);
        viewport->scene().showGrid(0);
        statusBar()->showMessage(tr("Right-drag to look. WASD to move."));
    });
    navigate->trigger();
    const QDir plugins(QCoreApplication::applicationDirPath()+"/editor-plugins");
    for (const auto& file : plugins.entryList(QDir::Files,QDir::Name)) {
        auto path = plugins.absoluteFilePath(file);
        if (!QLibrary::isLibrary(path)) continue;
        auto* loader = new QPluginLoader(path,this);
        if (loader->metaData().value("IID").toString() != LTECH_VIEWPORT_TOOL_IID) continue;
        auto* tool = qobject_cast<ViewportTool*>(loader->instance());
        if (!tool) { qWarning() << path << loader->errorString(); continue; }
        auto* action = bar->addAction(tool->title());
        action->setCheckable(true);
        group->addAction(action);
        connect(action,&QAction::triggered,this,[this,tool] {
            viewport->setTool(tool,this);
            viewport->scene().showGrid(grid_);
            statusBar()->showMessage(tool->hint());
        });
        if (navigate->isChecked()) action->trigger();
    }
    bar->addSeparator();
    bar->addWidget(new QLabel(tr("Grid ")));
    auto* spacing = new QComboBox;
    for (double step : {.25,.5,1.,2.}) spacing->addItem(tr("%1 m").arg(step),step);
    spacing->setCurrentIndex(1);
    bar->addWidget(spacing);
    connect(spacing,&QComboBox::currentIndexChanged,this,[this,spacing,navigate](int index) {
        viewport->cancelGesture();
        grid_ = float(spacing->itemData(index).toDouble());
        viewport->scene().showGrid(navigate->isChecked() ? 0 : grid_);
    });
}
void EditorHost::refreshRecords(const QStringList& ids) {
    const QSignalBlocker blocked(objects);
    for (const QString& id : ids) {
        const auto value = doc_.record(id);
        viewport->scene().putBox(id.toStdString(),boxGeometry(value));
        if (value) {
            auto*& item = rows_[id];
            auto* folder = objects->submap(doc_.owner(id));
            if (!item) {
                item = new QTreeWidgetItem(folder);
                item->setData(0,Qt::UserRole,id);
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            } else if (item->parent() != folder) {
                const bool selected = item->isSelected();
                item->parent()->removeChild(item);
                folder->addChild(item);
                folder->setExpanded(true);
                if (selection_ == id) objects->setCurrentItem(item,0,QItemSelectionModel::NoUpdate);
                item->setSelected(selected);
            }
            item->setText(0,value->value("name").toString());
            item->setText(1,value->value("type").toString());
        } else {
            delete rows_.take(id);
            if (id == selection_) select({},-1);
        }
    }
    updateInspector();
}
void EditorHost::select(const QString& id,int face) {
    const QSignalBlocker blocked(objects);
    selection_ = id;
    face_ = face;
    objects->setCurrentItem(rows_.value(id));
    viewport->scene().highlight(id.toStdString(),face);
    updateInspector();
}
void EditorHost::updateInspector() {
    auto* item = rows_.value(selection_);
    name_->setText(item ? item->text(0) : QString());
    type_->setText(item ? item->text(1) : QString());
    guid_->setText(selection_);
    const auto box = boxGeometry(doc_.record(selection_));
    const auto form = static_cast<QFormLayout*>(size_->parentWidget()->layout());
    form->setRowVisible(size_,bool(box));
    form->setRowVisible(faceLabel_,bool(box));
    if (box) {
        QStringList dimensions;
        for (int i=0;i<3;++i) dimensions << QString::number(box->high[i]-box->low[i],'f',2);
        size_->setText(dimensions.join(" × "));
    } else size_->clear();
    const QStringList faces{"−X","+X","−Y","+Y","−Z","+Z"};
    faceLabel_->setText(face_>=0 && face_<6 ? faces[face_] : QString());
}

