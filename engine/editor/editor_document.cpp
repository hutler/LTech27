#include "editor_document.h"

class EditorDocument::Change final : public QUndoCommand {
public:
    Change(EditorDocument& doc, const QString& label, Values before, Values after)
        : QUndoCommand(label), doc_(doc), before_(std::move(before)), after_(std::move(after)) {}
    void undo() override { doc_.apply(before_); }
    void redo() override { doc_.apply(after_); }
private:
    EditorDocument& doc_;
    Values before_, after_;
};

Record EditorDocument::record(const QString& id) const {
    const auto it = records_.constFind(id);
    return it == records_.cend() ? Record{} : Record{*it};
}
EditId EditorDocument::beginEdit(const QString& label) {
    if (active_ || label.isEmpty()) return 0;
    // IDs and captions can come from QStringLiteral storage in a plugin DLL.
    label_ = QString(label.constData(),label.size());
    active_ = ++serial_;
    return active_;
}
void EditorDocument::apply(const Values& values) {
    QStringList ids;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (record(it.key()) == it.value()) continue;
        if (it.value()) records_.insert(it.key(), *it.value());
        else records_.remove(it.key());
        ids.append(it.key());
    }
    if (!ids.isEmpty() && changed) changed(ids);
}
bool EditorDocument::write(EditId edit, const QString& id, const Record& value) {
    if (!edit || edit != active_ || id.isEmpty()) return false;
    auto it = before_.constFind(id);
    if (it == before_.cend()) it = before_.insert(QString(id.constData(),id.size()),record(id));
    apply({{it.key(),value}});
    return true;
}
void EditorDocument::commit(EditId edit) {
    if (!edit || edit != active_) return;
    Values before, after;
    for (auto it = before_.cbegin(); it != before_.cend(); ++it) {
        const auto current = record(it.key());
        if (current != it.value()) {
            before.insert(it.key(), it.value());
            after.insert(it.key(), current);
        }
    }
    active_ = 0;
    before_.clear();
    if (!before.isEmpty()) history_.push(new Change(*this, label_, std::move(before), std::move(after)));
}
void EditorDocument::cancel(EditId edit) {
    if (!edit || edit != active_) return;
    auto previous = std::move(before_);
    before_.clear();
    active_ = 0;
    apply(previous);
}
void EditorDocument::undo() {
    if (active_) cancel(active_);
    else history_.undo();
}
void EditorDocument::redo() {
    if (!active_) history_.redo();
}

