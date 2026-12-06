#include "editor_document.h"

class EditorDocument::Change final : public EditCommand {
public:
    Change(EditorDocument& doc, const std::string& label, Values before, Values after)
        : EditCommand(label), doc_(doc), before_(std::move(before)), after_(std::move(after)) {}
    void undo() override { doc_.apply(before_); }
    void redo() override { doc_.apply(after_); }
private:
    EditorDocument& doc_;
    Values before_, after_;
};

Record EditorDocument::record(const std::string& id) const {
    const auto it = records_.find(id);
    return it == records_.cend() ? Record{} : Record{it->second};
}
EditId EditorDocument::beginEdit(const std::string& label) {
    if (active_ || label.empty()) return 0;
    label_ = label;
    active_ = ++serial_;
    return active_;
}
void EditorDocument::apply(const Values& values) {
    ObjectIds ids;
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (record(it->first) == it->second) continue;
        if (it->second) records_.insert_or_assign(it->first, *it->second);
        else records_.erase(it->first);
        ids.push_back(it->first);
    }
    if (!ids.empty() && changed) changed(ids);
}
bool EditorDocument::write(EditId edit, const std::string& id, const Record& value) {
    if (!edit || edit != active_ || id.empty() || (value && !value->is_object())) return false;
    if (!before_.count(id)) before_.emplace(id,record(id));
    apply({{id,value}});
    return true;
}
void EditorDocument::commit(EditId edit) {
    if (!edit || edit != active_) return;
    Values before, after;
    for (auto it = before_.cbegin(); it != before_.cend(); ++it) {
        const auto current = record(it->first);
        if (current != it->second) {
            before.emplace(it->first, it->second);
            after.emplace(it->first, current);
        }
    }
    active_ = 0;
    before_.clear();
    if (!before.empty()) history_.push(std::make_unique<Change>(*this, label_, std::move(before), std::move(after)));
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

