#include "brush_check.h"
#include "box_record.h"
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QUuid>
#include <QMouseEvent>
#include <QKeyEvent>
#include <stdexcept>

namespace {
const QString westBrush = "e67ca9c8-4cf5-4851-a2a9-52108518c423";
void require(bool value,const char* error) { if (!value) throw std::runtime_error(error); }
void pointer(WorldViewport& view,QEvent::Type type,const std::array<float,3>& world) {
    const auto at = view.project(world);
    require(view.rect().contains(at.toPoint()), "test gesture outside viewport");
    const bool move = type == QEvent::MouseMove;
    const bool up = type == QEvent::MouseButtonRelease;
    QMouseEvent event(type,at,view.mapToGlobal(at),move ? Qt::NoButton : Qt::LeftButton,
                      up ? Qt::NoButton : Qt::LeftButton,Qt::NoModifier);
    QApplication::sendEvent(&view,&event);
}
void key(WorldViewport& view,int code,Qt::KeyboardModifiers mods) {
    for (auto type : {QEvent::KeyPress,QEvent::KeyRelease}) {
        QKeyEvent event(type,code,mods);
        QApplication::sendEvent(&view,&event);
    }
}
}
bool BrushCheck::advance(EditorHost& host) {
    auto& world=host.worldDocument();
    const auto file=QDir(directory_).filePath("BrushRoom.ltmap");
    const auto identity=QDir(directory_).filePath("expected-guid.txt");
    if (mode_=="read" && frames_==0) world.open(file);
    if (++frames_ % 6 && !scriptStarted_) return false;
    auto& view = *host.viewport;
    auto* size = host.findChild<QLabel*>("inspector.dimensions");
    auto* face = host.findChild<QLabel*>("inspector.face");
    const std::array<float,3> start{1.06f,0,-2.57f}, end{2.07f,0,-1.55f};
    const std::array<float,3> top{1.5f,1,-2}, raised{1.5f,1.56f,-2};
    const std::array<float,3> front{1.5f,.5f,-2.5f}, pulled{1.5f,.5f,-3.04f};
    const QString original = "1.00 × 1.00 × 1.00";
    auto verifyBounds = [&](std::array<float,3> low,std::array<float,3> high) {
        const auto box = boxGeometry(host.document().record(id_));
        require(box && box->low==low && box->high==high,"bounds or stationary opposite face changed");
    };
    if (mode_=="read") {
        if (world.phase(world.segments().front().id)!=WorldDocument::Ready) return false;
        if (scriptStarted_) {
            const auto at = view.project({1.5f,2.25f,-2});
            const auto hit = view.scene().ray(float(at.x()/view.width()),float(at.y()/view.height()),true);
            if (world.record(westBrush)) {
                require(hit.object==westBrush.toStdString(),"streamed brush missing in Wicked");
                westSeen_=true;
            }
            if (!westSeen_ || world.phase(world.resolveName("West"))!=WorldDocument::Unloaded) {
                require(host.scriptRunning(),"script ended before streaming the West mesh");
                return false;
            }
            require(hit.ready && hit.object!=westBrush.toStdString() && !world.record(westBrush),"unloaded mesh still present");
            verifyBounds({1,0,-2.5f},{2,1.5f,-1.5f});
            std::printf("West brush streamed into and out of Wicked by daScript\n");
            return true;
        }
        if (id_.isEmpty()) {
            QFile f(identity); require(f.open(QIODevice::ReadOnly),"missing saved identity");
            id_=QString::fromUtf8(f.readAll());
        }
        require(!QUuid(id_).isNull(),"invalid brush GUID");
        verifyBounds({1,0,-2.5f},{2,1.5f,-1.5f});
        host.select(id_,3);
        require(size->text()=="1.00 × 1.50 × 1.00","reopened inspector dimensions differ");
        const auto p=view.project({1.5f,1.5f,-2});
        const auto hit=view.scene().ray(float(p.x()/view.width()),float(p.y()/view.height()),true);
        require(hit.object==id_.toStdString() && std::abs(hit.position[1]-1.5f)<.03f,"reopened brush mesh differs");
        require(world.phase(world.resolveName("West"))==WorldDocument::Unloaded,"unused submap unexpectedly loaded");
        require(view.capture(QDir(directory_).filePath("reopened.png")),"could not capture reopened map");
        std::printf("Restored %s center=(1.5,0.75,-2) size=(1,1.5,1)\n",qPrintable(id_));
        host.runWorldScript(QDir(directory_).filePath("stream_west.das"));
        scriptStarted_=true;
        return false;
    }
    switch (frames_/6) {
    case 1:
        host.activateWindow();
        view.setFocus();
        initialRows_ = host.objects->submap(world.active())->childCount();
        pointer(view,QEvent::MouseButtonPress,start);
        pointer(view,QEvent::MouseMove,end);
        require(size && size->text()==original,"grid dimensions absent during creation");
        pointer(view,QEvent::MouseButtonRelease,end);
        require(host.objects->submap(world.active())->childCount()==initialRows_+1,"brush missing from hierarchy");
        id_ = host.objects->currentItem()->data(0,Qt::UserRole).toString();
        verifyBounds({1,0,-2.5f},{2,1,-1.5f});
        break;
    case 2:
        require(view.capture(QDir(directory_).filePath("created.png")),"capture creation failed");
        pointer(view,QEvent::MouseButtonPress,top);
        require(face && face->text()=="+Y","top face not picked from Wicked mesh");
        pointer(view,QEvent::MouseMove,{1.5f,1.97f,-2});
        pointer(view,QEvent::MouseMove,raised);
        verifyBounds({1,0,-2.5f},{2,1.5f,-1.5f});
        require(size->text()=="1.00 × 1.50 × 1.00","inspector did not follow face preview");
        pointer(view,QEvent::MouseButtonRelease,raised);
        break;
    case 3: {
        const auto p = view.project({1.5f,1.5f,-2});
        const auto hit = view.scene().ray(float(p.x()/view.width()),float(p.y()/view.height()),true);
        require(hit.object==id_.toStdString() && std::abs(hit.position[1]-1.5f)<.03f,"render mesh did not resize");
        require(view.capture(QDir(directory_).filePath("raised.png")),"capture extrusion failed");
        if (mode_=="write") {
            world.add("West");
            ScopedEdit secondary;
            require(secondary.begin(world,"Place West prop"),"cannot edit West submap");
            secondary.write("west-lamp",QJsonObject{{"type","example.light"},{"name","West lamp"},{"intensity",3}});
            require(secondary.write(westBrush,withBounds({{"type","BoxBrush"},{"name","West ledge"}},
                        {{1,1.75f,-2.5f},{2,2.25f,-1.5f}})),"cannot place West brush");
            secondary.commit();
            world.save(file);
            QFile f(identity); require(f.open(QIODevice::WriteOnly) && f.write(id_.toUtf8())==id_.toUtf8().size(),"failed recording GUID");
            return true;
        }
        // A separate inspector client edits the same document after the tool finishes.
        ScopedEdit properties;
        require(properties.begin(host.document(),"Inspector: rename brush"),"inspector could not start edit");
        auto renamed = *host.document().record(id_);
        renamed["name"] = "Stair block";
        properties.write(id_,renamed);
        properties.commit();
        require(host.objects->currentItem()->text(0)=="Stair block","inspector edit missing in hierarchy");
        key(view,Qt::Key_Z,Qt::ControlModifier);
        require(host.objects->currentItem()->text(0)=="Box Brush" && size->text()=="1.00 × 1.50 × 1.00",
                "Ctrl+Z crossed plugin history order");
        key(view,Qt::Key_Z,Qt::ControlModifier);
        require(size->text()==original,"Ctrl+Z did not restore inspector");
        verifyBounds({1,0,-2.5f},{2,1,-1.5f});
        break;
    }
    case 4:
        pointer(view,QEvent::MouseButtonPress,front);
        require(face->text()=="−Z","front face not selected");
        pointer(view,QEvent::MouseMove,pulled);
        verifyBounds({1,0,-3},{2,1,-1.5f});
        key(view,Qt::Key_Escape,Qt::NoModifier);
        pointer(view,QEvent::MouseButtonRelease,pulled);
        verifyBounds({1,0,-2.5f},{2,1,-1.5f});
        key(view,Qt::Key_Z,Qt::ControlModifier);
        require(!host.document().record(id_) && host.objects->submap(world.active())->childCount()==initialRows_,
                "undo creation left an orphan or preview added history");
        key(view,Qt::Key_Y,Qt::ControlModifier);
        require(host.document().record(id_).has_value(), "redo did not restore same ID");
        return true;
    }
    return false;
}

