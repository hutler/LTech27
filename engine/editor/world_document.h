
#pragma once
#include "editor_document.h"
#include "map_store.h"
#include <QUndoGroup>
#include <QSet>
#include <future>
#include <map>
#include <memory>

class WorldDocument final : public DocumentEdits {
public:
    enum Phase { Missing=-1, Unloaded, Loading, Ready, Unloading, Failed };
    WorldDocument();
    ~WorldDocument();
    Record record(const QString& id) const override;
    EditId beginEdit(const QString& label) override;
    bool write(EditId token,const QString& id,const Record& value) override;
    void commit(EditId token) override;
    void cancel(EditId token) override;
    void undo();
    void redo();
    const QUndoGroup& history() const { return history_; }
    void newWorld();
    void open(const QString& path);
    void save(const QString& path,bool onlyActive=false);
    QString add(const QString& name);
    void attach(const QString& path);
    void remove(QString id);
    void moveObjects(const QStringList& objects, const QString& destination);
    bool load(const QString& id,bool activateAfter=false);
    bool reload(const QString& id,bool discard=false);
    bool unload(const QString& id,bool fromScript=false);
    void tick();
    const auto& segments() const { return manifest_.segments; }
    QString path() const { return file_; }
    QString active() const { return active_; }
    QString owner(const QString& id) const { return owners_.value(id); }
    QString resolveName(const QString& nameOrId) const;
    Phase phase(const QString& id) const;
    bool modified(const QString& id) const;
    bool dirty() const;
    void reserve(const QString& id) { reserved_.insert(id); }
    std::function<void(const QStringList&)> changed;
    std::function<void()> stateChanged;
    std::function<void(const QString&)> loadError;
private:
    struct Move {
        QString destination;
        QMap<QString, QString> sources; // object GUID -> original submap
        QSet<QString> participants;
    };
    class MoveMarker;
    std::vector<std::shared_ptr<Move>> pendingMoves_;
    QMap<QString, QSet<QString>> saveTogether_;
    QSet<QString> removing_;
    void finishMove(const std::shared_ptr<Move>& move);
    void applyMove(const Move& move, bool forward);
    void stepHistory(bool forward);
    void finishPendingMoves();
    struct State {
        std::unique_ptr<EditorDocument> doc;
        QByteArray stamp;
        Phase phase=Unloaded;
        bool activateAfter=false;
        bool published=false;
        std::future<mapfile::Segment> reading;
        std::optional<mapfile::Segment> incoming;
        QSet<QString> visible;
        mapfile::Records::const_iterator cursor;
        bool integrating=false;
        Phase afterRemoval=Unloaded;
    };
    struct Attachment { QString relative; std::future<mapfile::Segment> data; };
    std::vector<Attachment> attachments_;
    mapfile::World manifest_;
    QString file_, active_;
    QUndoGroup history_;
    std::map<QString,State> states_;
    QMap<QString,QString> owners_;
    QSet<QString> reserved_;
    bool compositionDirty_=false;
    EditId token_=0,localToken_=0,serial_=0;
    const mapfile::Reference& ref(const QString& id) const;
    void reset();
    void notify();
    void setActive(const QString& id);
    void installDocument(const QString& id,mapfile::Records records);
    static void discardDocument(State& state);
    void startRead(const QString& id);
    void beginUnload(const QString& id);
};

