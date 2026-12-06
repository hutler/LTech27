#include "episode_art.h"
#include "episode_monsters.h"
#include "episode_enemy_fx.h"
#include "episode_footsteps.h"
#include "episode_impacts.h"
#include "episode_surfaces.h"
#include "episode_host.h"
#include "episode_view_weapon.h"
#include "episode_data.h"
#include "room_map.h"
#include "WickedEngine.h"
#include "json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

namespace episode {
namespace {
using namespace DirectX;
using namespace wi::scene;
using Id = wi::ecs::Entity;
namespace fs = std::filesystem;

const std::array<std::string, 4> viewGuns{"v_shot", "v_nail", "v_rock", "v_rock2"};
const std::array<std::string, 4> fireSounds{"guncock", "rocket1i", "grenade", "sgun1"};
const std::array<std::string, 3> shotModels{"spike", "grenade", "missile"};
const std::map<std::string, std::string> enemyModels{
    {"monster_army", "soldier"},  {"monster_enforcer", "enforcer"}, {"monster_ogre", "ogre"}, {"monster_shambler", "shambler"},
    {"monster_zombie", "zombie"}, {"monster_dog", "dog"},      {"monster_knight", "knight"},
    {"monster_wizard", "wizard"}, {"monster_demon1", "demon"}, {"monster_boss", "boss"}};

struct Decoration {
    std::string asset;
    int skin = 0;
    bool spin = false;
};
Decoration decoration(const Entity &e, bool metalKeys) {
    const auto scripted = e.get("ltech_pickup_model");
    if (!scripted.empty()) return {scripted};
    const auto kind = e.get("classname");
    const int flags = int(e.number("spawnflags"));
    if (kind == "item_health")
        return {flags & 2 ? "b_bh100" : flags & 1 ? "b_bh10" : "b_bh25"};
    static const std::map<std::string, std::string> ammo{{"item_shells", "b_shell"},
                                                         {"item_rockets", "b_rock"},
                                                         {"item_spikes", "b_nail"},
                                                         {"item_cells", "b_batt"}};
    if (auto it = ammo.find(kind); it != ammo.end())
        return {it->second + (flags & 1 ? "1" : "0")};
    if (kind == "item_armor1" || kind == "item_armor2" || kind == "item_armorInv")
        return {"armor", kind == "item_armor1" ? 0 : kind == "item_armor2" ? 1 : 2, true};
    if (kind == "item_key1" || kind == "item_key2")
        return {std::string(metalKeys ? "m_" : "w_") + (kind == "item_key1" ? "s_key" : "g_key"), 0, true};
    static const std::map<std::string, std::string> pickups{{"weapon_supershotgun", "g_shot"},
                                                            {"weapon_nailgun", "g_nail"},
                                                            {"weapon_supernailgun", "g_nail2"},
                                                            {"weapon_grenadelauncher", "g_rock"},
                                                            {"weapon_rocketlauncher", "g_rock2"},
                                                            {"weapon_lightning", "g_light"},
                                                            {"item_artifact_super_damage", "quaddama"},
                                                            {"item_artifact_invulnerability", "invulner"},
                                                            {"item_artifact_envirosuit", "suit"},
                                                            {"item_artifact_invisibility", "invisibl"},
                                                            {"item_sigil", "end1"}};
    if (auto it = pickups.find(kind); it != pickups.end())
        return {it->second, 0, true};
    if (kind == "light_flame_large_yellow" || kind == "light_torch_small_walltorch")
        return {"flame2"};
    if (kind == "light_flame_small_yellow" || kind == "light_flame_small_white")
        return {"flame"};
    if (kind == "misc_explobox")
        return {"b_explob"};
    if (kind == "monster_boss")
        return {"boss"};
    return {};
}

void pose(Scene &scene, Id id, XMFLOAT3 p, XMFLOAT4 q, float scale = 1) {
    auto &t = *scene.transforms.GetComponent(id);
    t.translation_local = p;
    t.rotation_local = q;
    t.scale_local = {scale, scale, scale};
    t.SetDirty();
    t.UpdateTransform();
}
XMFLOAT4 yaw(float r) {
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), r));
    return q;
}
XMFLOAT3 xyz(arena::Vec p) { return {p.x, p.y, p.z}; }
XMFLOAT3 shifted(arena::Vec a, arena::Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

struct Clip {
    std::vector<float> times;
    std::vector<unsigned> poses;
    unsigned sample(float seconds, bool loop) const {
        if (poses.empty())
            return 0;
        const float span = times.back();
        if (loop && span > 0)
            seconds = std::fmod(seconds, span);
        // The GLB cook closes each loop by repeating the first pose. A finished death holds its last distinct
        // pose.
        if (!loop && seconds >= span)
            return poses[poses.size() > 1 ? poses.size() - 2 : 0];
        auto it = std::upper_bound(times.begin(), times.end(), seconds);
        return poses[it == times.begin() ? 0 : size_t(it - times.begin() - 1)];
    }
};

struct StrataMaterials {
    fs::path directory;
    nlohmann::json assets;
    bool parallax = true, streamDDS = false;

    void open(const fs::path& path) {
        directory = path;
        if (!fs::exists(path / "manifest.json")) return; // Also support existing base-color-only packages.
        std::ifstream input(path / "manifest.json");
        auto manifest = nlohmann::json::parse(input);
        const int version = manifest.at("version");
        if ((version != 1 && version != 2) || manifest.at("normalY") != "gl" || manifest.at("generator") != "Strata")
            throw std::runtime_error("Unsupported E1M1 Strata material catalog");
        streamDDS = version == 2;
        assets = std::move(manifest.at("assets"));
    }

    bool apply(MaterialComponent& material, const std::string& asset, const std::string& name) const {
        auto group = assets.find(asset);
        if (group == assets.end() || !group->contains(name)) return false;
        const auto& entry = group->at(name);
        const auto folder = directory / entry.at("set").get<std::string>();
        using Flags = wi::resourcemanager::Flags;
        auto bind = [&](auto type, const char* file, Flags flags = Flags::NONE) {
            auto& slot = material.textures[type];
            slot.name = (folder / (std::string(file) + (streamDDS ? ".dds" : ".png"))).u8string();
            if (streamDDS) flags |= Flags::STREAMING;
            slot.resource = wi::resourcemanager::Load(slot.name, flags);
            if (!slot.resource.IsValid() || !slot.resource.GetTexture().IsValid())
                throw std::runtime_error("Missing Strata texture: " + slot.name);
            slot.uvset = 0;
        };
        bind(MaterialComponent::BASECOLORMAP, "base");
        bind(MaterialComponent::NORMALMAP, "normal", Flags::IMPORT_NORMALMAP);
        bind(MaterialComponent::SURFACEMAP, "orm");
        const float relief = entry.at("parallax");
        if (relief > 0) bind(MaterialComponent::DISPLACEMENTMAP, "height");
        material.shaderType = parallax && relief > 0 ? MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING : MaterialComponent::SHADERTYPE_PBR;
        material.SetTextureStreamingDisabled(false);
        material.SetParallaxOcclusionMapping(relief);
        material.SetOcclusionEnabled_Primary(true);
        material.SetNormalMapStrength(1);
        material.roughness = 1;
        material.metalness = 1;
        // Most base surfaces are oxidized or painted; the ORM raises Fresnel on exposed metal.
        material.reflectance = entry.at("profile") == "machinery" ? .028f : .018f;
        material.SetDirty();
        return true;
    }
};

// Keep one copy of each original mesh and texture. All actors that show the same skin and pose share one
// render mesh. Each object can then change pose independently without duplicating a complete morph set.
struct Model {
    std::unique_ptr<Scene> source;
    Id sourceMesh = 0;
    std::map<Id, Id> materialIds;
    std::map<int, Id> skins;
    std::map<std::pair<unsigned, int>, Id> rendered;
    std::map<std::string, Clip> clips;
    float bottom = 0;
    bool alias = false, directionalVertexShade = false;
    const Clip *clip(std::initializer_list<const char *> names) const {
        for (auto n : names) {
            auto it = clips.find(n);
            if (it != clips.end())
                return &it->second;
        }
        return clips.empty() ? nullptr : &clips.begin()->second;
    }
    void load(Scene &target, const fs::path &file, bool dynamicLighting, const StrataMaterials& strata) {
        directionalVertexShade = !dynamicLighting;
        source = std::make_unique<Scene>();
        room::readScene(*source, file);
        if (!source->objects.GetCount() || !source->meshes.GetCount())
            throw std::runtime_error("Missing mesh in " + file.u8string());
        sourceMesh = source->objects[0].meshID;
        const auto *mesh = source->meshes.GetComponent(sourceMesh);
        if (!mesh || mesh->vertex_positions.empty())
            throw std::runtime_error("Empty model " + file.u8string());
        bottom = mesh->vertex_positions.front().y;
        for (auto p : mesh->vertex_positions)
            bottom = std::min(bottom, p.y);
        for (size_t i = 0; i < source->materials.GetCount(); ++i) {
            auto old = source->materials.GetEntity(i);
            const auto *name = source->names.GetComponent(old);
            std::string label = name ? name->name : "episode material";
            Id id = target.Entity_CreateMaterial(label);
            auto &m = *target.materials.GetComponent(id);
            m = source->materials[i];
            m.shaderType = dynamicLighting ? MaterialComponent::SHADERTYPE_PBR : MaterialComponent::SHADERTYPE_UNLIT;
            if (dynamicLighting) {
                m.roughness = 1;
                m.reflectance = 0;
                m.textures[MaterialComponent::OCCLUSIONMAP] = {};
                m.SetOcclusionEnabled_Secondary(false);
                if (strata.apply(m, file.stem().u8string(), label))
                    source->materials[i].textures[MaterialComponent::BASECOLORMAP] = {};
            } else {
                m.SetBaseColor({1.35f, 1.35f, 1.35f, 1});
            }
            m.SetUseVertexColors(directionalVertexShade);
            m.SetCastShadow(dynamicLighting);
            materialIds[old] = id;
            if (label.rfind("skin_", 0) == 0) {
                alias = true;
                const auto end = label.find('_', 5);
                if (end != std::string::npos && label.substr(end) == "_0")
                    skins[std::stoi(label.substr(5, end - 5))] = id;
            }
        }
        for (size_t i = 0; i < source->animations.GetCount(); ++i) {
            const auto &a = source->animations[i];
            const auto *name = source->names.GetComponent(source->animations.GetEntity(i));
            if (!name)
                continue;
            for (const auto &ch : a.channels) {
                if (ch.path != AnimationComponent::AnimationChannel::Path::WEIGHTS)
                    continue;
                const auto *data = source->animation_datas.GetComponent(a.samplers[ch.samplerIndex].data);
                const size_t count = mesh->morph_targets.size();
                if (!data || !count || data->keyframe_data.size() != count * data->keyframe_times.size())
                    throw std::runtime_error("Invalid model animation " + file.u8string());
                Clip &clip = clips[name->name];
                for (size_t k = 0; k < data->keyframe_times.size(); ++k) {
                    unsigned frame = 0;
                    for (size_t j = 0; j < count; ++j)
                        if (data->keyframe_data[k * count + j] > 0.5f) {
                            frame = unsigned(j + 1);
                            break;
                        }
                    clip.times.push_back(data->keyframe_times[k]);
                    clip.poses.push_back(frame);
                }
                break;
            }
        }
    }
    Id mesh(Scene &scene, unsigned frame, int skin) {
        auto key = std::make_pair(frame, skin);
        auto found = rendered.find(key);
        if (found != rendered.end())
            return found->second;
        const auto &base = *source->meshes.GetComponent(sourceMesh);
        auto id = scene.Entity_CreateMesh("Episode model pose");
        auto &m = *scene.meshes.GetComponent(id);
        m.vertex_positions = base.vertex_positions;
        m.vertex_normals = base.vertex_normals;
        m.vertex_uvset_0 = base.vertex_uvset_0;
        m.indices = base.indices;
        m.subsets = base.subsets;
        if (frame) {
            const auto &morph = base.morph_targets.at(frame - 1);
            if (morph.vertex_positions.size() != m.vertex_positions.size())
                throw std::runtime_error("Expected a complete cooked alias pose");
            for (size_t v = 0; v < m.vertex_positions.size(); ++v) {
                auto &p = m.vertex_positions[v];
                XMStoreFloat3(&p, XMLoadFloat3(&p) + XMLoadFloat3(&morph.vertex_positions[v]));
                if (v < m.vertex_normals.size() && v < morph.vertex_normals.size()) {
                    auto &n = m.vertex_normals[v];
                    XMStoreFloat3(
                        &n, XMVector3Normalize(XMLoadFloat3(&n) + XMLoadFloat3(&morph.vertex_normals[v])));
                }
            }
        }
        for (auto &subset : m.subsets) {
            subset.materialID =
                alias && skins.count(skin) ? skins.at(skin) : materialIds.at(subset.materialID);
        }
        if (directionalVertexShade)
            for (auto n : m.vertex_normals) {
                const auto shade = uint8_t(std::clamp(0.72f + 0.27f * (n.y * 0.8f - n.x * 0.6f), 0.f, 1.f) * 255);
                m.vertex_colors.push_back(wi::Color(shade, shade, shade).rgba);
            }
        m.CreateRenderData();
        rendered.emplace(key, id);
        return id;
    }
};

struct Instance {
    Id id = 0;
    Model *model = nullptr;
    int skin = 0;
    void show(Scene &s, unsigned frame) const {
        auto &object = *s.objects.GetComponent(id);
        object.meshID = model->mesh(s, frame, skin);
        object.SetRenderable(true);
    }
};
// Four landmarks on the same muzzle plane follow the same morphs as the rendered metal.
struct BarrelRim {
    size_t left = 0, right = 0, top = 0, bottom = 0;
    void bind(const MeshComponent& mesh) {
        const auto& p = mesh.vertex_positions;
        size_t front = std::max_element(p.begin(), p.end(), [](auto a, auto b) { return a.z < b.z; }) - p.begin();
        left = right = top = bottom = front;
        for (size_t i = 0; i < p.size(); ++i) {
            if (p[front].z - p[i].z > .002f) continue;
            if (p[i].x < p[left].x) left = i;
            if (p[i].x > p[right].x) right = i;
            if (p[i].y > p[top].y) top = i;
            if (p[i].y < p[bottom].y) bottom = i;
        }
    }
    BarrelPose pose(const MeshComponent& mesh) const {
        auto point = [&](size_t i) {
            auto p = XMLoadFloat3(&mesh.vertex_positions[i]);
            for (const auto& morph : mesh.morph_targets)
                if (morph.weight > 0) p += XMLoadFloat3(&morph.vertex_positions[i]) * morph.weight;
            return p;
        };
        auto l = point(left), r = point(right), t = point(top), b = point(bottom);
        auto normal = XMVector3Cross(r - l, t - b);
        normal = XMVectorGetZ(normal) > .00001f ? XMVector3Normalize(normal) : XMVectorSet(0, 0, 1, 0);
        BarrelPose out;
        XMStoreFloat3(&out.center, (l + r + t + b) * .25f);
        XMStoreFloat3(&out.forward, normal);
        return out;
    }
};
struct Placement {
    std::string kind;
    arena::Vec origin;
    float angle = 0;
    Id brush = 0;
    Id corpseCollider = 0;
    Id light = 0;
    float intensity = 0, range = 0;
    int style = 0;
    XMFLOAT3 rest{};
    bool spin = false;
    Instance item;
};
void createMapLight(Scene &scene, const Entity &source, Placement &p, bool shadows) {
    float units = source.number("light", 300);
    if (units <= 0)
        return;
    const bool fluoro = p.kind.find("fluoro") != std::string::npos;
    const XMFLOAT3 color = fluoro ? XMFLOAT3{.82f, .91f, 1} : XMFLOAT3{1, .94f, .85f};
    p.intensity = units * .24f;
    p.style = int(source.number("style"));
    p.range = units * 1.75f / 32.f;
    p.light = scene.Entity_CreateLight(p.kind, xyz(p.origin), color, p.intensity, p.range);
    auto &light = *scene.lights.GetComponent(p.light);
    light.SetStatic(false);
    light.SetCastShadow(shadows);
}

float styleIntensity(int style, unsigned tick) {
    // Sample at the map's 10 Hz style rate; both clients use the replicated simulation tick.
    const float t = float(tick / 6) * .1f;
    return style == 10 ? .8f + .2f * std::sin(t * 13) * std::cos(t * 19) : 1;
}
struct Enemy {
    Instance object;
    SkinnedMonster skinned;
    arena::Intent intent{};
    unsigned since = 0;
};
struct Peer {
    Instance object;
    arena::Vec feet;
    float heading = 0;
    unsigned lastMoved = 0;
    bool moving = false;
};
struct Burst {
    Id object = 0;
    unsigned born = 0;
    Instance bolt;
};

std::vector<Id> spriteFrames(Scene &scene, const fs::path &directory) {
    std::vector<fs::path> files;
    for (const auto &entry : fs::directory_iterator(directory))
        if (entry.path().extension() == ".png")
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    if (files.empty())
        throw std::runtime_error("Missing sprite frames: " + directory.u8string());
    std::vector<Id> frames;
    for (const auto &file : files) {
        Id material = scene.Entity_CreateMaterial(file.stem().u8string());
        auto &m = *scene.materials.GetComponent(material);
        m.shaderType = MaterialComponent::SHADERTYPE_UNLIT;
        m.SetAlphaRef(0.5f);
        m.SetDoubleSided(true);
        m.SetCastShadow(false);
        auto &image = m.textures[MaterialComponent::BASECOLORMAP];
        image.name = file.u8string();
        m.CreateRenderData();
        if (!image.resource.IsValid() || !image.resource.GetTexture().IsValid())
            throw std::runtime_error("Cannot load sprite: " + file.u8string());
        const auto &desc = image.resource.GetTexture().desc;
        // Both Episode 1 effect sprites have their pivot at the exact centre of each frame.
        const float x = desc.width / 64.f, y = desc.height / 64.f;
        Id id = scene.Entity_CreateMesh("Episode billboard frame");
        auto &mesh = *scene.meshes.GetComponent(id);
        mesh.vertex_positions = {{-x, y, 0}, {x, y, 0}, {x, -y, 0}, {-x, -y, 0}};
        mesh.vertex_normals = {{0, 0, -1}, {0, 0, -1}, {0, 0, -1}, {0, 0, -1}};
        mesh.vertex_uvset_0 = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        mesh.indices = {0, 1, 2, 0, 2, 3};
        mesh.subsets.emplace_back();
        mesh.subsets.back().materialID = material;
        mesh.subsets.back().indexCount = 6;
        mesh.SetDoubleSided(true);
        mesh.CreateRenderData();
        frames.push_back(id);
    }
    return frames;
}
const Clip *enemyClip(const Model &model, arena::Intent intent) {
    switch (intent) {
    case arena::Intent::Idle:
        return model.clip({"stand", "hover", "standing", "walk"});
    case arena::Intent::Pursue:
        return model.clip({"run", "runb", "walk", "fly", "prowl_"});
    case arena::Intent::Windup:
    case arena::Intent::Attack:
        return model.clip(
            {"shoot", "magic", "attack", "attacka", "attackb", "magatt", "atta", "swing", "smash"});
    case arena::Intent::Dead:
        return model.clip({"death", "deathb", "bdeath"});
    }
    return nullptr;
}
} // namespace

