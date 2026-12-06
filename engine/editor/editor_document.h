#pragma once
#include "tool_api.h"
#include <QMap>
#include <QUndoStack>
#include <functional>

class EditorDocument final : public DocumentEdits {
public:
    Record record(const QString& id) const override;
    EditId beginEdit(const QString& label) override;
    bool write(EditId edit, const QString& id, const Record& value) override;
    void commit(EditId edit) override;
    void cancel(EditId edit) override;
    std::function<void(const QStringList&)> changed;
    const QUndoStack& history() const { return history_; }
    const auto& records() const { return records_; }
    auto takeRecords() { return std::move(records_); }
    QUndoStack& stack() { return history_; }
    void initialize(QMap<QString,QJsonObject> records) { records_=std::move(records); }
    void undo();
    void redo();
private:
    friend class WorldDocument;
    class Change;
    using Values = QMap<QString, Record>;
    void apply(const Values& values);
    QMap<QString,QJsonObject> records_;
    EditId active_ = 0, serial_ = 0;
    QString label_;
    Values before_;
    QUndoStack history_;
};

