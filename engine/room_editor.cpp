// Project commands for the Windows Wicked Editor. Ordinary startup still uses its native entry point.
#include "stdafx.h"
#include "room_map.h"
#include "ModelImporter.h"
#include "quake_import.h"
#include <shellapi.h>
#include <objbase.h>
#include <filesystem>
#include <stdexcept>

extern Editor editor;
void authorArena(wi::scene::Scene&);
int WINAPI WickedEditorMain(HINSTANCE, HINSTANCE, PWSTR, int);
namespace fs = std::filesystem;
using namespace DirectX;
using namespace wi::scene;
using wi::ecs::Entity;

namespace {
std::wstring command;
fs::path source, destination;
int commandResult = 1;
bool waitingForFrame = false;

std::string newGuid() {
    GUID id{};
    wchar_t text[39]{};
    if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, text, 39)) throw std::runtime_error("GUID allocation failed");
    std::wstring_view value(text + 1, 36);
    std::string result(value.begin(), value.end());
    std::transform(result.begin(), result.end(), result.begin(), [](char c) { return char(std::tolower(c)); });
    return result;
}

Entity marker(Scene& scene, const char* name, XMFLOAT3 position, float yaw = 0) {
    auto id = wi::ecs::CreateEntity();
    scene.names.Create(id).name = name;
    auto& t = scene.transforms.Create(id);
    t.translation_local = position;
    XMStoreFloat4(&t.rotation_local, XMQuaternionRotationRollPitchYaw(0, yaw, 0));
    t.UpdateTransform();
    return id;
}

Entity cube(Scene& scene, const char* name, XMFLOAT3 center, XMFLOAT3 half, XMFLOAT4 color) {
    auto id = scene.Entity_CreateCube(name);
    auto* t = scene.transforms.GetComponent(id);
    t->Scale(half);
    t->Translate(center);
    t->UpdateTransform();
    auto* m = scene.materials.GetComponent(id);
    m->SetBaseColor(color);
    m->roughness = 0.65f;
    return id;
}

auto& tag(Scene& scene, Entity id, const char* type, const char* shape,
          MetadataComponent::Preset preset = MetadataComponent::Preset::Custom) {
    auto& m = scene.metadatas.Create(id);
    m.preset = preset;
    m.string_values.set("game.type", type);
    m.string_values.set("game.guid", newGuid());
    m.string_values.set("game.collider", shape);
    return m;
}

void addPatrol(Scene& s) {
    for (size_t i=0; i<s.metadatas.GetCount(); ++i)
        if (s.metadatas[i].string_values.get("game.type")=="PatrolNPC") throw std::runtime_error("Patrol already exists");
    const auto nearPoint = tag(s, marker(s, "Patrol point - entrance", {0,0,-0.4f}), "PatrolPoint", "none").string_values.get("game.guid");
    const auto farPoint = tag(s, marker(s, "Patrol point - rear", {0,0,4.2f}), "PatrolPoint", "none").string_values.get("game.guid");
    const Entity npc = marker(s, "Patrol robot", {0,0,4.2f}, XM_PI);
    auto& metadata = tag(s,npc,"PatrolNPC","character_capsule");
    metadata.string_values.set("game.route0",nearPoint);
    metadata.string_values.set("game.route1",farPoint);
    const XMFLOAT4 body{0.87f,0.64f,0.16f,1}, trim{0.13f,0.17f,0.2f,1};
    auto part=[&](const char* name, XMFLOAT3 center, XMFLOAT3 half, XMFLOAT4 color) {
        s.Component_Attach(cube(s,name,center,half,color),npc,true);
    };
    part("Patrol chassis",{0,0.87f,0},{0.23f,0.40f,0.18f},body);
    part("Patrol head",{0,1.51f,0},{0.22f,0.20f,0.18f},trim);
    part("Patrol visor",{0,1.54f,0.19f},{0.16f,0.06f,0.025f},{0.18f,0.86f,0.98f,1});
    for (float x : {-0.14f,0.14f}) part("Patrol leg",{x,0.24f,0},{0.085f,0.23f,0.12f},trim);
}