struct Art::Impl {
    std::filesystem::path content;
    StrataMaterials strata;
    std::vector<Id> animatedSurfaces;
    bool probeLighting = false;
    float lightGain = 1, rangeScale = 1;
    ViewWeapon viewWeapon;
    EnemyAttackEffects enemyEffects;
    FootstepEffects footsteps;
    ImpactEffects impacts;
    std::array<BarrelRim, 4> barrelRings;
    std::map<std::string, Model> models;
    std::vector<Placement> placements;
    std::map<int, Enemy> enemies;
    std::map<std::string, MonsterRig> rigs;
    std::map<int, Peer> players;
    std::map<unsigned, Instance> shots;
    std::map<unsigned, Burst> bursts;
    std::vector<Id> explosion, spark;
    wi::audio::Sound explosionSound;
    wi::audio::SoundInstance explosionVoice;
    wi::audio::Sound music;
    wi::audio::SoundInstance musicVoice;
    std::array<Instance, 4> guns;
    std::array<wi::audio::Sound, 4> sounds;
    std::array<wi::audio::SoundInstance, 4> voices;
    unsigned lastFire = 0, firedAt = 0;
    size_t lastEquipped = 4;
    bool initialized = false, shooting = false;
    Model &model(Scene &scene, const std::string &name) {
        auto [it, newAsset] = models.try_emplace(name);
        if (newAsset)
            it->second.load(scene, content / "visual" / "models" / (name + ".wiscene"), probeLighting, strata);
        return it->second;
    }
    Instance instance(Scene &scene, const std::string &asset, int skin = 0) {
        Instance value;
        value.model = &model(scene, asset);
        value.id = scene.Entity_CreateObject(asset);
        value.skin = skin;
        auto &object = *scene.objects.GetComponent(value.id);
        object.meshID = value.model->mesh(scene, 0, skin);
        object.SetCastShadow(probeLighting);
        return value;
    }
};

