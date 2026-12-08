#include "content_files.h"
#include "../write_lock.h"
#include <windows.h>
#include <algorithm>
#include <map>
#include <set>

extern "C" IMAGE_DOS_HEADER __ImageBase;
namespace studio::content {
namespace {
bool same(const fs::path& a,const fs::path& b) {return _wcsicmp(a.c_str(),b.c_str())==0;}
bool ext(const fs::path& p,const wchar_t* e) {return same(p.extension(),e);}
void regular(const fs::path& path) {
    const auto flags=GetFileAttributesW(path.c_str());
    if (flags==INVALID_FILE_ATTRIBUTES || (flags&FILE_ATTRIBUTE_REPARSE_POINT))
        throw std::runtime_error("Missing or linked item: "+path.u8string());
}
void checkTree(const fs::path& path) {
    regular(path);
    if (fs::is_directory(path)) for (const auto& entry:fs::recursive_directory_iterator(path)) regular(entry.path());
}
fs::path splitExtension(const fs::path& asset) {return isPrefab(asset)?fs::path(L".prefab.wiscene"):asset.extension();}
bool tracked(const fs::path& file) {
    return ext(file,L".wiscene") || ext(file,L".das") || ext(file,L".lua") ||
           ext(file,L".dds") || ext(file,L".wav") || ext(file,L".ogg");
}
void copyWritable(const fs::path& source,const fs::path& copy) {
    fs::copy_file(source,copy);
    const auto attrs=GetFileAttributesW(copy.c_str());
    if ((attrs&FILE_ATTRIBUTE_READONLY) && !SetFileAttributesW(copy.c_str(),attrs&~FILE_ATTRIBUTE_READONLY))
        throw std::system_error(GetLastError(),std::system_category(),"Cannot prepare working copy");
}
std::string newMetadata() {
    return Json{{"format","ltech.asset"},{"version",1},{"id",newId()}}.dump(2)+"\n";
}
void moveItem(const fs::path& from,const fs::path& to) {
    const bool paired=!fs::is_directory(from) && fs::exists(metadataPath(from));
    if (!same(from,to) && (fs::exists(to) || (!fs::is_directory(from) && fs::exists(metadataPath(to)))))
        throw std::runtime_error("The destination already contains "+to.filename().u8string());
    if (paired) moveExclusive(metadataPath(from),metadataPath(to));
    try {moveExclusive(from,to);}
    catch (...) {
        if (paired) moveExclusive(metadataPath(to),metadataPath(from));
        throw;
    }
}
using Moves=std::vector<std::pair<fs::path,fs::path>>;
struct PathLess {
    bool operator()(const fs::path& a,const fs::path& b) const {return _wcsicmp(a.c_str(),b.c_str())<0;}
};
void checkDestinations(const Moves& moves) {
    std::set<fs::path,PathLess> reserved;
    for (const auto& [from,to]:moves) {
        if (!reserved.insert(to).second || (!same(from,to) && (fs::exists(to) || fs::exists(metadataPath(to)))))
            throw std::runtime_error("Destination already in use: "+to.u8string());
    }
}
void moveBatch(const Moves& moves) {
    checkDestinations(moves);
    size_t done=0;
    try {
        for (const auto& [from,to]:moves) {
            if (from!=to) moveItem(from,to);
            ++done;
        }
    } catch (...) {
        while (done) {
            const auto& [from,to]=moves[--done];
            if (from!=to) moveItem(to,from);
        }
        throw;
    }
}
fs::path privateFolder(const fs::path& project,const wchar_t* part) {
    auto dir=project.parent_path()/L".ltech-studio";
    fs::create_directory(dir);
    regular(dir);
    dir/=part;
    fs::create_directory(dir);
    regular(dir);
    return dir;
}
struct Stage {
    fs::path path;
    explicit Stage(const fs::path& project):path(privateFolder(project,L"Work")/newId()) {
        if (!fs::create_directory(path)) throw std::runtime_error("Could not stage content");
    }
    ~Stage() {std::error_code ec;fs::remove_all(path,ec);}
};
std::string resource(int id) {
    auto module=reinterpret_cast<HMODULE>(&__ImageBase);
    HRSRC res=FindResourceW(module,MAKEINTRESOURCEW(id),RT_RCDATA);
    if (!res) throw std::runtime_error("Wicked scene template is missing");
    const auto* data=static_cast<const char*>(LockResource(LoadResource(module,res)));
    if (!data) throw std::runtime_error("Could not read the Wicked scene template");
    return {data,SizeofResource(module,res)};
}
// Clone map identity and its sublevels. Other fields, including map-local object references, survive.
void cloneMap(const fs::path& source,const fs::path& staged,const fs::path& final,std::vector<fs::path>& published) {
    auto doc=Json::parse(readFile(source));
    if (doc.at("format")!="ltech.world" || doc.at("version")!=1) throw std::runtime_error("Unsupported map");
    doc["id"]=newId();
    for (auto& ref:doc.at("segments")) {
        const auto old=fs::u8path(ref.at("file").get<std::string>());
        auto file=(source.parent_path()/old).lexically_normal();
        if (old.has_root_path() || !containsPath(source.parent_path(),file)) throw std::runtime_error("Invalid sublevel path");
        checkContentPath(source.parent_path(),file.parent_path());
        regular(file);
        auto segment=Json::parse(readFile(file));
        const auto id=newId();
        if (segment.at("id")!=ref.at("id")) throw std::runtime_error("Sublevel identity mismatch");
        if (doc.at("startup")==ref.at("id")) doc["startup"]=id;
        ref["id"]=segment["id"]=id;
        auto sub=fs::path(L"Sublevels")/(id+".ltsegment");
        ref["file"]=sub.generic_u8string();
        fs::create_directories(final.parent_path()/sub.parent_path());
        checkContentPath(final.parent_path(),(final.parent_path()/sub).parent_path());
        writeFile(final.parent_path()/sub,segment.dump(2)+"\n",false);
        published.push_back(final.parent_path()/sub);
    }
    writeFile(staged,doc.dump(2)+"\n",false);
}
void cloneFolder(const fs::path& item,const fs::path& copy) {
    fs::create_directory(copy);
    std::vector<fs::path> maps;
    for (const auto& entry:fs::recursive_directory_iterator(item)) {
        const auto from=entry.path(),to=copy/from.lexically_relative(item);
        if (entry.is_directory()) fs::create_directory(to);
        else if (ext(from,L".ltmap")) maps.push_back(from);
        else if (!isInternalFile(from)) {
            copyWritable(from,to);
            if (tracked(from)) ensureAssetId(to);
        }
    }
    // Rewrite the cloned manifests and segment identities in place, keeping shared segments shared.
    std::map<fs::path,std::string> ids;
    for (const auto& from:maps) {
        auto doc=Json::parse(readFile(from));
        doc["id"]=newId();
        for (auto& ref:doc.at("segments")) {
            const auto old=(from.parent_path()/fs::u8path(ref.at("file").get<std::string>())).lexically_normal();
            if (!containsPath(item,old)) throw std::runtime_error("Copy the folder containing the map and its sublevels together");
            auto& id=ids[old];
            if (id.empty()) {
                id=newId();
                auto seg=Json::parse(readFile(old));
                seg["id"]=id;
                writeFile(copy/old.lexically_relative(item),seg.dump(2)+"\n",true);
            }
            if (ref.at("id")==doc.at("startup")) doc["startup"]=id;
            ref["id"]=id;
        }
        writeFile(copy/from.lexically_relative(item),doc.dump(2)+"\n",false);
    }
}
}

bool isPrefab(const fs::path& path) {return ext(path,L".wiscene") && ext(path.stem(),L".prefab");}
bool isInternalFile(const fs::path& path) {
    return ext(path,L".ltasset") || (ext(path,L".lock") && tracked(path.stem()));
}
bool containsPath(const fs::path& parent,const fs::path& path) {
    const auto relative=path.lexically_normal().lexically_relative(parent.lexically_normal());
    return !relative.empty() && !relative.has_root_path() && *relative.begin()!=L"..";
}
void checkContentPath(const fs::path& root,const fs::path& folder) {
    if (!containsPath(root,folder) || folder!=folder.lexically_normal())
        throw std::runtime_error("Choose a folder inside Content");
    regular(root);
    auto dir=root;
    for (const auto& part:folder.lexically_relative(root)) {
        if (part==L".") continue;
        dir/=part;
        regular(dir);
    }
    if (!fs::is_directory(folder)) throw std::runtime_error("Choose a folder");
}
void checkName(const std::wstring& name) {
    const auto stem=name.substr(0,name.find(L'.'));
    if (name.empty() || name.back()==L'.' || name.back()==L' ' || name.find_first_of(L"<>:\"/\\|?*")!=std::wstring::npos ||
        std::any_of(name.begin(),name.end(),[](wchar_t c){return c<32;}) || isInternalFile(name))
        throw std::runtime_error("Enter a single valid name");
    for (const auto* n:{L"CON",L"PRN",L"AUX",L"NUL",L"CONIN$",L"CONOUT$"})
        if (!_wcsicmp(stem.c_str(),n)) throw std::runtime_error("That name is reserved by Windows");
    if (stem.size()==4 && (!_wcsnicmp(stem.c_str(),L"COM",3) || !_wcsnicmp(stem.c_str(),L"LPT",3)) &&
        stem[3]>=L'0' && stem[3]<=L'9') throw std::runtime_error("That name is reserved by Windows");
}
fs::path metadataPath(fs::path asset) {asset+=L".ltasset";return asset;}
std::string assetId(const fs::path& file) {
    const auto meta=metadataPath(file);
    if (!fs::exists(meta)) return {};
    regular(meta);
    const auto data=Json::parse(readFile(meta));
    const auto id=data.at("id").get<std::string>();
    if (data.at("format")!="ltech.asset" || data.at("version")!=1 || !validAssetId(id))
        throw std::runtime_error("Invalid asset metadata: "+meta.u8string());
    return id;
}
std::string ensureAssetId(const fs::path& file) {
    if (auto id=assetId(file); !id.empty()) return id;
    try {writeFile(metadataPath(file),newMetadata(),false);}
    catch (...) {if (!fs::exists(metadataPath(file))) throw;}
    return assetId(file);
}
void moveExclusive(const fs::path& from,const fs::path& to) {
    if (!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH))
        throw std::system_error(GetLastError(),std::system_category(),"Cannot move "+to.u8string());
}
void ContentFiles::checkItem(const fs::path& item) const {
    checkContentPath(root,item.parent_path());
    if (isInternalFile(item)) throw std::runtime_error("Select the asset that owns this metadata");
    checkTree(item);
}
void ContentFiles::checkEditable(const fs::path& item,const Map* open) const {
    if (open && containsPath(item,open->file)) throw std::runtime_error("Close the map before moving or deleting it");
    if (open) for (const auto& ref:open->manifest.at("segments"))
        if (containsPath(item,(open->file.parent_path()/fs::u8path(ref.at("file").get<std::string>())).lexically_normal()))
            throw std::runtime_error("Close the map before changing its sublevels");
}
void ContentFiles::checkSelection(const std::vector<fs::path>& items) const {
    if (items.empty()) throw std::runtime_error("Select content first");
    for (size_t i=0;i<items.size();++i) {
        checkItem(items[i]);
        for (size_t j=0;j<i;++j)
            if (containsPath(items[i],items[j]) || containsPath(items[j],items[i]))
                throw std::runtime_error("Select the folder or its contents separately");
    }
}
void ContentFiles::checkMapLinks(const Moves& moves) const {
    if (std::none_of(moves.begin(),moves.end(),[](const auto& op) {
        return fs::is_directory(op.first) || ext(op.first,L".ltmap") || ext(op.first,L".ltsegment");
    })) return;
    auto after=[&](const fs::path& p)->fs::path {
        for (const auto& [from,to]:moves) if (containsPath(from,p))
            return to.empty() || p==from?to:to/p.lexically_relative(from);
        return p;
    };
    for (fs::recursive_directory_iterator it(root),end;it!=end;++it) {
        if (GetFileAttributesW(it->path().c_str())&FILE_ATTRIBUTE_REPARSE_POINT) {it.disable_recursion_pending();continue;}
        if (!ext(it->path(),L".ltmap") || !it->is_regular_file()) continue;
        const auto map=after(it->path());
        if (map.empty()) continue;
        for (const auto& ref:Json::parse(readFile(it->path())).at("segments").get<Json::array_t>()) {
            const auto rel=fs::u8path(ref.at("file").get<std::string>());
            if (!same(after((it->path().parent_path()/rel).lexically_normal()),(map.parent_path()/rel).lexically_normal()))
                throw std::runtime_error("This would break a sublevel reference in "+it->path().filename().u8string()+
                                         ". Move the map and its Sublevels folder together.");
        }
    }
}
const wchar_t* assetSuffix(AssetType type) {
    constexpr const wchar_t* suffixes[]={L"",L".wiscene",L".prefab.wiscene",L".das",L".lua",L".ltmap"};
    return suffixes[static_cast<size_t>(type)];
}
fs::path ContentFiles::create(const fs::path& parent,AssetType type,const std::wstring& name) {
    const WriteLock lock(project);
    checkContentPath(root,parent);
    checkName(name);
    if (type==AssetType::folder) {
        if (!fs::create_directory(parent/name)) throw std::runtime_error("Folder already exists");
        return parent/name;
    }
    const auto suffix=assetSuffix(type);
    std::wstring filename=name;
    const size_t n=wcslen(suffix);
    if (filename.size()<n || _wcsicmp(filename.c_str()+filename.size()-n,suffix)) filename+=suffix;
    const auto dest=parent/filename;
    if (type==AssetType::map) return createMap(project,dest).file;
    Stage stage(project);
    const auto file=stage.path/filename;
    std::string bytes;
    if (type==AssetType::scene || type==AssetType::prefab) bytes=resource(type==AssetType::scene?101:102);
    else bytes=resource(type==AssetType::das?103:104);
    writeFile(file,bytes,false);
    ensureAssetId(file);
    moveItem(file,dest);
    return dest;
}
fs::path ContentFiles::importFile(const fs::path& parent,const fs::path& source) {
    const WriteLock lock(project);
    checkContentPath(root,parent);
    regular(source);
    if (!fs::is_regular_file(source)) throw std::runtime_error("Select a file to import");
    checkName(source.filename().wstring());
    const auto dest=parent/source.filename();
    if (fs::exists(dest) && fs::equivalent(source,dest)) {
        if (tracked(source)) ensureAssetId(dest);
        return dest;
    }
    if (ext(source,L".ltmap")) {
        std::vector<fs::path> published;
        Stage stage(project);
        const auto copy=stage.path/dest.filename();
        try {cloneMap(source,copy,dest,published);moveItem(copy,dest);}
        catch (...) {for(const auto& f:published){std::error_code ec;fs::remove(f,ec);}throw;}
        return dest;
    }
    Stage stage(project);
    const auto file=stage.path/source.filename();
    copyWritable(source,file);
    if (tracked(source)) ensureAssetId(file);
    moveItem(file,dest);
    return dest;
}
fs::path ContentFiles::convert(const fs::path& parent,const fs::path& source,const std::wstring& suffix,
                              const std::function<void(const fs::path&,const fs::path&)>& importer) {
    checkContentPath(root,parent);
    const auto name=source.stem().wstring()+suffix;
    checkName(name);
    const auto dest=parent/name;
    if (fs::exists(dest)) throw std::runtime_error("An asset with this name already exists");
    Stage stage(project);
    const auto file=stage.path/name;
    importer(source,file);
    if (!fs::is_regular_file(file) || !fs::file_size(file)) throw std::runtime_error("Importer produced no asset");
    const WriteLock lock(project);
    checkContentPath(root,parent);
    if (tracked(file)) ensureAssetId(file);
    moveItem(file,dest);
    return dest;
}
fs::path ContentFiles::rename(const std::vector<fs::path>& items,const std::wstring& name) {
    const WriteLock lock(project);
    checkSelection(items);
    checkName(name);
    Moves moves;
    for (const auto& item:items) {
        const auto suffix=fs::is_directory(item)?fs::path{}:splitExtension(item);
        auto filename=name;
        if (items.size()>1) {
            const auto number=std::to_wstring(moves.size()+1);
            filename+=L"_"+(number.size()<2?L"0"+number:number)+suffix.wstring();
        }
        checkName(filename);
        const auto dest=item.parent_path()/filename;
        if (!fs::is_directory(item) && !same(suffix,splitExtension(dest)))
            throw std::runtime_error("Keep the asset's file extension when renaming it");
        moves.emplace_back(item,dest);
    }
    checkMapLinks(moves);
    moveBatch(moves);
    return moves.front().second;
}
fs::path ContentFiles::transfer(const std::vector<fs::path>& items,const fs::path& targetFolder,bool cut,bool unique) {
    const WriteLock lock(project);
    checkSelection(items);
    checkContentPath(root,targetFolder);
    Moves moves;
    for (const auto& item:items) {
        if (containsPath(item,targetFolder)) throw std::runtime_error("A folder cannot contain itself");
        auto dest=targetFolder/item.filename();
        if (unique && !cut && same(item.parent_path(),targetFolder)) {
            const auto suffix=fs::is_directory(item)?fs::path{}:splitExtension(item);
            const auto filename=item.filename().wstring();
            const auto stem=filename.substr(0,filename.size()-suffix.native().size());
            for (unsigned i=1;fs::exists(dest) || fs::exists(metadataPath(dest));++i)
                dest=targetFolder/(stem+L" Copy"+(i==1?L"":L" "+std::to_wstring(i))+suffix.wstring());
        }
        moves.emplace_back(item,dest);
    }
    if (cut) {
        checkMapLinks(moves);
        moveBatch(moves);
    } else {
        checkDestinations(moves);
        Stage stage(project);
        Moves staged;
        std::vector<fs::path> published;
        try {
            for (const auto& [item,dest]:moves) {
                const auto copy=stage.path/dest.filename();
                if (fs::is_directory(item)) cloneFolder(item,copy);
                else if (ext(item,L".ltmap")) cloneMap(item,copy,dest,published);
                else {
                    copyWritable(item,copy);
                    if (tracked(item) || fs::exists(metadataPath(item))) ensureAssetId(copy);
                    if (ext(item,L".ltsegment")) {
                        auto doc=Json::parse(readFile(copy));doc["id"]=newId();writeFile(copy,doc.dump(2)+"\n",true);
                    }
                }
                staged.emplace_back(copy,dest);
            }
            moveBatch(staged);
        } catch (...) {
            for (const auto& f:published) {std::error_code ec;fs::remove(f,ec);}
            throw;
        }
    }
    return moves.front().second;
}
void ContentFiles::trash(const std::vector<fs::path>& items) {
    const WriteLock lock(project);
    checkSelection(items);
    Moves removed;
    Json paths=Json::array();
    for (const auto& item:items) {
        removed.emplace_back(item,fs::path{});
        paths.push_back(item.lexically_relative(root).generic_u8string());
    }
    checkMapLinks(removed);
    FILETIME time;GetSystemTimeAsFileTime(&time);
    const auto stamp=(uint64_t(time.dwHighDateTime)<<32)|time.dwLowDateTime;
    const auto batch=privateFolder(project,L"Trash")/(std::to_string(stamp)+"-"+newId());
    fs::create_directory(batch);
    Moves moves;
    try {
        for (const auto& item:items) {
            auto slot=batch/std::to_string(moves.size());
            fs::create_directory(slot);
            moves.emplace_back(item,slot/item.filename());
        }
        writeFile(batch/L"entry.json",Json{{"paths",paths}}.dump(),false);
        moveBatch(moves);
    } catch (...) {
        // Remove only empty slots. Keep any recoverable payload and manifest after an external I/O failure.
        std::error_code ec;
        for (const auto& move:moves) fs::remove(move.second.parent_path(),ec);
        if (std::none_of(moves.begin(),moves.end(),[](const auto& m){return fs::exists(m.second.parent_path());})) {
            fs::remove(batch/L"entry.json",ec);fs::remove(batch,ec);
        }
        throw;
    }
}
fs::path ContentFiles::restore() {
    const WriteLock lock(project);
    const auto dir=privateFolder(project,L"Trash");
    std::vector<fs::path> entries;
    for (const auto& entry:fs::directory_iterator(dir)) entries.push_back(entry.path());
    std::sort(entries.rbegin(),entries.rend());
    for (const auto& batch:entries) {
        regular(batch);
        if (!fs::exists(batch/L"entry.json")) continue;
        regular(batch/L"entry.json");
        const auto manifest=Json::parse(readFile(batch/L"entry.json"));
        const bool legacy=manifest.contains("path");
        const auto paths=legacy?Json::array({manifest.at("path")}):manifest.at("paths");
        Moves moves;
        for (const auto& path:paths) {
            const auto dest=root/fs::u8path(path.get<std::string>());
            checkContentPath(root,dest.parent_path());
            checkName(dest.filename().wstring());
            const auto slot=batch/(legacy?"files":std::to_string(moves.size()));
            regular(slot);
            const auto payload=slot/dest.filename();
            if (legacy && !fs::exists(payload)) break;
            checkTree(payload);
            moves.emplace_back(payload,dest);
        }
        if (moves.empty()) continue;
        moveBatch(moves);
        std::error_code ec;
        for (const auto& move:moves) fs::remove(move.first.parent_path(),ec);
        fs::remove(batch/L"entry.json",ec);fs::remove(batch,ec);
        return moves.front().second;
    }
    throw std::runtime_error("The project trash is empty");
}
}
