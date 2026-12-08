#include "registry.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace studio {
Registry::Registry(std::vector<Plugin> plugins) : plugins_(std::move(plugins)) {
    std::set<std::string> ids, modeIds;
    std::set<int> panels;
    std::set<std::tuple<wchar_t,bool,bool,bool>> shortcuts;
    auto unique = [&](const std::string& id) {
        if (id.empty() || !ids.insert(id).second)
            throw std::runtime_error("Missing or duplicate Studio contribution ID: " + id);
    };
    for (const auto& plugin : plugins_) {
        unique(plugin.id);
        for (const auto& importer:plugin.importers) {
            if (bool(importer.convert)!=!importer.suffix.empty() || importer.suffix.find_first_of(L"/\\:")!=std::wstring::npos)
                throw std::runtime_error("Invalid asset importer in "+plugin.id);
            for (const auto& ext:importer.extensions) {
                if (ext.empty() || ext.front()!=L'.' || !importers_.emplace(ext,&importer).second)
                    throw std::runtime_error("Duplicate or invalid import extension in "+plugin.id);
            }
        }
        for (const auto& panel : plugin.panels) {
            if (panel.id <= 0 || panel.title.empty() || !panels.insert(panel.id).second)
                throw std::runtime_error("Invalid or duplicate panel in " + plugin.id);
        }
        for (const auto& mode : plugin.modes) {
            unique(mode.id);
            if (mode.label.empty()) throw std::runtime_error("Missing mode label: " + mode.id);
            modeIds.insert(mode.id);
            modes_.push_back(&mode);
        }
        for (const auto& command : plugin.commands) {
            unique(command.id);
            if (!command.invoke || command.label.empty()) throw std::runtime_error("Invalid command: " + command.id);
            const auto shortcut = command.shortcut;
            wchar_t key = shortcut.key;
            if (key >= L'a' && key <= L'z') key -= L'a' - L'A';
            if (key && (!((key >= L'A' && key <= L'Z') || (key >= L'0' && key <= L'9')) ||
                !shortcuts.emplace(key,shortcut.ctrl,shortcut.alt,shortcut.shift).second))
                throw std::runtime_error("Invalid or duplicate shortcut: " + command.id);
            commands_.push_back(&command);
        }
    }
    for (const auto* command : commands_)
        if (!command->mode.empty() && !modeIds.count(command->mode))
            throw std::runtime_error("Unknown mode for command: " + command->id);
    auto byOrder = [](const auto* a, const auto* b) {
        return std::tie(a->order,a->id) < std::tie(b->order,b->id);
    };
    std::sort(modes_.begin(),modes_.end(),byOrder);
    std::sort(commands_.begin(),commands_.end(),byOrder);
    if (!modes_.empty()) active_ = modes_.front()->id;
}

bool Registry::select(const std::string& id) {
    for (const auto* mode : modes_) if (mode->id == id) { active_ = id; return true; }
    return false;
}
const AssetImporter* Registry::importerFor(const fs::path& file) const {
    auto ext=file.extension().wstring();
    std::transform(ext.begin(),ext.end(),ext.begin(),::towlower);
    auto it=importers_.find(ext);
    return it==importers_.end()?nullptr:it->second;
}
bool Registry::drop(const SurfacePoint& point,const DragAsset& asset,bool commit) const {
    for (const auto& p:plugins_) if (p.drop && p.drop(point,asset,commit)) return true;
    return false;
}
fs::path Registry::resolveAsset(const std::string& id) const {
    for (const auto& p:plugins_) if (p.resolveAsset) {
        auto file=p.resolveAsset(id);
        if (!file.empty()) return file;
    }
    return {};
}

bool Registry::available(const Command& command) const {
    return (command.mode.empty() || command.mode == active_) && (!command.enabled || command.enabled());
}

bool Registry::execute(const std::string& id) const {
    for (const auto* command : commands_) if (command->id == id && available(*command)) {
        command->invoke();
        return true;
    }
    return false;
}

std::vector<const Command*> Registry::toolbar(const std::string& mode) const {
    std::vector<const Command*> result;
    for (const auto* command : commands_)
        if (command->toolbar && (command->mode.empty() || command->mode == mode)) result.push_back(command);
    return result;
}
}