Art::Art() = default;
Art::~Art() = default;
bool Art::supportsDDGI() const { return state_ && state_->probeLighting; }
bool Art::pickupRendered(const wi::scene::Scene& scene, size_t index) const {
    const auto id = state_->placements.at(index).item.id;
    const auto* object = scene.objects.GetComponent(id);
    return object && object->IsRenderable();
}
bool Art::hasStrata() const { return state_ && !state_->strata.assets.empty(); }
void Art::setParallax(Scene& scene, bool enabled) {
    auto& strata = state_->strata;
    if (strata.parallax == enabled) return;
    strata.parallax = enabled;
    if (!hasStrata()) return;
    for (size_t i = 0; i < scene.materials.GetCount(); ++i) {
        auto& m = scene.materials[i];
        if (m.parallaxOcclusionMapping > 0 && m.textures[MaterialComponent::DISPLACEMENTMAP].resource.IsValid()) {
            m.shaderType = enabled ? MaterialComponent::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING : MaterialComponent::SHADERTYPE_PBR;
            m.SetDirty();
        }
    }
}
void Art::setLighting(float brightness, float range) {
    state_->lightGain = brightness;
    state_->rangeScale = range;
}
const WeaponVisualStats& Art::weaponStats() const { return state_->viewWeapon.stats; }
const EnemyAttackStats& Art::enemyAttackStats() const { return state_->enemyEffects.stats; }
const FootstepStats& Art::footstepStats() const { return state_->footsteps.stats; }
const ImpactStats& Art::impactStats() const { return state_->impacts.stats; }
unsigned Art::liveImpactMaterials(const Scene& scene) const { return state_->impacts.liveMaterials(scene); }

