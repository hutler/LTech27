#include "asset_references.h"
#include <windows.h>
#include <optional>

namespace studio {
Json savedPrefabReferences(const fs::path& project,const std::string& id) {
    if (!validAssetId(id)) throw std::invalid_argument("Expected a lowercase prefab asset GUID");
    return prefabReferences(project,{id});
}
Json prefabReferences(const fs::path& project,const std::set<std::string>& assetIds,const Map* live) {
    Json refs=Json::array(),unreadable=Json::array();
    const auto root=openProject(project).parent_path();
    std::set<fs::path> maps;
    for (fs::recursive_directory_iterator it(root/L"Content"),end;it!=end;++it) {
        const auto attributes=GetFileAttributesW(it->path().c_str());
        if (attributes==INVALID_FILE_ATTRIBUTES || (attributes&FILE_ATTRIBUTE_REPARSE_POINT)) {
            it.disable_recursion_pending();
            continue;
        }
        if (it->is_regular_file() && !_wcsicmp(it->path().extension().c_str(),L".ltmap")) maps.insert(it->path());
    }
    if (live) maps.insert(live->file);
    for (const auto& file:maps) {
        const auto relative=file.lexically_relative(root).generic_u8string();
        try {
            std::optional<Map> saved;
            const auto& map=live && file==live->file?*live:saved.emplace(openMap(project,file));
            for (const auto& level:map.levels) for (const auto& record:level.records.items()) {
                const auto& obj=record.value();
                if (!obj.is_object() || obj.value("type","")!="PrefabInstance") continue;
                const auto id=obj.at("assetId").get<std::string>();
                if (assetIds.count(id)) refs.push_back({{"assetId",id},{"map",relative},{"sublevel",level.name},
                    {"sublevelId",level.id},{"instanceId",record.key()},{"name",obj.value("name","")}});
            }
        } catch (const std::exception&) {
            unreadable.push_back(relative);
        }
    }
    return {{"references",std::move(refs)},{"unreadableMaps",std::move(unreadable)}};
}
}
