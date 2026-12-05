#include "episode_data.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace episode {
using arena::Vec;
namespace {
void require(bool ok, const char* why) {
    if (!ok)
        throw std::runtime_error(why);
}
using Bytes = std::vector<uint8_t>;
Bytes file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        throw std::runtime_error("Cannot open " + path.string());
    const auto n = in.tellg();
    require(n >= 0 && n <= 512 * 1024 * 1024, "Unexpected file size");
    Bytes bytes(static_cast<size_t>(n));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), n);
    require(bool(in), "Truncated file");
    return bytes;
}
template <class T> T value(const Bytes& b, size_t at) {
    require(at <= b.size() && sizeof(T) <= b.size() - at, "Invalid binary offset");
    T v{};
    std::memcpy(&v, b.data() + at, sizeof(T));
    return v;
}
std::string field(const Bytes& b, size_t at, size_t size) {
    require(at <= b.size() && size <= b.size() - at, "Invalid string extent");
    const auto* start = reinterpret_cast<const char*>(b.data() + at);
    auto* end = std::find(start, start + size, '\0');
    return {start, end};
}
struct Table {
    const Bytes& b;
    size_t start, count, stride;
    Table(const Bytes& bytes, size_t offset, size_t len, size_t step)
        : b(bytes), start(offset), count(len / step), stride(step) {
        require(start <= b.size() && len <= b.size() - start && len % step == 0, "Bad BSP lump");
    }
    size_t operator()(int i) const {
        require(i >= 0 && size_t(i) < count, "Bad BSP record");
        return start + i * stride;
    }
};
Vec axes(Vec v) { return {-v.y, v.z, v.x}; }
Vec position(const Bytes& b, size_t p) { return axes(value<Vec>(b, p)) * (1.f / 32); }
Surface textureSurface(std::string name) {
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (name.size() >= 2 && name[0] == '+') name.erase(0, 2);
    auto begins = [&](const char* prefix) { return name.rfind(prefix, 0) == 0; };
    if (begins("ground") || begins("uwall") || begins("rock") || begins("stone") || begins("brick") ||
        begins("may_rck") || begins("may_drt") || begins("med_bigdirt") || begins("rw33") || begins("w94"))
        return Surface::Stone;
    if (begins("crate") || begins("wood")) return Surface::Wood;
    for (const char* prefix : {"sfloor","tech","twall","plat_","metal","ecop","door","edoor","slip",
                              "tlight","comp","switch","baseb","planet","key","z_exit","tek_","t_trim","t_wall",
                              "met_","t_metal","treadplate","aq","t_tech","t_flat","fddoor","gkey","_gkey"})
        if (begins(prefix)) return Surface::Metal;
    return Surface::Default;
}
std::vector<Entity> parseEntities(std::string text) {
    std::vector<Entity> result;
    size_t pos = 0;
    auto skip = [&] {
        while (pos < text.size()) {
            if (static_cast<unsigned char>(text[pos]) <= 32) {
                ++pos;
                continue;
            }
            if (text.compare(pos, 2, "//") == 0) {
                pos = text.find('\n', pos);
                if (pos == text.npos)
                    pos = text.size();
                continue;
            }
            break;
        }
    };
    auto word = [&] {
        skip();
        require(pos < text.size() && text[pos++] == '"', "Invalid BSP entity key");
        size_t end = text.find('"', pos);
        require(end != text.npos, "Unterminated BSP string");
        auto out = text.substr(pos, end - pos);
        pos = end + 1;
        return out;
    };
    for (skip(); pos < text.size(); skip()) {
        require(text[pos++] == '{', "Expected BSP entity");
        Entity e;
        for (skip(); pos < text.size() && text[pos] != '}'; skip()) {
            auto k = word();
            e.fields[k] = word();
        }
        require(pos < text.size(), "Unclosed BSP entity");
        ++pos;
        Vec origin{};
        std::istringstream v(e.get("origin"));
        v >> origin.x >> origin.y >> origin.z;
        e.origin = axes(origin) * (1.f / 32);
        const auto model = e.get("model");
        if (e.get("classname") == "worldspawn")
            e.brush = 0;
        else if (!model.empty() && model.front() == '*')
            e.brush = std::stoi(model.substr(1));
        result.push_back(std::move(e));
    }
    return result;
}
} // namespace
Pak::Pak(const std::filesystem::path& path) : bytes_(file(path)) {
    require(field(bytes_, 0, 4) == "PACK", "Expected a Quake PAK");
    Table dir(bytes_, value<uint32_t>(bytes_, 4), value<uint32_t>(bytes_, 8), 64);
    for (size_t i = 0; i < dir.count; ++i) {
        auto at = dir(int(i));
        auto name = field(bytes_, at, 56);
        const size_t p = value<uint32_t>(bytes_, at + 56), n = value<uint32_t>(bytes_, at + 60);
        require(p <= bytes_.size() && n <= bytes_.size() - p, "Bad PAK entry");
        entries_.emplace(name, std::make_pair(p, n));
    }
}
Bytes Pak::read(std::string name) const {
    auto it = entries_.find(name);
    if (it == entries_.end())
        throw std::runtime_error("PAK entry missing: " + name);
    auto [p, n] = it->second;
    return {bytes_.begin() + p, bytes_.begin() + p + n};
}
std::string Entity::get(const std::string& key) const {
    auto it = fields.find(key);
    return it == fields.end() ? std::string{} : it->second;
}
float Entity::number(const std::string& key, float fallback) const {
    auto s = get(key);
    char* end = nullptr;
    float v = std::strtof(s.c_str(), &end);
    return end != s.c_str() && std::isfinite(v) ? v : fallback;
}
bool isLevel(const std::string& name) {
    return name == "start" ||
           (name.size() == 4 && name.substr(0, 3) == "e1m" && name[3] >= '1' && name[3] <= '8');
}
bool Brush::surfaceAt(Vec p, float& nearest, Surface& surface) const {
    if (p.x < mins.x-.05f || p.x > maxs.x+.05f || p.z < mins.z-.05f || p.z > maxs.z+.05f ||
        p.y < mins.y-nearest || p.y > maxs.y+nearest) return false;
    bool found = false;
    for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
        const auto a = triangles[i], b = triangles[i+1], c = triangles[i+2];
        if (p.x < std::min({a.x,b.x,c.x})-.001f || p.x > std::max({a.x,b.x,c.x})+.001f ||
            p.z < std::min({a.z,b.z,c.z})-.001f || p.z > std::max({a.z,b.z,c.z})+.001f) continue;
        const auto u = b-a, v = c-a, q = p-a;
        const float det = u.x*v.z - u.z*v.x;
        if (det <= .000001f) continue; // Only the upward-facing side supports a foot.
        const float s = (q.x*v.z - q.z*v.x)/det, t = (u.x*q.z-u.z*q.x)/det;
        if (s < -.0001f || t < -.0001f || s+t > 1.0001f) continue;
        const float gap = std::abs(q.y - s*u.y - t*v.y);
        if (gap > nearest) continue;
        nearest = gap;
        surface = materials.empty() ? Surface::Default : materials[i/3];
        found = true;
    }
    return found;
}
Surface Brush::impactSurface(Vec p, Vec normal) const {
    float best = .025f;
    Surface result = Surface::Default;
    for (size_t i = 0; i < materials.size(); ++i) {
        const auto a = triangles[i*3], b = triangles[i*3+1], c = triangles[i*3+2];
        auto outside = [best](float x,float a,float b,float c) {
            return x < std::min({a,b,c})-best || x > std::max({a,b,c})+best;
        };
        if (outside(p.x,a.x,b.x,c.x) || outside(p.y,a.y,b.y,c.y) || outside(p.z,a.z,b.z,c.z)) continue;
        const auto ab = b-a, ac = c-a, n = arena::cross(ac,ab);
        const float area2 = arena::dot(n,n);
        if (area2 < 1e-12f || arena::dot(n,normal) < .85f*std::sqrt(area2)) continue;
        const auto q = p-a;
        const float gap = std::abs(arena::dot(q,n))/std::sqrt(area2);
        if (gap > best) continue;
        const float u = arena::dot(arena::cross(ac,q),n)/area2;
        const float v = arena::dot(arena::cross(q,ab),n)/area2;
        if (u < -.0001f || v < -.0001f || u+v > 1.0001f) continue;
        best = gap;
        result = materials[i];
    }
    return result;
}