void Art::load(wi::scene::Scene &scene, const std::filesystem::path &content, const Data &level, bool shadows, bool useStrata, bool skeletal) {
    state_ = std::make_unique<Impl>();
    auto &state = *state_;
    state.content = content;
    const auto track = int(level.entities.front().number("sounds"));
    if (track > 0 && track < 100) {
        const auto name = std::string("track")+(track < 10 ? "0" : "")+std::to_string(track)+".ogg";
        const auto file = content / "visual" / "music" / name;
        if (fs::exists(file) && wi::audio::CreateSound(file.u8string(), &state.music)) {
            state.musicVoice.SetLooped(true);
            if (wi::audio::CreateSoundInstance(&state.music,&state.musicVoice)) {
                wi::audio::SetVolume(.20f,&state.musicVoice);
                wi::audio::Play(&state.musicVoice);
            }
        }
    }
    state.probeLighting = level.name == "e1m1";
    if (state.probeLighting && useStrata) state.strata.open(content / "visual" / "strata" / level.name);
    room::readScene(scene, content / "visual" / "maps" / (level.name + ".wiscene"));
    state.placements.resize(level.entities.size());
    // Older cooked maps embedded the BSP lightmap in the secondary occlusion slot.
    wi::graphics::Texture atlas;
    size_t mapped = 0;
    for (size_t i = 0; i < scene.materials.GetCount(); ++i) {
        auto &material = scene.materials[i];
        auto &occlusion = material.textures[MaterialComponent::OCCLUSIONMAP];
        if (!state.probeLighting && occlusion.resource.IsValid())
            atlas = occlusion.resource.GetTexture();
        material.textures[MaterialComponent::OCCLUSIONMAP] = {};
        material.SetOcclusionEnabled_Secondary(false);
        material.SetCastShadow(true);
        material.reflectance = 0;
        material.roughness = 1;
        const auto *name = scene.names.GetComponent(scene.materials.GetEntity(i));
        if (state.probeLighting && name && applyQuakeSurface(material, name->name, content / "visual" / "surfaces" / level.name)) {
            state.animatedSurfaces.push_back(scene.materials.GetEntity(i));
            continue;
        }
        if (name && state.strata.apply(material, level.name, name->name)) ++mapped;
        if (!state.probeLighting) {
            material.textures[MaterialComponent::EMISSIVEMAP] = material.textures[MaterialComponent::BASECOLORMAP];
            material.SetEmissiveColor({1, 1, 1, .42f});
        }
        if (!state.probeLighting)
            material.SetBaseColor({1.9f, 1.9f, 1.9f, 1});
    }
    if (!state.strata.assets.empty() && mapped != state.strata.assets.at(level.name).size())
        throw std::runtime_error("E1M1 scene and Strata material names disagree: " + std::to_string(mapped));
    if (atlas.IsValid()) {
        for (size_t i = 0; i < scene.meshes.GetCount(); ++i) {
            auto &mesh = scene.meshes[i];
            if (!mesh.vertex_uvset_1.empty()) {
                mesh.vertex_atlas = mesh.vertex_uvset_1;
                mesh.CreateRenderData();
            }
        }
    }
    for (size_t i = 0; i < scene.objects.GetCount(); ++i) {
        auto &object = scene.objects[i];
        object.lightmap = atlas;
        object.SetCastShadow(true);
        Id id = scene.objects.GetEntity(i);
        const auto *name = scene.names.GetComponent(id);
        if (!name)
            continue;
        const auto separator = name->name.rfind('_');
        if (separator == std::string::npos)
            continue;
        const auto suffix = name->name.substr(separator + 1);
        if (suffix.empty() || suffix.find_first_not_of("0123456789") != std::string::npos)
            continue;
        const size_t index = size_t(std::stoul(suffix));
        if (index >= level.entities.size() ||
            name->name.substr(0, separator) != level.entities[index].get("classname"))
            continue;
        auto &p = state.placements[index];
        p.brush = id;
        p.rest = scene.transforms.GetComponent(id)->translation_local;
    }
    if (state.probeLighting && skeletal) {
        for (auto species : {"soldier", "dog", "ogre", "shambler"}) {
            const auto file = content / "visual" / "monsters" / (std::string(species) + ".wiscene");
            if (fs::exists(file)) state.rigs[species].load(scene, file);
        }
    }
    const bool metalKeys = !level.entities.empty() && level.entities.front().number("worldtype") == 1;
    for (size_t i = 0; i < level.entities.size(); ++i) {
        const auto &e = level.entities[i];
        auto &p = state.placements[i];
        p.kind = e.get("classname");
        if (state.rigs.count("soldier") && e.brush >= 0) {
            const bool mover = p.kind.rfind("func_door", 0) == 0 || p.kind == "func_plat" ||
                               p.kind == "func_train" || p.kind == "func_button";
            if (mover || p.kind == "worldspawn" || p.kind == "func_wall" || p.kind == "func_bossgate") {
                p.corpseCollider = room::createBrushCollider(scene, level.brushes.at(e.brush).triangles, mover);
                // Render scenes register every mesh with the ray tracing backend, including hidden colliders.
                if (p.corpseCollider) {
                    // This copy of the BSP participates only in client-side corpse contacts.
                    auto& contact = *scene.rigidbodies.GetComponent(p.corpseCollider);
                    contact.friction = 1.15f;
                    contact.restitution = 0.f;
                    scene.objects.GetComponent(p.corpseCollider)->SetRenderable(false);
                    scene.objects.GetComponent(p.corpseCollider)->SetCastShadow(false);
                    auto& mesh = *scene.meshes.GetComponent(p.corpseCollider);
                    mesh.SetRenderable(false);
                    mesh.CreateRenderData();
                }
            }
        }
        p.origin = e.origin;
        p.angle = -XMConvertToRadians(e.number("angle"));
        if (state.probeLighting && (p.kind == "light" || p.kind.rfind("light_", 0) == 0))
            createMapLight(scene, e, p, shadows);
        const auto d = decoration(e, metalKeys);
        if (!d.asset.empty()) {
            p.item = state.instance(scene, d.asset, d.skin);
            p.spin = d.spin;
            pose(scene, p.item.id, xyz(p.origin), yaw(p.angle));
        }
        if (p.brush && p.kind.rfind("trigger_", 0) == 0)
            scene.objects.GetComponent(p.brush)->SetRenderable(false);
    }
    for (size_t i = 0; i < state.guns.size(); ++i) {
        state.guns[i] = state.instance(scene, viewGuns[i]);
        if (state.probeLighting) {
            scene.layers.GetComponent(state.guns[i].id)->layerMask &= ~1u;
            const auto& g = state.guns[i];
            const auto& source = *g.model->source->meshes.GetComponent(g.model->sourceMesh);
            auto& mesh = *scene.meshes.GetComponent(scene.objects.GetComponent(g.id)->meshID);
            mesh.morph_targets = source.morph_targets;
            for (auto& morph : mesh.morph_targets) {
                if (morph.vertex_positions.size() != mesh.vertex_positions.size())
                    throw std::runtime_error("Incomplete weapon pose");
                morph.weight = 0;
            }
            mesh.CreateRenderData();
            state.barrelRings[i].bind(mesh);
        }
        scene.objects.GetComponent(state.guns[i].id)->SetCastShadow(false);
        scene.objects.GetComponent(state.guns[i].id)->SetRenderable(false);
        auto file = content / "visual" / "audio" / "weapons" / (fireSounds[i] + ".wav");
        if (wi::audio::CreateSound(file.u8string(), &state.sounds[i]) &&
            wi::audio::CreateSoundInstance(&state.sounds[i], &state.voices[i]))
            wi::audio::SetVolume(0.55f, &state.voices[i]);
    }
    state.enemyEffects.load(scene, content / "visual" / "audio");
    if (state.probeLighting) {
        state.viewWeapon.load(scene);
        state.footsteps.load(scene, content / "visual" / "audio" / "footsteps");
        state.impacts.load(content / "visual" / "audio" / "impacts");
    }
    state.explosion = spriteFrames(scene, content / "visual" / "sprites" / "s_explod");
    state.spark = spriteFrames(scene, content / "visual" / "sprites" / "s_light");
    if (wi::audio::CreateSound((content / "visual" / "audio" / "weapons" / "r_exp3.wav").u8string(),
                               &state.explosionSound) &&
        wi::audio::CreateSoundInstance(&state.explosionSound, &state.explosionVoice))
        wi::audio::SetVolume(0.45f, &state.explosionVoice);
    auto &weather = scene.weathers.GetCount() ? scene.weathers[0] : scene.weathers.Create(wi::ecs::CreateEntity());
    weather.ambient = state.probeLighting ? XMFLOAT3{.18f, .18f, .2f} : XMFLOAT3{.4f, .4f, .4f};
    const auto& world = level.entities.front();
    if (state.probeLighting && world.number("_sunlight") > 0) {
        XMFLOAT3 tint{255,255,255};
        std::istringstream color(world.get("_sunlight_color"));
        XMFLOAT3 authored{};
        if (color >> authored.x >> authored.y >> authored.z) tint = authored;
        tint = {tint.x/255.f,tint.y/255.f,tint.z/255.f};
        const auto sun = scene.Entity_CreateLight("BSP daylight", {}, tint, world.number("_sunlight")/64.f,
                                                   0, LightComponent::DIRECTIONAL);
        scene.lights.GetComponent(sun)->SetCastShadow(shadows);
        const float skyFill = world.number("_sunlight2")/512.f;
        weather.ambient = {.18f+skyFill*tint.x,.18f+skyFill*tint.y,.2f+skyFill*tint.z};
    }
    weather.horizon = {0.13f, 0.14f, 0.17f};
    weather.zenith = {0.065f, 0.075f, 0.11f};
}

