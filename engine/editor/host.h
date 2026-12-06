#pragma once
#include "viewport.h"
#include "hierarchy_tree.h"
#include "submap_script.h"
#include <QLabel>
#include <QDockWidget>
#include <QMainWindow>
#include <QSettings>
#include <QTreeWidget>

class EditorHost final : public QMainWindow, public ToolContext {
public:
    EditorHost(QSettings& settings, const std::filesystem::path& maps);
    QDockWidget* addPanel(const QString& id, const QString& title, QWidget* content, Qt::DockWidgetArea area,
                          bool* restored = nullptr);
    ~EditorHost() override;
    void saveLayout();
    WorldDocument& worldDocument() { return doc_; }
    void runWorldScript(const QString& path);
    void tickWorld();
    bool scriptRunning() const { return bool(script_); }
    DocumentEdits& document() override { return doc_; }
    float gridStep() const override { return grid_; }
    void select(const QString& id, int face = -1) override;
    WorldViewport* viewport;
    QDockWidget *world, *hierarchy, *inspector, *assets;
    HierarchyTree* objects;
    bool restoredLayout = false, restoredAssets = false;
protected:
    void closeEvent(QCloseEvent*) override;
private:
    void loadTools();
    void refreshRecords(const QStringList& ids);
    void updateInspector();
    void setupMapFiles();
    void refreshSubmaps();
    void updateSubmapActions();
    bool saveChanges();
    bool saveFile(bool onlyActive=false);
    WorldDocument doc_;
    std::unique_ptr<SubmapScript> script_;
    QTreeWidget* submaps_ = nullptr;
    QAction *loadMap_ = nullptr, *editMap_ = nullptr, *unloadMap_ = nullptr, *removeMap_ = nullptr;
    QMap<QString,QTreeWidgetItem*> rows_;
    QString selection_;
    int face_ = -1;
    float grid_ = .5f;
    QLabel *name_, *type_, *guid_, *size_, *faceLabel_;
    QSettings& settings_;
    QMenu* panels_;
};

