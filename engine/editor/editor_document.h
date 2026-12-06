#pragma once
#include "document_edits.h"
#include "edit_history.h"
#include <functional>

class EditorDocument final : public DocumentEdits {
public:
    Record record(const std::string& id) const override;
    EditId beginEdit(const std::string& label) override;
    bool write(EditId edit, const std::string& id, const Record& value) override;
    void commit(EditId edit) override;
    void cancel(EditId edit) override;
    std::function<void(const ObjectIds&)> changed;
    const EditHistory& history() const { return history_; }
    const auto& records() const { return records_; }
    auto takeRecords() { return std::move(records_); }
    EditHistory& stack() { return history_; }
    void initialize(std::map<std::string,Json> records) { records_=std::move(records); }
    void undo();
    void redo();
private:
    friend class WorldDocument;
    class Change;
    using Values = std::map<std::string, Record>;
    void apply(const Values& values);
    std::map<std::string,Json> records_;
    EditId active_ = 0, serial_ = 0;
    std::string label_;
    Values before_;
    EditHistory history_;
};