void Art::update(Scene &scene, const Frame &snapshot, const CameraComponent &camera, float dt, bool resetMotion,
                 unsigned surfaceTick, int cameraContents) {
    if (!state_)
        return;
    auto &s = *state_;
    if (s.probeLighting) {
        s.footsteps.update(scene,camera,snapshot);
        s.impacts.update(scene,camera,snapshot);
        auto& weather = scene.weathers[0];
        const bool submerged = cameraContents == -3 || cameraContents == -4 || cameraContents == -5;
        weather.fogStart = submerged ? .18f : 100.f;
        weather.fogDensity = submerged ? (cameraContents == -3 ? .13f : .23f) : 0.f;
        switch (cameraContents) {
        case -3: weather.horizon = {.055f, .115f, .105f}; break;
        case -4: weather.horizon = {.12f, .135f, .025f}; break;
        case -5: weather.horizon = {.32f, .075f, .015f}; break;
        default: weather.horizon = {.13f, .14f, .17f}; break;
        }
    }
    const auto& frame = snapshot.combat;
    const auto& offsets = snapshot.offsets;
    const auto& visible = snapshot.visible;
    const auto tick = snapshot.tick;
    const float phase = (surfaceTick % 960) / 960.f;
    for (auto id : s.animatedSurfaces) {
        auto& m = *scene.materials.GetComponent(id);
        if (m.texMulAdd.z != phase) {
            m.texMulAdd.z = phase;
            m.SetDirty();
        }
    }
    const float clock = tick / 60.f;
    for (size_t i = 0; i < s.placements.size(); ++i) {
        auto &p = s.placements[i];
        const bool on = i >= visible.size() || visible[i];
        if (p.light) {
            auto& light = *scene.lights.GetComponent(p.light);
            light.intensity = on ? p.intensity * s.lightGain * styleIntensity(p.style, tick) : 0;
            light.range = p.range * s.rangeScale;
        }
        const arena::Vec move = i < offsets.size() ? offsets[i] : arena::Vec{};
        if (p.corpseCollider && !on) {
            scene.Entity_Remove(p.corpseCollider);
            p.corpseCollider = 0;
        }
        if (p.corpseCollider) {
            auto& collider = *scene.transforms.GetComponent(p.corpseCollider);
            if (collider.translation_local.x != move.x || collider.translation_local.y != move.y ||
                collider.translation_local.z != move.z) {
                collider.translation_local = xyz(move);
                collider.SetDirty();
            }
        }
        if (p.brush) {
            const bool solidVisible = on && p.kind.rfind("trigger_", 0) != 0;
            scene.objects.GetComponent(p.brush)->SetRenderable(solidVisible);
            auto &t = *scene.transforms.GetComponent(p.brush);
            t.translation_local = {p.rest.x + move.x, p.rest.y + move.y, p.rest.z + move.z};
            t.SetDirty();
        }
        if (!p.item.id)
            continue;
        scene.objects.GetComponent(p.item.id)->SetRenderable(on);
        if (!on)
            continue;
        const auto *clip = p.item.model->clip({p.kind == "monster_boss" ? "walk" : "flame", "frame"});
        const float phase = clock + float(i % 11) * 0.1f;
        p.item.show(scene, clip ? clip->sample(phase, true) : 0);
        auto pos = shifted(p.origin, move);
        if (p.spin)
            pos.y += 0.08f * std::sin(phase * 2);
        pose(scene, p.item.id, pos, yaw(p.angle + (p.spin ? clock * 1.5f : 0)));
    }
    std::set<int> present;
    for (const auto &actor : frame.enemies) {
        present.insert(actor.id);
        auto [it, created] = s.enemies.try_emplace(actor.id);
        auto &enemy = it->second;
        if (created) {
            std::string asset = actor.kind == arena::Species::Ogre       ? "ogre"
                                : actor.kind == arena::Species::Shambler ? "shambler"
                                : actor.kind == arena::Species::Dog ? "dog"
                                                                         : "soldier";
            if (!actor.placementGuid.empty() &&
                actor.placementGuid.find_first_not_of("0123456789") == std::string::npos) {
                size_t index = std::stoul(actor.placementGuid);
                if (index < s.placements.size()) {
                    auto model = enemyModels.find(s.placements[index].kind);
                    if (model != enemyModels.end())
                        asset = model->second;
                }
            }
            if (auto rig = s.rigs.find(asset); rig != s.rigs.end())
                enemy.skinned.spawn(scene, rig->second, asset);
            else enemy.object = s.instance(scene, asset);
        }
        if (enemy.skinned.root) {
            if (enemy.skinned.preparingRagdoll && actor.intent != arena::Intent::Dead) {
                const auto* rig = enemy.skinned.rig;
                const bool dog = enemy.skinned.dog;
                enemy.skinned.remove(scene);
                enemy.skinned = {};
                enemy.skinned.spawn(scene, *rig, dog ? "dog" : "soldier");
            }
            enemy.skinned.update(scene, actor, tick, dt);
            continue;
        }
        if (created || enemy.intent != actor.intent) {
            enemy.since = tick;
            enemy.intent = actor.intent;
        }
        const auto *clip = enemyClip(*enemy.object.model, actor.intent);
        enemy.object.show(
            scene, clip ? clip->sample((tick - enemy.since) / 60.f, actor.intent != arena::Intent::Dead) : 0);
        auto pos = xyz(actor.feet);
        pos.y -= enemy.object.model->bottom;
        pose(scene, enemy.object.id, pos, yaw(actor.yaw));
    }
    for (auto it = s.enemies.begin(); it != s.enemies.end();) {
        if (present.count(it->first)) {
            ++it;
            continue;
        }
        if (it->second.skinned.root) it->second.skinned.remove(scene);
        else scene.Entity_Remove(it->second.object.id);
        it = s.enemies.erase(it);
    }
    const size_t equipped = std::min(size_t(frame.self.weapon), s.guns.size() - 1);
    const bool resetPose = resetMotion || s.lastEquipped != equipped || frame.self.hp <= 0;
    if (resetPose) s.shooting = false;
    s.lastEquipped = equipped;
    const bool fired = s.initialized && frame.self.fired > s.lastFire;
    if (fired) {
        s.firedAt = tick;
        s.shooting = true;
        auto &voice = s.voices[equipped];
        if (voice.IsValid()) {
            wi::audio::Stop(&voice);
            wi::audio::Play(&voice);
        }
    }
    s.initialized = true;
    s.lastFire = frame.self.fired;
    const auto f = XMVector3Normalize(XMLoadFloat3(&camera.At));
    const auto right = XMVector3Normalize(XMVector3Cross(XMLoadFloat3(&camera.Up), f));
    const auto up = XMVector3Cross(f, right);
    XMFLOAT4 q;
    XMStoreFloat4(&q, XMQuaternionRotationMatrix(XMMATRIX(right, up, f, XMVectorSet(0, 0, 0, 1))));
    XMFLOAT3 eye;
    XMStoreFloat3(&eye, XMLoadFloat3(&camera.Eye) + f * 0.08f);
    for (size_t i = 0; i < s.guns.size(); ++i) {
        const auto &g = s.guns[i];
        auto *object = scene.objects.GetComponent(g.id);
        object->SetRenderable(i == equipped && frame.self.hp > 0);
        if (i != equipped || frame.self.hp <= 0)
            continue;
        const Clip *clip = g.model->clip({"shot"});
        const float elapsed = (tick - s.firedAt) / 60.f;
        s.shooting = s.shooting && clip && !clip->times.empty() && elapsed < clip->times.back();
        const auto targetFrame = s.shooting ? clip->sample(elapsed, false) : 0;
        if (s.probeLighting) {
            auto& mesh = *scene.meshes.GetComponent(object->meshID);
            const float blend = 1 - std::exp(-20.f * dt);
            for (size_t j = 0; j < mesh.morph_targets.size(); ++j) {
                auto& w = mesh.morph_targets[j].weight;
                if (resetPose) w = 0;
                w += (float(j + 1 == targetFrame) - w) * blend;
                if (w < .0001f) w = 0;
            }
        } else {
            g.show(scene, targetFrame);
            pose(scene, g.id, eye, q);
        }
    }
    if (s.probeLighting) {
        const auto id = s.guns[equipped].id;
        const auto& mesh = *scene.meshes.GetComponent(scene.objects.GetComponent(id)->meshID);
        auto barrel = s.barrelRings[equipped].pose(mesh);
        s.viewWeapon.update(scene, id, barrel, camera, frame.self, snapshot.motion, tick, fired, resetMotion, dt);
    }
    std::set<unsigned> live;
    for (const auto &projectile : frame.shots) {
        live.insert(projectile.id);
        auto [it, created] = s.shots.try_emplace(projectile.id);
        if (created)
            it->second = s.instance(scene, shotModels.at(size_t(projectile.kind)));
        auto &t = *scene.transforms.GetComponent(it->second.id);
        auto p = xyz(projectile.position);
        XMFLOAT4 orientation = t.rotation_local;
        const XMVECTOR fromEye = XMLoadFloat3(&p) - XMLoadFloat3(&camera.Eye);
        const float distanceFromEye = XMVectorGetX(XMVector3Length(fromEye));
        if (!created || distanceFromEye < 3.f) {
            const XMVECTOR delta = created ? f : XMLoadFloat3(&p) - XMLoadFloat3(&t.translation_local);
            if (XMVectorGetX(XMVector3LengthSq(delta)) > 1e-8f) {
                XMFLOAT3 dir;
                XMStoreFloat3(&dir, XMVector3Normalize(delta));
                XMStoreFloat4(&orientation,
                              XMQuaternionRotationRollPitchYaw(-std::asin(std::clamp(dir.y, -1.f, 1.f)),
                                                               std::atan2(dir.x, dir.z), 0));
            }
        }
        pose(scene, it->second.id, p, orientation);
        // A newly fired missile can overlap the near plane before its first pair of server positions.
        // The view weapon supplies the muzzle at this distance; draw the world model as it leaves it.
        scene.objects.GetComponent(it->second.id)->SetRenderable(distanceFromEye > 1.65f);
    }
    for (auto it = s.shots.begin(); it != s.shots.end();) {
        if (live.count(it->first)) {
            ++it;
            continue;
        }
        scene.Entity_Remove(it->second.id);
        it = s.shots.erase(it);
    }
    s.enemyEffects.update(scene, camera, frame.effects);
    std::set<unsigned> effects;
    for (const auto &effect : frame.effects) {
        if (effect.attack != arena::AttackCue::None && effect.kind == arena::Effect::Impact)
            continue; // Contact particles and launch bursts have their own positions.
        effects.insert(effect.id);
        auto [it, created] = s.bursts.try_emplace(effect.id);
        auto &burst = it->second;
        const bool beam = effect.kind == arena::Effect::Lightning;
        const bool explosion = effect.kind == arena::Effect::Explosion;
        if (created) {
            burst.born = tick;
            if (beam) {
                burst.bolt = s.instance(scene, "bolt2");
                burst.object = burst.bolt.id;
            } else
                burst.object = scene.Entity_CreateObject(explosion ? "Explosion" : "Impact");
            scene.objects.GetComponent(burst.object)->SetCastShadow(false);
            if (explosion && s.explosionVoice.IsValid()) {
                wi::audio::Stop(&s.explosionVoice);
                wi::audio::Play(&s.explosionVoice);
            }
        }
        const auto start = xyz(effect.from), end = xyz(effect.to);
        if (beam) {
            auto delta = XMLoadFloat3(&end) - XMLoadFloat3(&start);
            const float length = XMVectorGetX(XMVector3Length(delta));
            if (length <= 0.0001f)
                continue;
            XMFLOAT3 dir;
            XMStoreFloat3(&dir, delta / length);
            XMFLOAT4 orientation;
            XMStoreFloat4(&orientation,
                          XMQuaternionRotationRollPitchYaw(-std::asin(std::clamp(dir.y, -1.f, 1.f)),
                                                           std::atan2(dir.x, dir.z), 0));
            const auto *clip = burst.bolt.model->clip({"light"});
            burst.bolt.show(scene, clip ? clip->sample(clock, true) : 0);
            pose(scene, burst.object, start, orientation);
            auto &t = *scene.transforms.GetComponent(burst.object);
            t.scale_local.z = length;
            t.SetDirty();
            t.UpdateTransform();
        } else {
            const auto &images = explosion ? s.explosion : s.spark;
            const size_t index = explosion ? std::min<size_t>((tick - burst.born) / 2, images.size() - 1) : 0;
            scene.objects.GetComponent(burst.object)->meshID = images[index];
            pose(scene, burst.object, end, q, explosion ? 1.f : 0.18f);
        }
    }
    for (auto it = s.bursts.begin(); it != s.bursts.end();) {
        if (effects.count(it->first)) {
            ++it;
            continue;
        }
        scene.Entity_Remove(it->second.object);
        it = s.bursts.erase(it);
    }
}

void Art::peers(Scene &scene, const std::map<int, arena::Vec> &feet, unsigned tick) {
    if (!state_)
        return;
    auto &state = *state_;
    for (const auto &[id, position] : feet) {
        auto [it, created] = state.players.try_emplace(id);
        auto &player = it->second;
        if (created)
            player.object = state.instance(scene, "player");
        const float dx = position.x - player.feet.x, dz = position.z - player.feet.z;
        if (!created && dx * dx + dz * dz > 0.00001f) {
            player.heading = std::atan2(dx, dz);
            player.lastMoved = tick;
            player.moving = true;
        }
        player.feet = position;
        if (tick - player.lastMoved > 8)
            player.moving = false;
        const auto *clip = player.object.model->clip({player.moving ? "rockrun" : "stand"});
        player.object.show(scene, clip ? clip->sample(tick / 60.f, true) : 0);
        auto pos = xyz(position);
        pos.y -= player.object.model->bottom;
        pose(scene, player.object.id, pos, yaw(player.heading));
    }
    for (auto it = state.players.begin(); it != state.players.end();) {
        if (feet.count(it->first)) {
            ++it;
            continue;
        }
        scene.Entity_Remove(it->second.object.id);
        it = state.players.erase(it);
    }
}
} // namespace episode
