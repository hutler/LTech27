#include "editor_document.h"
#include <QCoreApplication>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool ok,const char* message) { if (!ok) throw std::runtime_error(message); }
void checkHistory() {
    EditorDocument doc;
    DocumentEdits& api = doc;
    QStringList lastBatch;
    doc.changed = [&](const QStringList& ids) { lastBatch = ids; };
    // Two independent tool clients use only the public ID / record API.
    const QJsonObject brush{{"type","example.box"},{"length",1}};
    const QJsonObject light{{"type","example.light"},{"intensity",3}};
    const auto create = api.beginEdit("Geometry: place pair");
    require(create && api.write(create,"box",brush) && api.write(create,"lamp",light),"place transaction failed");
    require(!api.beginEdit("Competing gesture") && !api.write(create+1,"box",{}),"overlapping writer allowed");
    api.commit(create);
    require(!api.write(create,"box",{}) && doc.history().count()==1,"stale writer or wrong history count");

    auto painted = brush;
    painted["material"] = "steel";
    {
        const auto paint = api.beginEdit("Materials: paint and remove light");
        auto preview = brush;
        preview["material"] = "stone";
        api.write(paint,"box",preview);
        api.write(paint,"box",painted);
        api.write(paint,"lamp",{});
        api.commit(paint);
    }
    require(doc.history().count()==2 && api.record("box")==Record{painted} && !api.record("lamp"),"batch not applied");
    doc.undo();
    require(lastBatch==QStringList{"box","lamp"} && api.record("box")==Record{brush} && api.record("lamp")==Record{light},
            "undo did not restore both records");
    doc.undo();
    require(!api.record("box") && !api.record("lamp"),"creation not undone");
    doc.redo();
    doc.redo();
    require(api.record("box")==Record{painted} && !api.record("lamp"),"redo did not replay both authors");
    doc.undo();
    {
        ScopedEdit transientTool;
        require(transientTool.begin(api,"Abandoned tool"),"could not start scoped transaction");
        transientTool.write("lamp",{});
    }
    require(api.record("lamp")==Record{light} && doc.history().canRedo(),"lost preview after tool destruction");
    const auto aborted = api.beginEdit("Cancelled preview");
    api.write(aborted,"box",{});
    api.cancel(aborted);
    require(api.record("box")==Record{brush} && doc.history().canRedo(),"cancel destroyed redo");
    const auto empty = api.beginEdit("No net change");
    api.write(empty,"lamp",{});
    api.write(empty,"lamp",light);
    api.commit(empty);
    require(doc.history().count()==2 && doc.history().canRedo(),"empty gesture entered history");
    const auto branch = api.beginEdit("Lighting: dim");
    api.write(branch,"lamp",QJsonObject{{"intensity",1}});
    api.commit(branch);
    require(!doc.history().canRedo() && doc.history().undoText()=="Lighting: dim","redo branch retained");
    EditorDocument other;
    ScopedEdit separate;
    require(separate.begin(other,"Second map"),"second document could not start a transaction");
    separate.write("box",light);
    separate.commit();
    other.undo();
    require(!other.record("box") && api.record("box")==Record{brush},"undo leaked between documents");
}
}
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try { checkHistory(); std::puts("Two authors, atomic batches, stale tokens, cancel, undo/redo and branching passed"); }
    catch (const std::exception& e) { std::fprintf(stderr,"%s\n",e.what()); return 1; }
}