void author(Scene& s) {
    const XMFLOAT4 steel{0.12f,0.19f,0.24f,1}, teal{0.05f,0.48f,0.55f,1};
    auto solid = [&](const char* name, XMFLOAT3 pos, XMFLOAT3 half, XMFLOAT4 color) {
        tag(s, cube(s, name, pos, half, color), "StaticBox", "box");
    };
    solid("Platform", {0,-0.5f,0}, {6,0.5f,5}, {0.38f,0.44f,0.45f,1});
    solid("Left post", {-1.08f,1.57f,2}, {0.17f,1.57f,0.26f}, steel);
    solid("Right post", {1.08f,1.57f,2}, {0.17f,1.57f,0.26f}, steel);
    solid("Lintel", {0,3.22f,2}, {1.25f,0.12f,0.26f}, steel);
    auto door = cube(s, "Sliding door", {0,1.5f,2}, {0.85f,1.5f,0.16f}, teal);
    tag(s, door, "Door", "box").float_values.set("game.travel", 2.4f);
    auto box = cube(s, "Falling box", {-1.5f,4,0}, {0.5f,0.5f,0.5f}, {0.98f,0.32f,0.045f,1});
    tag(s, box, "DynamicBox", "box");
    auto spawn = marker(s, "Player start", {4.5f,1.75f,-4.5f}, -0.61f);
    tag(s, spawn, "SpawnPoint", "none", MetadataComponent::Preset::Player);

    auto group = marker(s, "Supply rack origin", {2,0,1}, XM_PIDIV2);
    auto battery = cube(s, "Battery pickup", {2,0.42f,-0.45f}, {0.18f,0.42f,0.30f}, {0.45f,0.86f,0.16f,1});
    s.Component_Attach(battery, group, true);
    tag(s, battery, "PickupItem", "trigger_box", MetadataComponent::Preset::Pickup)
        .string_values.set("game.definition", "battery.v1");
    auto cap = cube(s, "Battery terminal", {0,1.1f,0}, {0.50f,0.10f,0.50f}, steel);
    s.Component_Attach(cap, battery, true);
    s.Entity_CreateLight("Key", {-3,6,-3}, {1,0.91f,0.76f}, 80, 20);
    s.Entity_CreateLight("Rim", {4,4,4}, {0.68f,0.84f,1}, 45, 16);
    auto& w = s.weathers.Create(wi::ecs::CreateEntity());
    w.ambient = {0.22f,0.24f,0.28f};
    w.horizon = {0.22f,0.30f,0.35f};
    w.zenith = {0.15f,0.21f,0.28f};
    addPatrol(s);
}

