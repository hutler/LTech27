#include "host.h"
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QToolBar>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QVBoxLayout>

void EditorHost::setupMapFiles() {
    auto* file=new QMenu(tr("File"),this);
    menuBar()->insertMenu(menuBar()->actions().first(),file);
    auto guarded=[this](auto fn) {
        return [this,fn] {
            try { fn(); }
            catch (const std::exception& e) { QMessageBox::warning(this,tr("Map"),QString::fromUtf8(e.what())); }
        };
    };
    file->addAction(tr("New World"),QKeySequence::New,guarded([this] {
        viewport->cancelGesture(); if (!saveChanges()) return;
        script_.reset(); doc_.newWorld();
    }));
    file->addAction(tr("Open World…"),QKeySequence::Open,guarded([this] {
        const auto path=QFileDialog::getOpenFileName(this,tr("Open World"),doc_.path(),tr("LTech World (*.ltmap)"));
        if (path.isEmpty()) return;
        viewport->cancelGesture(); if (!saveChanges()) return;
        doc_.open(path); script_.reset();
    }));
    file->addAction(tr("Save World"),QKeySequence::Save,[this]{saveFile();});
    file->addAction(tr("Save Active Submap"),[this]{saveFile(true);});
    auto* tools=menuBar()->addMenu(tr("Submaps"));
    auto* panel=new QWidget;
    auto* layout=new QVBoxLayout(panel);
    layout->setContentsMargins(2,2,2,2);
    auto* bar = new QToolBar(panel);
    bar->setObjectName("submaps.toolbar");
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    layout->addWidget(bar);
    const auto button = [tools,bar](QString label, QString id, auto handler) {
        auto* action = tools->addAction(label, handler);
        action->setObjectName("submaps." + id);
        bar->addAction(action);
        return action;
    };
    submaps_=new QTreeWidget;
    submaps_->setObjectName("submaps.list");
    submaps_->setHeaderLabels({tr("Submap"),tr("State")});
    layout->addWidget(submaps_);
    const auto selected=[this] {
        auto* item=submaps_->currentItem();
        return item ? item->data(0,Qt::UserRole).toString() : QString();
    };
    auto edit=guarded([this,selected] {
        viewport->cancelGesture();
        if (!doc_.load(selected(),true)) statusBar()->showMessage(tr("Submap is unavailable"),4000);
    });
    connect(submaps_,&QTreeWidget::itemDoubleClicked,this,[edit](auto*,int){edit();});
    addPanel("world.submaps",tr("Submaps"),panel,Qt::BottomDockWidgetArea);
    button(tr("New…"),"new",guarded([this] {
        const auto name=QInputDialog::getText(this,tr("New Submap"),tr("Name"));
        if (name.isEmpty()) return;
        const auto id = doc_.add(name);
        for (int i=0; i<submaps_->topLevelItemCount(); ++i) {
            auto* item = submaps_->topLevelItem(i);
            if (item->data(0,Qt::UserRole)==id) submaps_->setCurrentItem(item);
        }
    }));
    button(tr("Attach…"),"attach",guarded([this] {
        if (doc_.path().isEmpty() && !saveFile()) return;
        const auto path=QFileDialog::getOpenFileName(this,tr("Attach Submap"),QFileInfo(doc_.path()).absolutePath(),tr("Submap (*.ltsegment)"));
        if (!path.isEmpty()) doc_.attach(path);
    }));
    removeMap_ = button(tr("Remove"),"remove",guarded([this,selected] {
        const auto id = selected();
        viewport->cancelGesture();
        if (doc_.modified(id)) {
            if (QMessageBox::question(this,tr("Remove Submap"),tr("Save changes before removing this submap from the world?"),
                    QMessageBox::Save|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Save || !saveFile()) return;
        }
        doc_.remove(id);
    }));
    removeMap_->setToolTip(tr("Remove the submap from this world. Its saved file can be attached again."));
    bar->addSeparator();
    loadMap_ = button(tr("Load"),"load",guarded([this,selected] {
        if (!doc_.load(selected())) statusBar()->showMessage(tr("Submap is unavailable"),4000);
    }));
    unloadMap_ = button(tr("Unload"),"unload",guarded([this,selected] {
        viewport->cancelGesture();
        const auto id=selected();
        if (doc_.unload(id)) return;
        if (QMessageBox::question(this,tr("Unload Submap"),tr("Save changes before unloading this submap?"),
                QMessageBox::Save|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Save && saveFile())
            doc_.unload(id);
    }));
    editMap_ = button(tr("Edit"),"edit",edit);
    editMap_->setToolTip(tr("Load this submap and make it active for editing"));
    connect(submaps_,&QTreeWidget::currentItemChanged,this,[this]{updateSubmapActions();});
    tools->addAction(tr("Reload Selected from Disk"),guarded([this,selected] {
        const auto id=selected();
        if (id.isEmpty()) return;
        const bool dirty=doc_.modified(id);
        if (dirty && QMessageBox::question(this,tr("Reload Submap"),tr("Discard local edits to this submap?"),
            QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Discard) return;
        if (!doc_.reload(id,dirty)) statusBar()->showMessage(tr("Load and save the submap before reloading it"),5000);
    }));
    tools->addSeparator();
    tools->addAction(tr("Run World Script…"),guarded([this] {
        const auto path=QFileDialog::getOpenFileName(this,tr("World Script"),QFileInfo(doc_.path()).absolutePath(),tr("daScript (*.das)"));
        if (!path.isEmpty()) runWorldScript(path);
    }));
    tools->addAction(tr("Stop World Script"),[this]{script_.reset();});
    doc_.stateChanged=[this]{refreshSubmaps();};
    doc_.loadError=[this](const QString& error){statusBar()->showMessage(error); qWarning("%s",qPrintable(error));};
    refreshSubmaps();
}
void EditorHost::refreshSubmaps() {
    objects->syncSubmaps();
    const QSignalBlocker blocked(submaps_);
    const auto selected=submaps_->currentItem() ? submaps_->currentItem()->data(0,Qt::UserRole).toString() : doc_.active();
    submaps_->clear();
    const QStringList states{tr("Unloaded"),tr("Loading"),tr("Loaded"),tr("Unloading"),tr("Error")};
    for (const auto& r:doc_.segments()) {
        auto label=r.name+(doc_.modified(r.id) ? " *" : "");
        auto status=r.id==doc_.active() && doc_.phase(r.id)==WorldDocument::Ready ? tr("Editing") : states.at(doc_.phase(r.id));
        auto* item=new QTreeWidgetItem(submaps_,{label,status});
        item->setData(0,Qt::UserRole,r.id); item->setToolTip(0,r.file);
        if (r.id==selected) submaps_->setCurrentItem(item);
    }
    if (!submaps_->currentItem()) {
        for (int i=0; i<submaps_->topLevelItemCount(); ++i) {
            auto* item=submaps_->topLevelItem(i);
            if (item->data(0,Qt::UserRole)==doc_.active()) submaps_->setCurrentItem(item);
        }
        if (!submaps_->currentItem()) submaps_->setCurrentItem(submaps_->topLevelItem(0));
    }
    updateSubmapActions();
    const auto name=doc_.path().isEmpty() ? tr("Untitled") : QFileInfo(doc_.path()).fileName();
    setWindowTitle(tr("%1[*] | LTech27 World Editor").arg(name)); setWindowModified(doc_.dirty());
}
void EditorHost::updateSubmapActions() {
    const auto* item = submaps_->currentItem();
    const auto id = item ? item->data(0,Qt::UserRole).toString() : QString();
    const auto phase = doc_.phase(id);
    loadMap_->setEnabled(phase==WorldDocument::Unloaded || phase==WorldDocument::Failed);
    editMap_->setEnabled(phase!=WorldDocument::Missing && phase!=WorldDocument::Unloading && id!=doc_.active());
    unloadMap_->setEnabled(phase==WorldDocument::Ready || phase==WorldDocument::Loading);
    removeMap_->setEnabled(item && doc_.segments().size()>1);
}
bool EditorHost::saveFile(bool onlyActive) {
    auto path=doc_.path();
    if (path.isEmpty()) path=QFileDialog::getSaveFileName(this,tr("Save World"),{},tr("LTech World (*.ltmap)"));
    if (path.isEmpty()) return false;
    try { doc_.save(path,onlyActive); return true; }
    catch (const std::exception& e) { QMessageBox::warning(this,tr("Save World"),QString::fromUtf8(e.what())); return false; }
}
bool EditorHost::saveChanges() {
    if (!doc_.dirty()) return true;
    const auto answer=QMessageBox::question(this,tr("Unsaved Map"),tr("Save changes to the current world?"),
        QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    return answer==QMessageBox::Discard || (answer==QMessageBox::Save && saveFile());
}
void EditorHost::runWorldScript(const QString& path) { script_=std::make_unique<SubmapScript>(path); }
void EditorHost::tickWorld() {
    doc_.tick();
    if (!script_) return;
    try { if (!script_->tick(doc_)) script_.reset(); }
    catch (const std::exception& e) { script_.reset(); statusBar()->showMessage(QString::fromUtf8(e.what())); }
}

