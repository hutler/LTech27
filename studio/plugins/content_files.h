#pragma once
#include "../document.h"
#include <optional>
#include <functional>

namespace studio::content {
enum class AssetType { folder, scene, prefab, das, lua, map };
const wchar_t* assetSuffix(AssetType type);

bool isPrefab(const fs::path& path);
bool isInternalFile(const fs::path& path);
bool containsPath(const fs::path& parent,const fs::path& path);
void checkContentPath(const fs::path& root,const fs::path& folder);
void checkName(const std::wstring& name);
fs::path metadataPath(fs::path asset);
std::string assetId(const fs::path& file);
std::string ensureAssetId(const fs::path& file);
void moveExclusive(const fs::path& from,const fs::path& to);

class ContentFiles {
public:
    explicit ContentFiles(fs::path project):project(std::move(project)),root(this->project.parent_path()/L"Content") {}
    fs::path create(const fs::path& parent,AssetType type,const std::wstring& name);
    fs::path importFile(const fs::path& parent,const fs::path& source);
    fs::path convert(const fs::path& parent,const fs::path& source,const std::wstring& suffix,
                     const std::function<void(const fs::path&,const fs::path&)>& importer);
    fs::path rename(const std::vector<fs::path>& items,const std::wstring& name);
    fs::path transfer(const std::vector<fs::path>& items,const fs::path& targetFolder,bool cut,bool unique);
    void trash(const std::vector<fs::path>& items);
    fs::path restore();
    void checkEditable(const fs::path& item,const Map* open) const;
private:
    fs::path project,root;
    void checkItem(const fs::path& item) const;
    using Moves=std::vector<std::pair<fs::path,fs::path>>;
    void checkSelection(const std::vector<fs::path>& items) const;
    void checkMapLinks(const Moves& moves) const;
};
}
