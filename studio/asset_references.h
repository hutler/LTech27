#pragma once
#include "document.h"
#include <set>

namespace studio {
// Paths in the result are relative to the project. Studio can supply its unsaved map.
Json prefabReferences(const fs::path& project,const std::set<std::string>& assetIds,const Map* live=nullptr);
Json savedPrefabReferences(const fs::path& project,const std::string& id);
}
