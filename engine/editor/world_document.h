
#pragma once
#include "editor_document.h"
#include "map_store.h"
#include "document_worker.h"
#include <future>
#include <map>
#include <memory>

class WorldDocument final : public DocumentEdits {
public:
    enum Phase { Missing=-1, Unloaded, Loading, Ready, Unloading, Failed };
    using Reader = std::function<mapfile::Segment(const std::string&)>;
    explicit WorldDocument(Reader reader = mapfile::readSegment);
    ~WorldDocument();
    Record record(const std::string& id) const override;
    EditId beginEdit(const std::string& label) override;
    bool write(EditId token,const std::string& id,const Record& value) override;
    void commit(EditId token) override;
    void cancel(EditId token) override;
    void undo();
    void redo();
    const EditHistory& history() const;
    void newWorld();
    void open(const std::string& path);
    void save(const std::string& path,bool onlyActive=false);
    std::string add(const std::string& name);
    void attach(const std::string& path);
    void remove(std::string id);
    bool canMoveObjects(const ObjectIds& objects, const std::string& destination) const;
    void moveObjects(const ObjectIds& objects, const std::string& destination);
    bool load(const std::string& id,bool activateAfter=false);
    bool reload(const std::string& id,bool discard=false);
    bool unload(const std::string& id,bool fromScript=false);
    void tick();
    const auto& segments() const { return manifest_.segments; }
    std::string path() const { return file_; }
    std::string active() const { return active_; }
    std::string owner(const std::string& id) const { auto it = owners_.find(id); return it == owners_.end() ? std::string{} : it->second; }
    std::string resolveName(const std::string& nameOrId) const;
    Phase phase(const std::string& id) const;
    bool modified(const std::string& id) const;
    bool dirty() const;
    void reserve(const std::string& id) { reserved_.insert(id); }
    std::function<void(const ObjectIds&)> changed;
    std::function<void()> stateChanged;
    std::function<void(const std::string&)> loadError;
private:
    std::string moveError(const ObjectIds& objects, const std::string& destination, bool& changes) const;
    struct Move {
        std::string destination;
        std::map<std::string, std::string> sources; // object GUID -> original submap
        std::set<std::string> participants;
    };
    class MoveMarker;
    std::vector<std::shared_ptr<Move>> pendingMoves_;
    std::map<std::string, std::set<std::string>> saveTogether_;
    std::set<std::string> removing_;
    void finishMove(const std::shared_ptr<Move>& move);
    void applyMove(const Move& move, bool forward);
    void stepHistory(bool forward);
    void finishPendingMoves();
    struct State {
        std::unique_ptr<EditorDocument> doc;
        std::string stamp;
        Phase phase=Unloaded;
        bool activateAfter=false;
        bool published=false;
        std::future<mapfile::Segment> reading;
        std::optional<mapfile::Segment> incoming;
        std::set<std::string> visible;
        mapfile::Records::const_iterator cursor;
        bool integrating=false;
        Phase afterRemoval=Unloaded;
    };
    struct Attachment { std::string relative; std::future<mapfile::Segment> data; };
    std::vector<Attachment> attachments_;
    mapfile::World manifest_;
    std::string file_, active_;
    std::map<std::string,State> states_;
    std::map<std::string,std::string> owners_;
    std::set<std::string> reserved_;
    bool compositionDirty_=false;
    EditId token_=0,localToken_=0,serial_=0;
    const mapfile::Reference& ref(const std::string& id) const;
    void reset();
    void notify();
    void setActive(const std::string& id);
    void installDocument(const std::string& id,mapfile::Records records);
    Reader reader_;
    DocumentWorker worker_;
    std::future<mapfile::Segment> readAsync(const std::string& path,const std::string& expected={},bool metadataOnly=false);
    void releaseRecords(mapfile::Records records);
    void discardDocument(State& state);
    void startRead(const std::string& id);
    void beginUnload(const std::string& id);
};

