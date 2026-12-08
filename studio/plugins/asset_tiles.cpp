#include "asset_tiles.h"
#include <algorithm>
#include <fstream>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#include "stb_image.h"

namespace studio::content {
namespace {
const UINT previewReady=RegisterWindowMessageW(L"LTech27.Studio.AssetPreviewReady");
AssetPreviews::Icon sceneThumbnail(const std::filesystem::path& file,int side) {
    std::ifstream input(file,std::ios::binary);
    uint64_t header[2]{};
    if (!input.read(reinterpret_cast<char*>(header),sizeof(header)) || header[0]<91 || header[0]>93) return nullptr;
    const uint64_t size=header[0]==91?header[1]:header[1]&0xffffffffu;
    if (!size || size>4*1024*1024) return nullptr;
    std::vector<stbi_uc> data(static_cast<size_t>(size));
    if (!input.read(reinterpret_cast<char*>(data.data()),size)) return nullptr;
    int w,h,n;
    if (!stbi_info_from_memory(data.data(),int(size),&w,&h,&n) || w<=0 || h<=0 || w>4096 || h>4096 ||
        uint64_t(w)*h>4*1024*1024) return nullptr;
    std::unique_ptr<stbi_uc,decltype(&stbi_image_free)> rgb(
        stbi_load_from_memory(data.data(),int(size),&w,&h,&n,3),stbi_image_free);
    if (!rgb) return nullptr;
    auto icon=std::make_shared<xn::ui::Icon>();
    auto& raster=*icon;
    raster.width=std::max(1,MulDiv(side,w,std::max(w,h)));
    raster.height=std::max(1,MulDiv(side,h,std::max(w,h)));
    for (int y=0;y<raster.height;++y) for (int x=0;x<raster.width;++x) {
        const auto* p=rgb.get()+3*((y*h/raster.height)*w+x*w/raster.width);
        raster.pixels.push_back(0xff000000u|(uint32_t(p[0])<<16)|(p[1]<<8)|p[2]);
    }
    return icon;
}
}

AssetPreviews::~AssetPreviews() {
    bind(nullptr);
    {std::lock_guard lock(mutex);stopping=true;}
    ready.notify_one();
    if (worker.joinable()) worker.join();
}
void AssetPreviews::bind(HWND window) {
    std::lock_guard lock(mutex);
    if (tile==window) return;
    if (tile) RemoveWindowSubclass(tile,events,reinterpret_cast<UINT_PTR>(this));
    tile=window;
    if (tile) SetWindowSubclass(tile,events,reinterpret_cast<UINT_PTR>(this),reinterpret_cast<DWORD_PTR>(this));
}
void AssetPreviews::clear() {
    std::lock_guard lock(mutex);
    ++generation;
    jobs.clear();completed.clear();cache.clear();
}
AssetPreviews::Icon AssetPreviews::get(Glyph glyph,const std::filesystem::path& scene,int pixels) {
    auto& fallback=glyphs[glyph];
    if (!fallback) fallback=std::make_shared<xn::ui::Icon>(drawGlyph(glyph));
    if (scene.empty()) return fallback;
    Key key{scene,std::clamp(pixels,1,512)};
    std::lock_guard lock(mutex);
    auto [it,inserted]=cache.try_emplace(key);
    if (inserted) {
        // A very large viewport can show more than the usual cache capacity at once.
        // Keep at least a full screen of previews to avoid eviction/repaint cycles.
        RECT r{};
        if (tile && GetClientRect(tile,&r)) {
            const auto side=key.second;
            maxCached=std::max<size_t>(256,size_t(r.right/side+2)*(r.bottom/side+2));
        }
        jobs.push_back(key);
        if (!worker.joinable()) worker=std::thread(&AssetPreviews::decode,this);
        ready.notify_one();
    }
    return it->second?it->second:fallback;
}
void AssetPreviews::decode() {
    std::unique_lock lock(mutex);
    for (;;) {
        ready.wait(lock,[&]{return stopping || !jobs.empty();});
        if (stopping) return;
        auto job=std::move(jobs.front());jobs.pop_front();
        const auto batch=generation;
        lock.unlock();
        Icon icon;
        try {icon=sceneThumbnail(job.first,job.second);} catch (const std::exception&) {}
        lock.lock();
        if (batch!=generation) continue;
        cache[job]=icon;
        completed.push_back(job);
        while (completed.size()>maxCached) {cache.erase(completed.front());completed.pop_front();}
        if (tile && icon) PostMessageW(tile,previewReady,0,0);
    }
}
LRESULT CALLBACK AssetPreviews::events(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR key,DWORD_PTR ref) {
    if (msg==previewReady) {InvalidateRect(hwnd,nullptr,FALSE);return 0;}
    if (msg==WM_NCDESTROY) {
        auto& self=*reinterpret_cast<AssetPreviews*>(ref);
        std::lock_guard lock(self.mutex);
        self.tile=nullptr;
        RemoveWindowSubclass(hwnd,events,key);
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
}
