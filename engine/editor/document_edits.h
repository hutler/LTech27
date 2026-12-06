#pragma once
#include "json.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

using Json = nlohmann::json;
using ObjectIds = std::vector<std::string>;

// Host-owned document. An absent value removes the record. A transaction ID belongs
// to one open gesture in this document and expires on commit or cancellation.
using EditId = std::uint64_t;
using Record = std::optional<Json>;
class DocumentEdits {
public:
    virtual ~DocumentEdits() = default;
    virtual Record record(const std::string& id) const = 0;
    virtual EditId beginEdit(const std::string& label) = 0;
    virtual bool write(EditId edit, const std::string& id, const Record& value) = 0;
    virtual void commit(EditId edit) = 0;
    virtual void cancel(EditId edit) = 0;
};

// A plugin can keep this guard for a gesture or use it on the stack for a command.
// Destruction rolls back an unfinished preview while the document is still alive.
class ScopedEdit final {
public:
    ScopedEdit() = default;
    ScopedEdit(const ScopedEdit&) = delete;
    ScopedEdit& operator=(const ScopedEdit&) = delete;
    ~ScopedEdit() { cancel(); }
    explicit operator bool() const { return document_ != nullptr; }
    bool begin(DocumentEdits& document,const std::string& label) {
        if (document_) return false;
        id_ = document.beginEdit(label);
        if (id_) document_ = &document;
        return id_ != 0;
    }
    bool write(const std::string& id,const Record& value) {
        return document_ && document_->write(id_,id,value);
    }
    void commit() { if (document_) document_->commit(id_); document_ = nullptr; }
    void cancel() { if (document_) document_->cancel(id_); document_ = nullptr; }
private:
    DocumentEdits* document_ = nullptr;
    EditId id_ = 0;
};
