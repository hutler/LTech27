#pragma once
#include "../document.h"

namespace studio {
fs::path importWickedScene(const fs::path& project,const fs::path& source,const fs::path& folder={},bool defaultScenes=true);
fs::path createContentFolder(const fs::path& project,const fs::path& parent,const std::wstring& name);
void reimportWickedScene(const fs::path& project,const fs::path& dest,const fs::path& source);
}
