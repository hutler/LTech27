#pragma once
#include "../toolbar_icons.h"
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <thread>
#include <windows.h>
#include <commctrl.h>

namespace studio::content {
// The tile widget requests icons during paint. Only the worker reads Wicked archives.
class AssetPreviews {
public:
    using Icon=std::shared_ptr<const xn::ui::Icon>;
    ~AssetPreviews();
    void bind(HWND tile);
    void clear();
    Icon get(Glyph glyph,const std::filesystem::path& scene,int pixels);
private:
    using Key=std::pair<std::filesystem::path,int>;
    std::mutex mutex;
    std::condition_variable ready;
    bool stopping=false;
    HWND tile=nullptr;
    unsigned long long generation=0;
    size_t maxCached=256;
    std::deque<Key> jobs,completed;
    std::map<Key,Icon> cache;
    std::map<Glyph,Icon> glyphs;
    std::thread worker;
    void decode();
    static LRESULT CALLBACK events(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
};
}