void CALLBACK runCommand(HWND, UINT, UINT_PTR timer, DWORD) {
    auto& component = editor.renderComponent;
    editor.is_window_active = true;
    if (editor.GetActivePath() != &component || !component.renderPath ||
        !component.renderPath->GetLastPostprocessRT() || !component.renderPath->GetLastPostprocessRT()->IsValid()) return;
    try {
        if (command == L"--open-room") {
            KillTimer(nullptr, timer);
            component.Open(source.u8string());
            commandResult = 0;
            return;
        }
        auto& scene = component.GetCurrentScene();
        if (!waitingForFrame) {
            scene.Clear();
            if (command == L"--create-room" || command == L"--create-arena") {
                if (fs::exists(destination)) throw std::runtime_error("Creation needs a new filename; export an existing map to keep its GUIDs");
                if (command == L"--create-arena") authorArena(scene); else author(scene);
            } else if (command == L"--import-quake-glb") {
                if (source.extension() != ".glb") throw std::runtime_error("Expected a .glb source");
                wi::resourcemanager::SetMode(wi::resourcemanager::Mode::EMBED_FILE_DATA);
                component.generalWnd.saveModeComboBox.SetSelectedByUserdataWithoutCallback(
                    uint64_t(wi::resourcemanager::Mode::EMBED_FILE_DATA));
                ImportModel_GLTF(source.u8string(),scene);
                if (scene.meshes.GetCount()==0) throw std::runtime_error("GLB import produced no meshes");
            } else if (command == L"--add-room-patrol") {
                room::readScene(scene,source);
                addPatrol(scene);
            } else if (command == L"--export-room") {
                // Read the authored transforms exactly as the runtime client does.
                room::readScene(scene, source);
            } else {
                wi::Archive check(source.u8string(), true, false);
                if (source.extension() != ".wiscene" || !check.IsOpen())
                    throw std::runtime_error("Cannot open scene: " + source.u8string());
                component.Open(source.u8string());
            }
            waitingForFrame = true;
            // Saving needs the editor's rendered thumbnail. Export samples the initial
            // transforms immediately, before the next editor simulation frame.
            if (command != L"--export-room") return;
        }
        if (command == L"--resave-room" && component.GetCurrentEditorScene().path != source.u8string()) return;
        if (command == L"--export-room") {
            room::writeManifest(room::inspectScene(scene).map, destination);
        } else {
            if (command != L"--import-quake-glb") room::inspectScene(scene);
            if (destination.extension() != ".wiscene") throw std::runtime_error("Expected a .wiscene destination");
            const auto temp = destination.parent_path() / (newGuid() + ".wiscene");
            try {
                component.Save(temp.u8string());
                if (command == L"--import-quake-glb") {
                    // This batch process exits after verification. Require resources to reload from the new archive.
                    wi::resourcemanager::Clear();
                    Scene reopened;
                    room::readScene(reopened,temp);
                    quake_import::verifyScene(scene,reopened);
                }
                const DWORD flags = MOVEFILE_WRITE_THROUGH | (command == L"--create-room" || command == L"--create-arena" ? 0 : MOVEFILE_REPLACE_EXISTING);
                if (!fs::is_regular_file(temp) || !fs::file_size(temp) || !MoveFileExW(temp.c_str(), destination.c_str(), flags))
                    throw std::runtime_error("Cannot publish scene: " + destination.u8string());
            } catch (...) { std::error_code ec; fs::remove(temp, ec); throw; }
        }
        commandResult = 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Room editor: %s\n", e.what());
        wilog_error("Room editor: %s", e.what());
    }
    KillTimer(nullptr, timer);
    editor.exit_requested = true;
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show) {
    const auto bin = fs::u8path(wi::helper::GetExecutablePath()).parent_path();
    wi::renderer::SetShaderSourcePath((bin / "shaders").generic_u8string() + "/");
    wi::renderer::SetShaderPath((bin / "shadercache").generic_u8string() + "/");
    int count = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &count);
    if (count > 1) command = argv[1];
    bool batch = command == L"--create-arena" || command == L"--create-room" || command == L"--resave-room" || command == L"--export-room" || command == L"--add-room-patrol" || command == L"--import-quake-glb";
    bool open = command == L"--open-room";
    if (batch || open) {
        const bool single = open || command == L"--create-room" || command == L"--create-arena";
        if (count != (single ? 3 : 4)) { LocalFree(argv); return 2; }
        if (command != L"--create-room" && command != L"--create-arena") source = fs::absolute(argv[2]);
        if (!open) destination = fs::absolute(argv[single ? 2 : 3]);
        if (!SetTimer(nullptr, 0, 100, runCommand)) { LocalFree(argv); return 1; }
    }
    LocalFree(argv);
    wchar_t empty[] = L"";
    const int result = WickedEditorMain(instance, previous, batch || open ? empty : args, batch ? SW_HIDE : show);
    return batch ? commandResult : result;
}
