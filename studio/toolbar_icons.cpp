#include "toolbar_icons.h"
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
struct Point { double x,y; };
// Paths use a 24-unit design grid. Rounded strokes keep their weight at fractional DPI.
void stroke(xn::ui::IconRaster& image,std::initializer_list<Point> path,std::uint32_t color,double weight=1.8) {
    const double scale=image.width/24.0;
    for (int y=0;y<image.height;++y) for (int x=0;x<image.width;++x) {
        const double px=(x+0.5)/scale,py=(y+0.5)/scale;
        double distance=std::hypot(px-path.begin()->x,py-path.begin()->y);
        for (auto it=path.begin()+1;it!=path.end();++it) {
            const auto from=it[-1];
            const double dx=it->x-from.x,dy=it->y-from.y;
            const double t=std::clamp(((px-from.x)*dx+(py-from.y)*dy)/(dx*dx+dy*dy),0.0,1.0);
            distance=std::min(distance,std::hypot(px-from.x-t*dx,py-from.y-t*dy));
        }
        const double coverage=std::clamp((weight/2-distance)*scale+0.5,0.0,1.0);
        if (coverage<=0) continue;
        auto& pixel=image.pixels[size_t(y)*image.width+x];
        const double behind=(1-coverage)*double(pixel>>24)/255;
        const double alpha=coverage+behind;
        auto channel=[&](unsigned shift) {
            return std::uint32_t(std::lround((((color>>shift)&255)*coverage+((pixel>>shift)&255)*behind)/alpha))<<shift;
        };
        pixel=(std::uint32_t(std::lround(alpha*255))<<24)|channel(16)|channel(8)|channel(0);
    }
}

void draw(xn::ui::IconRaster& image,Glyph glyph) {
    constexpr std::uint32_t folder=0xf1c374, paper=0xa8d4ff, ink=0xe5eff8, mint=0x75dfbe;
    auto line=[&](std::initializer_list<Point> points,std::uint32_t color) { stroke(image,points,color); };
    switch (glyph) {
    case Glyph::move:
        line({{3,12},{21,12}},paper);line({{12,3},{12,21}},paper);
        line({{6,9},{3,12},{6,15}},paper);line({{18,9},{21,12},{18,15}},paper);
        line({{9,6},{12,3},{15,6}},paper);line({{9,18},{12,21},{15,18}},paper);break;
    case Glyph::rotate:
        line({{19,9},{17,5},{12,3},{7,5},{4,10},{5,16},{9,20},{15,20},{19,17}},mint);
        line({{19,3},{19,9},{13,9}},mint);break;
    case Glyph::scale:
        line({{3,14},{10,14},{10,21},{3,21},{3,14}},paper);
        line({{10,14},{20,4},{14,4}},paper);line({{20,4},{20,10}},paper);break;
    case Glyph::prefab:
        line({{12,2},{21,7},{21,16},{12,21},{3,16},{3,7},{12,2}},0xd39cff);
        line({{3,7},{12,12},{21,7}},0xd39cff);line({{12,12},{12,21}},0xd39cff);break;
    case Glyph::script:
        line({{7,7},{2,12},{7,17}},mint);line({{17,7},{22,12},{17,17}},mint);line({{14,4},{10,20}},ink);break;
    case Glyph::back: line({{15,5},{8,12},{15,19}},ink); break;
    case Glyph::forward: line({{9,5},{16,12},{9,19}},ink); break;
    case Glyph::up: line({{5,12},{12,5},{19,12}},ink); line({{12,5},{12,20}},ink); break;
    case Glyph::scene:
        line({{12,2},{21,7},{21,17},{12,22},{3,17},{3,7},{12,2}},mint);
        line({{3,7},{12,12},{21,7}},mint); line({{12,12},{12,22}},mint); break;
    case Glyph::sublevel:
        line({{2,8},{12,3},{22,8},{12,13},{2,8}},0xc5a5ff);
        line({{2,12},{12,17},{22,12}},0xc5a5ff);
        line({{2,16},{12,21},{22,16}},0xc5a5ff); break;
    case Glyph::file:
        line({{5,3},{14,3},{20,9},{20,21},{5,21},{5,3}},ink);
        line({{14,3},{14,9},{20,9}},ink); break;
    case Glyph::newProject:
    case Glyph::openProject:
        line({{3,18},{3,6},{4,5},{9,5},{11,7},{19,7},{20,8},{20,10}},folder);
        if (glyph==Glyph::openProject)
            line({{3,18},{6,11},{22,11},{19,19},{4,19},{3,18}},folder);
        else {
            line({{3,18},{4,19},{12,19}},folder);
            line({{14,16},{22,16}},mint);
            line({{18,12},{18,20}},mint);
        }
        break;
    case Glyph::newMap:
    case Glyph::openMap:
        line({{21,10},{21,5},{15,7},{9,4},{3,6},{3,20},{9,18},{13,20}},paper);
        line({{9,4},{9,18}},paper);
        line({{15,7},{15,11}},paper);
        line({{14,16},{22,16}},glyph==Glyph::newMap?mint:ink);
        if (glyph==Glyph::newMap) line({{18,12},{18,20}},mint);
        else line({{18,12},{22,16},{18,20}},ink);
        break;
    case Glyph::save:
        line({{4,3},{17,3},{21,7},{21,20},{20,21},{4,21},{3,20},{3,4},{4,3}},mint);
        line({{7,3},{7,9},{16,9},{16,3}},mint);
        line({{7,20},{7,14},{17,14},{17,20}},ink);
        break;
    case Glyph::grid:
        line({{3,3},{21,3},{21,21},{3,21},{3,3}},paper);
        for (int k:{9,15}) {
            line({{double(k),3},{double(k),21}},paper);
            line({{3,double(k)},{21,double(k)}},paper);
        }
        break;
    case Glyph::refresh:
        line({{4,10},{5,7},{8,4},{12,3},{16,4},{20,8}},mint);
        line({{20,3},{20,9},{14,9}},mint);
        line({{20,14},{19,17},{16,20},{12,21},{8,20},{4,16}},mint);
        line({{4,21},{4,15},{10,15}},mint);
        break;
    case Glyph::importScene:
        line({{12,3},{12,14}},mint);
        line({{7,9},{12,14},{17,9}},mint);
        line({{3,14},{3,20},{21,20},{21,14}},paper);
        break;
    case Glyph::more:
        for (int x:{5,12,19}) stroke(image,{{double(x),12}},ink,3.8);
        break;
    case Glyph::tool:
        line({{5,21},{3,19},{12,10},{12,6},{15,3},{19,3},{16,6},{18,8},{21,5},
              {21,9},{18,12},{14,12},{5,21}},ink);
        break;
    }
}
}

xn::ui::Icon drawGlyph(Glyph glyph) {
    xn::ui::Icon icon;
    for (int size:{18,23,27,32,36,45,54,72}) {
        xn::ui::IconRaster& image=size==18?static_cast<xn::ui::IconRaster&>(icon):icon.variants.emplace_back();
        image.width=image.height=size;
        image.pixels.resize(size_t(size)*size);
        draw(image,glyph);
    }
    return icon;
}

bool stockCommandIcon(const char* id,xn::ui::Icon& out,std::initializer_list<std::pair<std::string_view,Glyph>> icons) {
    for (const auto& entry:icons) if (entry.first==id) { out=drawGlyph(entry.second); return true; }
    return false;
}
}
