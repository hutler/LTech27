#pragma once
#include "../submap_script.h"
#include "perspective.h"
#include <xn/dock.hpp>
#include <xn/keyed_tree.hpp>
#include <filesystem>

namespace editor {
enum class CheckMode { none, document, commands, discard };
class Workspace {
public:
    explicit Workspace(const std::filesystem::path& bin);
    int run(const std::filesystem::path& world, const std::filesystem::path& script,
            const std::filesystem::path& layout, CheckMode check);
private:
    enum Panel { Hierarchy = 1, Inspector, Submaps, Viewport };
    enum Control { Tree = 1, Name, Type, Guid, Size, Status, NewName, Open, NewWorld, Save, SaveActive,
        Undo, Redo, Rename, NewSubmap, Attach, Remove, Edit, Load, Unload, Reload, Move, RunScript, StopScript, Face, Grid, Quit };
    xn::ui::KeyedTree hierarchy_;
    xn::dock::Workspace ui_{L"LTech27 | World Editor"};
    WorldDocument world_;
    Perspective perspective_;
    std::unique_ptr<SubmapScript> script_;
    std::map<std::string, int> mapKeys_;
    struct Row { std::string owner, name; };
    std::map<std::string, Row> visible_;
    ObjectIds folders_, folderNames_;
    std::set<std::string> rename_;
    std::string selection_, submap_, error_, pendingSelection_, inspectedId_, draftId_;
    std::set<HWND> undoneFields_;
    size_t selectionCount_ = 0;
    bool rebuild_ = true, mapsDirty_ = true, inspect_ = true, checkPassed_ = false;
    CheckMode checkMode_ = CheckMode::none;
    int nextKey_ = 1, checkStep_ = 0, hiddenFrame_ = 0, face_ = -1;
    HWND initialWindow_ = nullptr;
    int key(const std::string& id, std::map<std::string,int>& keys);
    void refresh();
    void inspect();
    void reflectTreeSelection();
    void checkTreeDrop();
    void checkTransferred(const std::string& owner) const;
    void action(int command);
    void invoke(int command, bool fromKey = false);
    bool localHistory(int command);
    void applyName();
    void tick();
    bool save(bool onlyActive = false);
    bool canClose();
    void check();
    void checkCommands();
    std::filesystem::path checkFile_;
    std::string checkId_;
    std::map<std::string,Json> transferRecords_;
};
}
