#include "dock_check.h"
#include "brush_check.h"
#include <QApplication>
#include <QDir>
#include <QTimer>
#include <QStandardPaths>
#include <QScreen>
#include <QMessageBox>
#include <optional>
#include <cstdio>

void checkSubmapManager(EditorHost&, const QString&);

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("LTech27");
    app.setApplicationName("WorldEditor");
    const auto args = app.arguments();
    const auto bin = std::filesystem::path(QCoreApplication::applicationDirPath().toStdWString());
    const bool manage = args.size() == 3 && args[1] == "--check-submaps";
    const bool check = manage || (args.size() == 3 && (args[1] == "--check-save" || args[1] == "--check-restore" || args[1] == "--check-brush" || args[1]=="--check-map-write" || args[1]=="--check-map-read"));
    const bool openWorld=(args.size()==3 || args.size()==5) && args[1]=="--world" && (args.size()==3 || args[3]=="--script");
    if (args.size() > 1 && !check && !openWorld) return 2;
    const auto work = check ? args[2] : QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (!QDir().mkpath(work)) return 1;
    QSettings settings(QDir(work).filePath("layout.ini"), QSettings::IniFormat);
    EditorHost host(settings, bin/"maps");
    if (openWorld) {
        try {
            host.worldDocument().open(args[2]);
            if (args.size()==5) host.runWorldScript(args[4]);
        } catch (const std::exception& e) { QMessageBox::warning(&host,"Open World",QString::fromUtf8(e.what())); return 1; }
    }
    std::optional<DockCheck> test;
    std::optional<BrushCheck> brushCheck;
    if (check) {
        if (args[1] == "--check-brush") brushCheck.emplace(work);
        else if (args[1].startsWith("--check-map-")) brushCheck.emplace(work,args[1].mid(12));
        else if (!manage) test.emplace(args[1] == "--check-restore", work);
        std::printf("monitors=%d\n", int(app.screens().size()));
        std::fflush(stdout);
        QTimer::singleShot(65000, &app, [&]{app.exit(1);});
    }
    QTimer loop;
    loop.setTimerType(Qt::PreciseTimer);
    bool sceneReady=false;
    QObject::connect(&loop, &QTimer::timeout, &host, [&] {
        try {
            if (sceneReady) host.tickWorld();
            if (host.viewport->renderFrame()) {
                sceneReady=true;
                if (manage) { loop.stop(); checkSubmapManager(host, work); app.exit(0); }
                if ((test && test->advance(host)) || (brushCheck && brushCheck->advance(host))) app.exit(0);
            }
        } catch (const std::exception& e) {
            loop.stop();
            std::fprintf(stderr, "%s\n", e.what());
            if (!check) QMessageBox::critical(&host, QObject::tr("Viewport"), QString::fromUtf8(e.what()));
            app.exit(1);
        }
    });
    host.show();
    loop.start(16);
    return app.exec();
}

