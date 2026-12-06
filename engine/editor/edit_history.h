#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

class EditCommand {
public:
    explicit EditCommand(std::string label) : label_(std::move(label)) {}
    virtual ~EditCommand() = default;
    virtual void undo() {}
    virtual void redo() {}
    const std::string& label() const { return label_; }
private:
    std::string label_;
};

// Each submap owns its history. Cross-submap commands inspect neighboring
// markers before advancing all participating histories in a single operation.
class EditHistory {
public:
    void push(std::unique_ptr<EditCommand> command) {
        if (cursor_ == commands_.capacity()) commands_.reserve(cursor_ ? cursor_ * 2 : 1);
        command->redo();
        commands_.resize(cursor_);
        if (saved_ && *saved_ > cursor_) saved_.reset();
        commands_.push_back(std::move(command));
        ++cursor_;
    }
    void undo() { if (canUndo()) { commands_[cursor_-1]->undo(); --cursor_; } }
    void redo() { if (canRedo()) { commands_[cursor_]->redo(); ++cursor_; } }
    bool canUndo() const { return cursor_ != 0; }
    bool canRedo() const { return cursor_ < commands_.size(); }
    const EditCommand* next(bool forward) const {
        if (forward) return canRedo() ? commands_[cursor_].get() : nullptr;
        return canUndo() ? commands_[cursor_-1].get() : nullptr;
    }
    std::string undoText() const { return canUndo() ? next(false)->label() : std::string{}; }
    std::string redoText() const { return canRedo() ? next(true)->label() : std::string{}; }
    size_t count() const { return commands_.size(); }
    bool isClean() const { return saved_ == cursor_; }
    void setClean() { saved_ = cursor_; }
private:
    std::vector<std::unique_ptr<EditCommand>> commands_;
    size_t cursor_ = 0;
    std::optional<size_t> saved_{0};
};