std::vector<LiquidBoundary> Data::liquidBoundaries(Vec from, Vec to) const {
    std::vector<LiquidBoundary> result;
    int last = contents(from);
    // Visit the leaves in travel order. A segment can enter and leave water even with two dry endpoints.
    auto visit = [&](auto&& self, int node, Vec a, Vec b, Vec entryNormal, size_t depth) -> void {
        require(depth <= nodes.size()+1, "BSP tree cycle");
        if (node < 0) {
            const int next = contentsByLeaf.at(-1-node);
            const bool entering = last == -1;
            const int liquid = entering ? next : last;
            if ((entering || next == -1) && (liquid == -3 || liquid == -4))
                result.push_back({liquid == -3 ? Surface::Water : Surface::Slime, a,
                                  entering ? entryNormal : entryNormal * -1.f});
            last = next;
            return;
        }
        const auto& split = nodes.at(node);
        const auto& plane = planes.at(split.plane);
        const float da = arena::dot(a,plane.normal)-plane.distance, db = arena::dot(b,plane.normal)-plane.distance;
        const bool front = da >= 0;
        const int nearNode = front ? split.front : split.back;
        if (front == (db >= 0)) { self(self,nearNode,a,b,entryNormal,depth+1); return; }
        const Vec middle = a+(b-a)*(da/(da-db));
        self(self,nearNode,a,middle,entryNormal,depth+1);
        self(self,front ? split.back : split.front,middle,b,front ? plane.normal : plane.normal * -1.f,depth+1);
    };
    visit(visit,root,from,to,{},0);
    return result;
}
int Data::contents(Vec point) const {
    int n = root;
    for (size_t i = 0; i <= nodes.size(); ++i) {
        if (n < 0)
            return contentsByLeaf.at(size_t(-1 - n));
        auto node = nodes.at(n);
        auto plane = planes.at(node.plane);
        n = arena::dot(point, plane.normal) >= plane.distance ? node.front : node.back;
    }
    throw std::runtime_error("BSP tree cycle");
}
Data loadLevel(const Pak& pak, const std::string& name) {
    require(isLevel(name), "Map is outside Episode 1");
    const auto b = pak.read("maps/" + name + ".bsp");
    require(value<int>(b, 0) == 29, "Expected Quake BSP29");
    auto lump = [&](int i, size_t step) {
        return Table(b, value<uint32_t>(b, 4 + 8 * i), value<uint32_t>(b, 8 + 8 * i), step);
    };
    const auto ents = lump(0, 1), planes = lump(1, 20), tex = lump(2, 1), verts = lump(3, 12),
               nodes = lump(5, 24), info = lump(6, 40), faces = lump(7, 20), leaves = lump(10, 28),
               edges = lump(12, 4), surf = lump(13, 4), models = lump(14, 64);
    Data d;
    d.name = name;
    d.entities = parseEntities(field(b, ents.start, ents.count));
    d.root = value<int>(b, models(0) + 36);
    for (size_t i = 0; i < planes.count; ++i) {
        auto p = planes(int(i));
        d.planes.push_back({axes(value<Vec>(b, p)), value<float>(b, p + 12) / 32});
    }
    for (size_t i = 0; i < nodes.count; ++i) {
        auto p = nodes(int(i));
        d.nodes.push_back({value<int>(b, p), value<int16_t>(b, p + 4), value<int16_t>(b, p + 6)});
    }
    for (size_t i = 0; i < leaves.count; ++i)
        d.contentsByLeaf.push_back(value<int>(b, leaves(int(i))));
    for (size_t i = 0; i < models.count; ++i) {
        auto m = models(int(i));
        Brush brush;
        auto a = position(b, m), z = position(b, m + 12);
        brush.mins = {z.x, a.y, a.z};
        brush.maxs = {a.x, z.y, z.z};
        const int first = value<int>(b, m + 56), count = value<int>(b, m + 60);
        for (int k = 0; k < count; ++k) {
            auto f = faces(first + k);
            auto texId = value<int>(b, info(value<int16_t>(b, f + 10)) + 32);
            int texOffset = value<int>(b, tex(4 + 4 * texId));
            if (texOffset >= 0 && b.at(tex(texOffset)) == '*')
                continue; // liquids use BSP contents
            const auto material = texOffset < 0 ? Surface::Default : textureSurface(field(b, tex(texOffset), 16));
            const auto normal =
                d.planes.at(value<uint16_t>(b, f)).normal * (value<int16_t>(b, f + 2) ? -1.f : 1.f);
            const int start = value<int>(b, f + 4);
            Vec v0{}, last{};
            for (int j = 0; j < value<uint16_t>(b, f + 8); ++j) {
                int se = value<int>(b, surf(start + j));
                auto ed = edges(std::abs(se));
                Vec v = position(b, verts(value<uint16_t>(b, ed + (se < 0 ? 2 : 0))));
                if (j == 0)
                    v0 = v;
                if (j >= 2) {
                    auto cross = arena::cross(last - v0, v - v0);
                    if (arena::length(cross) > .000001f) {
                        // The Jolt adapter reverses Wicked's triangle indices.
                        brush.triangles.push_back(v0);
                        bool reverse = arena::dot(cross, normal) > 0;
                        brush.triangles.push_back(reverse ? v : last);
                        brush.triangles.push_back(reverse ? last : v);
                        brush.materials.push_back(material);
                    }
                }
                last = v;
            }
        }
        d.brushes.push_back(std::move(brush));
    }
    for (const auto& e : d.entities) {
        require(e.brush < 0 || size_t(e.brush) < d.brushes.size(), "Invalid entity brush");
        const auto overrideName = e.get("physmaterial");
        if (e.brush >= 0 && !overrideName.empty()) {
            const std::map<std::string,Surface> names{{"metal",Surface::Metal},{"stone",Surface::Stone},
                {"wood",Surface::Wood},{"default",Surface::Default}};
            auto& surfaces = d.brushes[e.brush].materials;
            std::fill(surfaces.begin(), surfaces.end(), names.at(overrideName));
        }
    }
    return d;
}
namespace {
class Output {
    std::ofstream out;

