#include "scene_import.h"
#include "content_files.h"
#include "../write_lock.h"
#include <windows.h>
#include <fstream>

namespace studio {
namespace {
// Wicked's wiArchive.cpp: versions 91+ have thumbnails; 92+ pack size and flags.
void checkArchiveHeader(const fs::path& path) {
    std::ifstream input(path,std::ios::binary);
    auto word=[&] {
        std::uint64_t value=0;
        if (!input.read(reinterpret_cast<char*>(&value),sizeof(value)))
            throw std::runtime_error("Incomplete Wicked archive header");
        return value;
    };
    const auto version=word();
    if (version<22 || version>93) throw std::runtime_error("Unsupported Wicked archive version");
    const auto properties=version>=91?word():0;
    const auto thumbnail=version>=92?properties & 0xffffffffu:properties;
    const auto size=fs::file_size(path);
    const auto header=version>=91?16u:8u;
    if (size<=header || thumbnail>=size-header) throw std::runtime_error("Wicked archive has no scene payload");
    if (version>=90 && !(version>=92 && (properties&(1ull<<32)))) {
        input.seekg(header+thumbnail);
        word(); // Reserved scene field is serialized as eight bytes.
        const auto begin=word(),end=word();
        if (begin<header+thumbnail+24 || end<begin || end>size)
            throw std::runtime_error("Incomplete Wicked scene resource section");
    }
}
}

fs::path createContentFolder(const fs::path& project,const fs::path& parent,const std::wstring& name) {
    return content::ContentFiles(project).create(parent,content::AssetType::folder,name);
}

static fs::path importTo(const fs::path& project,const fs::path& source,const fs::path& folder,const fs::path& replace,bool defaultScenes) {
    if (project.empty() || !fs::is_regular_file(source) || _wcsicmp(source.extension().c_str(),L".wiscene")!=0)
        throw std::runtime_error("Choose a .wiscene file to import into the open project");
    const WriteLock lock(project);
    const auto root=project.parent_path()/L"Content";
    content::checkContentPath(root,root);
    const auto scenes=replace.empty() && (folder.empty() || (folder==root && defaultScenes))?root/L"Scenes":folder;
    if (scenes==root/L"Scenes") fs::create_directory(scenes);
    content::checkContentPath(root,scenes);
    const auto dest=replace.empty()?scenes/source.filename():replace;
    const auto existing=GetFileAttributesW(dest.c_str());
    if (!replace.empty() && (existing==INVALID_FILE_ATTRIBUTES || (existing&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))))
        throw std::runtime_error("The selected scene is missing or is a link");
    if (existing!=INVALID_FILE_ATTRIBUTES) {
        if (!(existing&FILE_ATTRIBUTE_REPARSE_POINT) && fs::equivalent(source,dest)) {
            checkArchiveHeader(dest);
            studio::content::ensureAssetId(dest);
            return dest;
        }
        if (replace.empty()) throw std::runtime_error("A scene already exists at "+dest.u8string()+". Use Reimport From to update it.");
    }

    // Validate a complete copy on the destination volume before publishing it.
    const auto temp=scenes/(newId()+".tmp");
    const auto meta=studio::content::metadataPath(dest);
    bool createdMetadata=false;
    try {
        fs::copy_file(source,temp);
        const auto attributes=GetFileAttributesW(temp.c_str());
        if (attributes==INVALID_FILE_ATTRIBUTES ||
            ((attributes&FILE_ATTRIBUTE_READONLY) && !SetFileAttributesW(temp.c_str(),attributes&~FILE_ATTRIBUTE_READONLY)))
            throw std::system_error(GetLastError(),std::system_category(),"Cannot prepare editable project copy");
        checkArchiveHeader(temp);
        const bool hadMetadata=fs::exists(meta);
        studio::content::ensureAssetId(dest);
        createdMetadata=!hadMetadata;
        if (!MoveFileExW(temp.c_str(),dest.c_str(),MOVEFILE_WRITE_THROUGH|(replace.empty()?0:MOVEFILE_REPLACE_EXISTING)))
            throw std::system_error(GetLastError(),std::system_category(),"Cannot import "+dest.u8string());
    } catch (...) {
        // copy_file also copies the read-only attribute on Windows.
        SetFileAttributesW(temp.c_str(),FILE_ATTRIBUTE_NORMAL);
        std::error_code ec;
        if (createdMetadata) fs::remove(meta,ec);
        fs::remove(temp,ec);
        throw;
    }
    return dest;
}
fs::path importWickedScene(const fs::path& project,const fs::path& source,const fs::path& folder,bool defaultScenes) {
    return importTo(project,source,folder,{},defaultScenes);
}
void reimportWickedScene(const fs::path& project,const fs::path& dest,const fs::path& source) {
    if (_wcsicmp(dest.extension().c_str(),L".wiscene")) throw std::runtime_error("Select a Wicked scene or prefab");
    importTo(project,source,dest.parent_path(),dest,false);
}
}