  public:
    explicit Output(const std::filesystem::path& p) : out(p, std::ios::binary) {
        out.exceptions(std::ios::badbit | std::ios::failbit);
    }
    template <class T> void put(const T& v) { out.write(reinterpret_cast<const char*>(&v), sizeof(T)); }
    void string(const std::string& s) {
        put(uint32_t(s.size()));
        out.write(s.data(), s.size());
    }
    template <class T> void list(const std::vector<T>& v) {
        put(uint32_t(v.size()));
        if (!v.empty())
            out.write(reinterpret_cast<const char*>(v.data()), sizeof(T) * v.size());
    }
};
class Input {
    Bytes b;
    size_t p = 0;

  public:
    explicit Input(const std::filesystem::path& path) : b(file(path)) {}
    template <class T> T get() {
        auto v = value<T>(b, p);
        p += sizeof(T);
        return v;
    }
    template <class T> std::vector<T> list() {
        auto n = get<uint32_t>();
        require(n <= (b.size() - p) / sizeof(T), "Truncated level");
        std::vector<T> v(n);
        if (n)
            std::memcpy(v.data(), b.data() + p, n * sizeof(T));
        p += n * sizeof(T);
        return v;
    }
    std::string string() {
        auto v = list<char>();
        return {v.begin(), v.end()};
    }
};
} // namespace
void writeLevel(const Data& d, const std::filesystem::path& path) {
    Output w(path);
    w.put(uint32_t(0x3245504c));
    w.string(d.name);
    w.put(d.root);
    w.list(d.nodes);
    w.list(d.planes);
    w.list(d.contentsByLeaf);
    w.put(uint32_t(d.entities.size()));
    for (const auto& e : d.entities) {
        w.put(e.origin);
        w.put(e.brush);
        w.put(uint32_t(e.fields.size()));
        for (const auto& [key, v] : e.fields) {
            w.string(key);
            w.string(v);
        }
    }
    w.put(uint32_t(d.brushes.size()));
    for (const auto& brush : d.brushes) {
        w.put(brush.mins);
        w.put(brush.maxs);
        w.list(brush.triangles);
        if (brush.materials.empty() && !brush.triangles.empty())
            w.list(std::vector<Surface>(brush.triangles.size()/3,Surface::Default));
        else w.list(brush.materials);
    }
}
Data readLevel(const std::filesystem::path& content, const std::string& name) {
    require(isLevel(name), "Unknown level");
    Input r(content / "server" / (name + ".lvl"));
    Data d;
    const auto magic = r.get<uint32_t>();
    require(magic == 0x3145504c || magic == 0x3245504c, "Invalid cooked level");
    d.name = r.string();
    require(d.name == name, "Wrong level");
    d.root = r.get<int>();
    d.nodes = r.list<Data::Node>();
    d.planes = r.list<Data::Plane>();
    d.contentsByLeaf = r.list<int>();
    auto count = r.get<uint32_t>();
    require(count < 8192, "Too many entities");
    while (count--) {
        Entity e;
        e.origin = r.get<Vec>();
        e.brush = r.get<int>();
        auto keys = r.get<uint32_t>();
        require(keys < 1024, "Too many keys");
        while (keys--) {
            auto key = r.string();
            e.fields[key] = r.string();
        }
        d.entities.push_back(std::move(e));
    }
    count = r.get<uint32_t>();
    require(count < 4096, "Too many brushes");
    while (count--) {
        Brush b;
        b.mins = r.get<Vec>();
        b.maxs = r.get<Vec>();
        b.triangles = r.list<Vec>();
        require(b.triangles.size() % 3 == 0, "Invalid triangle list");
        if (magic == 0x3245504c) {
            b.materials = r.list<Surface>();
            require(b.materials.size() == b.triangles.size()/3 &&
                std::all_of(b.materials.begin(), b.materials.end(), [](Surface s){ return s <= Surface::Wood; }),
                "Invalid triangle materials");
        }
        d.brushes.push_back(std::move(b));
    }
    require(!d.entities.empty() && !d.brushes.empty(), "Empty level");
    return d;
}
} // namespace episode
