#include "WickedEngine.h"
#include "room_host.h"
#include "room_hud.h"
#include "client.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <string_view>
#include <utility>

namespace fs = std::filesystem;
using namespace DirectX;
using namespace wi::scene;

class Client final : public wi::Application {
public:
    std::unique_ptr<Scene> visualScene;
    wi::RenderPath3D path;
    std::unique_ptr<room::RoomHost> host;
    std::unique_ptr<pickup::Client> replica;
    pickup::ConnectionId peer = 0;
    pickup::EntityId focused = 0;
    std::vector<pickup::PickupRequest> requests;
    std::map<pickup::EntityId, wi::ecs::Entity> visuals;
    RoomHud hud;
    room::SceneMap placements;
    wi::ecs::Entity box{}, door{}, pickup{};
    XMFLOAT3 boxScale{}, doorScale{};
    int verifyHz = 0;
    unsigned frames = 0;
    bool paused = false;
    bool closedRay = false, middlePose = false;
    std::array<bool, 256> keys{};
    float yaw = 0, pitch = 0;
    bool captured = false, aimFrameSaved = false, takenFrameSaved = false, replayPassed = false, samePickup = false;
    unsigned focusedTicks = 0, deliveredEvents = 0, collectedTick = 0;
    uint64_t samplePeak = 0;
    size_t consumedSounds = 0;
    double accumulator = 0;
    fs::path directory;
    enum class FileAction { None, Save, LoadQuick, LoadCheckpoint };
    FileAction fileAction = FileAction::None;
    bool doorFocused = false, doorRequested = false;
    unsigned ranTicks = 0;
    bool savedForty = false, loadedForty = false, verifiedModel = false, attemptedReload = false;
    bool restoredFrame = false;
    wi::graphics::Texture verifyBackBuffer;
    std::wstring status;
    float statusSeconds = 0;

    fs::path slot(bool checkpoint) const {
        fs::path folder = directory / "saves";
        if (verifyHz) folder /= "verify-" + std::to_string(verifyHz);
        return folder / (checkpoint ? "door-40.json" : "quick.json");
    }

    void notice(std::wstring text) {
        status = std::move(text);
        statusSeconds = 3;
    }

    bool atForty() {
        const auto& gate = placements.map.first("Door");
        const float x = gate.position.x + gate.travel * 0.4f;
        return host->doorActivated() && host->doorStep() == room::doorCheckpointTick &&
            std::abs(host->pose().door.x - x) < 0.0001f &&
            host->rayHitsDoor(x + gate.half.x - 0.04f) && !host->rayHitsDoor(x + gate.half.x + 0.04f) &&
            host->rayHitsDoor(x - gate.half.x + 0.04f) && !host->rayHitsDoor(x - gate.half.x - 0.04f);
    }

    bool saveSlot(bool checkpoint) {
        try {
            room::writeSave(host->captureSave(), slot(checkpoint));
            notice(checkpoint ? L"Сохранено · дверь открыта на 40%" : L"Игра сохранена");
            return true;
        } catch (const std::exception& e) {
            wilog_error("Save: %s", e.what());
            notice(L"Не удалось сохранить игру");
            return false;
        }
    }

    void handleFileAction() {
        const auto action = std::exchange(fileAction, FileAction::None);
        if (action == FileAction::None) return;
        if (action == FileAction::Save) {
            saveSlot(false);
            return;
        }
        try {
            const bool checkpoint = action == FileAction::LoadCheckpoint;
            auto file = slot(checkpoint);
            if (checkpoint && !verifyHz && !fs::exists(file)) file = directory / "checkpoints/door-40.json";
            const auto priorDoor = door;
            const auto priorStep = host->doorStep();
            loadRoom(file);
            restoredFrame = true;
            if (verifyHz && checkpoint) {
                loadedForty = savedForty && priorDoor != door && priorStep >= 80 && atForty() &&
                    replica->hudCount(pickup::ItemKind::Battery) == 1 && replica->sounds().empty() &&
                    !path.scene->objects.Contains(pickup);
            }
            notice(checkpoint ? L"Загружено · дверь открыта на 40%" : L"Игра загружена");
        } catch (const std::exception& e) {
            wilog_error("Load: %s", e.what());
            notice(L"Не удалось загрузить сохранение");
        }
    }

    void loadRoom(const fs::path& saveFile = {}) {
        auto scene = std::make_unique<Scene>();
        room::readScene(*scene, directory / "maps/test-room.wiscene");
        auto bindings = room::inspectScene(*scene);
        const auto& map = bindings.map;
        std::optional<room::RoomSave> saved;
        if (!saveFile.empty()) saved = room::readSave(saveFile, map);
        auto nextHost = std::make_unique<room::RoomHost>(map, saved ? &*saved : nullptr);
        auto connection = nextHost->join();
        auto nextClient = std::make_unique<pickup::Client>(std::move(connection.initial));
        std::map<pickup::EntityId, wi::ecs::Entity> nextVisuals;
        for (const auto& binding : nextHost->pickups()) {
            const auto entity = bindings.entities.at(binding.placement.guid);
            if (nextClient->visible(binding.id)) nextVisuals.emplace(binding.id, entity);
            else scene->Entity_Remove(entity, true);
        }
        const auto& crate = map.first("DynamicBox");
        const auto& gate = map.first("Door");
        if (visualScene) graphicsDevice->WaitForGPU();
        box = bindings.entities.at(crate.guid);
        door = bindings.entities.at(gate.guid);
        pickup = bindings.entities.at(map.first("PickupItem").guid);
        boxScale = crate.half;
        doorScale = gate.half;
        path.scene = scene.get();
        visualScene = std::move(scene);
        placements = std::move(bindings);
        host = std::move(nextHost);
        replica = std::move(nextClient);
        visuals = std::move(nextVisuals);
        peer = connection.id;
        requests.clear();
        doorRequested = doorFocused = false;
        focused = 0;
        consumedSounds = 0;
        if (saved) hud.stopPickup();
        const auto aim = host->aim();
        yaw = std::atan2(aim.x, aim.z);
        pitch = std::asin(std::clamp(aim.y,-1.0f,1.0f));
    }

    void Initialize() override {
        wi::Application::Initialize();
        wi::initializer::WaitForInitializationsToFinish();
        wi::physics::SetFrameRate(room::tickRate);
        wi::physics::SetInterpolationEnabled(false);
        loadRoom();

        path.init(canvas);
        path.Load();
        hud.load(path, directory / "audio/battery.wav");
        path.camera->Eye = host->eye();
        path.camera->At = host->aim();
        path.camera->Up = {0,1,0};
        path.camera->UpdateCamera();
        ActivatePath(&path);
    }

    void key(unsigned code, bool down, bool repeat = false) {
        if (code >= keys.size()) return;
        if (down && !keys[code] && !repeat) {
            if (code == VK_SPACE) paused = !paused;
            if (code == VK_F5) fileAction = FileAction::Save;
            if (code == VK_F8) fileAction = FileAction::LoadCheckpoint;
            if (code == VK_F9) fileAction = FileAction::LoadQuick;
            if (code == 'E' && !paused && replica) {
                if (doorFocused) doorRequested = true;
                else if (auto request = replica->pressUse(focused)) requests.push_back(*request);
            }
        }
        keys[code] = down;
    }

    void captureMouse(bool enable) {
        if (enable == captured) return;
        captured = enable;
        if (enable) {
            RECT area{};
            GetClientRect(window, &area);
            MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&area), 2);
            ClipCursor(&area);
        } else {
            ClipCursor(nullptr);
        }
        wi::input::HidePointer(enable);
    }

    void releaseInput() {
        keys.fill(false);
        captureMouse(false);
    }

    void apply(const pickup::Dispatch& reply) {
        replica->receive(reply.toRequester);
        replica->receive(host->snapshot());
        if (reply.toObservers) {
            ++deliveredEvents;
            replica->receive(*reply.toObservers);
        }
        for (auto it = visuals.begin(); it != visuals.end();) {
            if (replica->visible(it->first)) { ++it; continue; }
            path.scene->Entity_Remove(it->second, true); // also removes the battery terminal
            it = visuals.erase(it);
        }
        const auto& sounds = replica->sounds();
        while (consumedSounds < sounds.size()) {
            const auto& p = sounds[consumedSounds++].position;
            hud.playPickup({p.x,p.y,p.z}, host->eye(), host->aim());
        }
    }

    void use(const pickup::PickupRequest& request) {
        const bool stillVisible = replica->visible(request.target) && visuals.count(request.target) &&
            path.scene->objects.Contains(visuals.at(request.target));
        const unsigned before = replica->hudCount(pickup::ItemKind::Battery);
        const auto reply = host->use(peer, request);
        apply(reply);
        if (!verifyHz || !reply.toObservers) return;
        collectedTick = host->ticks();
        // Simulate retry on the same connection and duplicate delivery of the original FX.
        const auto retry = host->use(peer, request);
        replica->receive(*reply.toObservers);
        apply(retry);
        replayPassed = stillVisible && before == 0 && retry.toRequester.status == pickup::PickupStatus::Collected && !retry.toObservers &&
            retry.toRequester.inventory.revision == reply.toRequester.inventory.revision &&
            replica->hudCount(pickup::ItemKind::Battery) == 1 && replica->sounds().size() == 1;
    }

    // The verification driver uses the window's keyboard path for walking, turning and E.
    void verificationKeys() {
        auto hold = [&](unsigned code, bool down) {
            if (keys[code] != down) SendMessageW(window, down ? WM_KEYDOWN : WM_KEYUP, code, 0);
        };
        const auto eye = host->eye();
        const bool collected = replica->hudCount(pickup::ItemKind::Battery) != 0;
        const auto target = placements.map.first(collected && takenFrameSaved ? "Door" : "PickupItem").position;
        const float dx = target.x-eye.x, dz = target.z-eye.z, flat = std::hypot(dx,dz);
        const float turn = std::remainder(std::atan2(dx,dz)-yaw, XM_2PI);
        const float tilt = std::atan2(target.y-eye.y, flat)-pitch;
        constexpr float tolerance = 0.023f;
        hold(VK_LEFT, turn < -tolerance);
        hold(VK_RIGHT, turn > tolerance);
        hold(VK_DOWN, tilt < -tolerance);
        hold(VK_UP, tilt > tolerance);
        bool approach = collected ? takenFrameSaved && !host->doorActivated() && flat > 1.3f : flat > 1.12f;
        hold('W', approach && std::abs(turn) < 0.15f);
        focusedTicks = !collected && focused ? focusedTicks+1 : 0;
        hold('E', collected ? takenFrameSaved && doorFocused : aimFrameSaved && focusedTicks >= 12);
        const bool reload = !attemptedReload && savedForty && host->doorStep() >= 80;
        hold(VK_F8, reload);
        if (reload) attemptedReload = true;
    }

    void gameplayTick() {
        if (verifyHz) verificationKeys();
        constexpr float turnStep = 1.8f / room::tickRate;
        yaw = std::remainder(yaw + turnStep * (keys[VK_RIGHT] - keys[VK_LEFT]), XM_2PI);
        pitch = std::clamp(pitch + turnStep * (keys[VK_UP] - keys[VK_DOWN]), -1.50f, 1.50f);
        const unsigned priorStep = host->doorStep();
        host->step({float(keys['W']-keys['S']), float(keys['D']-keys['A']), yaw, pitch});
        ++ranTicks;
        for (const auto& request : requests) use(request);
        requests.clear();
        if (std::exchange(doorRequested, false)) host->openDoor(peer);
        if (priorStep < room::doorCheckpointTick && host->doorStep() == room::doorCheckpointTick) {
            const bool saved = saveSlot(true);
            if (verifyHz) savedForty = saved && atForty();
        }
        if (verifyHz && ranTicks == 1) closedRay = host->rayHitsDoor(0);
        if (verifyHz && host->doorStep() == room::doorTravelTicks / 2)
            middlePose = std::abs(host->pose().door.x - 1.2f) < 0.03f;
    }

    void Update(float dt) override {
        // Retain the buffer drawn this frame. Present advances the swap chain before readback.
        if (verifyHz) verifyBackBuffer = graphicsDevice->GetBackBuffer(&swapChain);
        restoredFrame = false;
        statusSeconds -= dt;
        if (statusSeconds <= 0) status.clear();
        // Verification drives presentation at a specified virtual rate, including a short pause.
        const bool pauseStep = verifyHz ? frames >= unsigned(verifyHz) && frames < unsigned(verifyHz + 5) : paused;
        captureMouse(!verifyHz && !paused && GetForegroundWindow() == window && !IsIconic(window));
        if (captured) {
            const auto delta = wi::input::GetMouseState().delta_position;
            yaw += delta.x * 0.0025f;
            pitch = std::clamp(pitch - delta.y * 0.0025f, -1.50f, 1.50f);
        }
        if (!pauseStep) accumulator += verifyHz ? 1.0 / verifyHz : std::min<double>(dt, 0.2);
        while (accumulator + 1e-10 >= 1.0 / room::tickRate &&
               (!verifyHz || ranTicks < room::probeTicks)) {
            gameplayTick();
            accumulator -= 1.0 / room::tickRate;
        }
        handleFileAction();
        if (host->ticks()) {
            auto pose = host->pose();
            auto setPose = [&](wi::ecs::Entity id, XMFLOAT3 scale, XMFLOAT3 pos, XMFLOAT4 rotation) {
                auto* t = path.scene->transforms.GetComponent(id);
                const auto world = XMMatrixAffineTransformation(XMLoadFloat3(&scale), XMVectorZero(),
                    XMLoadFloat4(&rotation), XMLoadFloat3(&pos));
                const auto parent = path.scene->ComputeParentMatrixRecursive(id);
                t->ClearTransform();
                t->MatrixTransform(world * XMMatrixInverse(nullptr, parent));
            };
            setPose(box, boxScale, pose.box, pose.boxRotation);
            setPose(door, doorScale, pose.door, pose.doorRotation);
        }
        path.camera->Eye = host->eye();
        path.camera->At = host->aim();
        path.camera->Up = {0,1,0};
        path.camera->UpdateCamera();
        focused = pauseStep ? 0 : host->focus();
        doorFocused = !pauseStep && host->doorInReach();
        hud.update(canvas, replica->hudCount(pickup::ItemKind::Battery), focused != 0, doorFocused, pauseStep, status);
        if (verifyHz && hud.plays()) samplePeak = std::max(samplePeak, hud.playedSamples());
        if (verifyHz && !samePickup && host->ticks() && visuals.count(host->pickups().front().id)) {
            const auto p = path.scene->transforms.GetComponent(pickup)->GetPosition();
            const auto& authored = placements.map.first("PickupItem").position;
            samePickup = XMVector3NearEqual(XMLoadFloat3(&p), XMLoadFloat3(&authored), XMVectorReplicate(0.0001f));
        }
        wi::Application::Update(dt);
        if (verifyHz && restoredFrame) {
            const auto shown = path.scene->transforms.GetComponent(door)->GetPosition();
            auto body = host->pose().door;
            verifiedModel = XMVector3NearEqual(XMLoadFloat3(&shown), XMLoadFloat3(&body), XMVectorReplicate(0.0001f)) &&
                hud.inventoryText() == L"Батареи: 1";
        }
        ++frames;
    }

    void captureEvidence() {
        const bool aimed = !aimFrameSaved && hud.promptVisible() && focusedTicks >= 4;
        const bool taken = !takenFrameSaved && collectedTick && host->ticks() >= collectedTick + 8;
        if (!aimed && !taken && !restoredFrame) return;
        const auto filename = std::string(restoredFrame ? "door-restored-" : aimed ? "aim-" : "taken-") + std::to_string(verifyHz) + ".png";
        const bool saved = wi::helper::saveTextureToFile(verifyBackBuffer, (directory / filename).string());
        if (aimed) aimFrameSaved = saved;
        if (taken) takenFrameSaved = saved;
    }

    int verifyResult() {
        const auto p = host->pose();
        const auto& item = placements.map.first("PickupItem");
        const bool collected = replayPassed && takenFrameSaved && !path.scene->objects.Contains(pickup) &&
            hud.inventoryText() == L"Батареи: 1" && !hud.promptVisible() && deliveredEvents == 1 &&
            consumedSounds == 0 && (!hud.audioReady() || hud.plays() == 1);
        const bool doorCleared = !host->rayHitsDoor(0) && host->rayHitsDoor(2.4f);
        const bool passed = collected && samePickup && graphicsDevice != nullptr && closedRay && middlePose &&
            std::abs(p.box.y - 0.5f) < 0.05f && std::abs(p.door.x - 2.4f) < 0.03f &&
            doorCleared && savedForty && loadedForty && verifiedModel &&
            frames == unsigned(verifyHz * 10 + 5);
        auto stem = std::string("client-") + std::to_string(verifyHz);
        const auto png = directory / (stem + ".png");
        const bool captured = wi::helper::saveTextureToFile(verifyBackBuffer, png.string());
        std::ofstream out(directory / (stem + ".txt"));
        out << (passed ? "PASS" : "FAIL") << " simulatedHz=" << verifyHz << " frames=" << frames
            << " ticks=" << host->ticks() << " executedTicks=" << ranTicks << " pausedFrames=5"
            << std::fixed << std::setprecision(6) << " boxY=" << p.box.y << " doorX=" << p.door.x
            << " pickup=" << item.guid << " objects=" << placements.map.objects.size()
            << " closedRay=" << closedRay << " middlePose=" << middlePose
            << " saved40=" << savedForty << " loaded40=" << loadedForty << " visual40=" << verifiedModel
            << " doorCleared=" << doorCleared << " samePickup=" << samePickup << " collected=" << collected
            << " batteries=" << replica->hudCount(pickup::ItemKind::Battery) << " events=" << deliveredEvents
            << " replay=" << replayPassed << " audioReady=" << hud.audioReady() << " plays=" << hud.plays()
            << " audioSamplesObserved=" << samplePeak << '\n';
        return passed && out && captured ? 0 : 1;
    }
};

static LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    auto* app = reinterpret_cast<Client*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (msg) {
    case WM_SIZE:
        if (app && w != SIZE_MINIMIZED) app->SetWindow(window);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) DestroyWindow(window);
        if (app) app->key(unsigned(w), true, (l & (1u << 30)) != 0);
        return 0;
    case WM_KEYUP:
        if (app) app->key(unsigned(w), false);
        return 0;
    case WM_KILLFOCUS:
        if (app) {
            app->releaseInput();
            if (!app->verifyHz) app->is_window_active = false;
        }
        return 0;
    case WM_SETFOCUS:
        if (app) app->is_window_active = true;
        return 0;
    case WM_INPUT:
        wi::input::rawinput::ParseMessage(reinterpret_cast<void*>(l));
        return DefWindowProcW(window, msg, w, l);
    case WM_DESTROY: if (app) app->releaseInput(); PostQuitMessage(0); return 0;
    default: return DefWindowProcW(window, msg, w, l);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR args, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto app = std::make_unique<Client>();
    std::wstring_view flags(args);
    if (flags == L"--verify30") app->verifyHz = 30;
    if (flags == L"--verify60") app->verifyHz = 60;
    if (flags == L"--verify144") app->verifyHz = 144;
    wchar_t exe[32768];
    const DWORD length = GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe));
    if (!length || length == ARRAYSIZE(exe)) return 1;
    app->directory = fs::path(exe).parent_path();
    wi::renderer::SetShaderSourcePath((app->directory / "shaders").generic_string() + "/");
    wi::renderer::SetShaderPath((app->directory / "shadercache").generic_string() + "/");

    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"LTechWickedRoom";
    if (!RegisterClassW(&wc)) return 1;
    HWND window = CreateWindowW(wc.lpszClassName, L"LTech | Wicked physics room", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 600, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    app->SetWindow(window);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app.get()));
    ShowWindow(window, app->verifyHz ? SW_SHOWNOACTIVATE : show);
    MSG message{};
    // Closing a verification window early leaves the run incomplete.
    int result = app->verifyHz ? 1 : 0;
    while (message.message != WM_QUIT) {
        if (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        } else {
            try {
                app->Run();
            } catch (const std::exception& e) {
                wilog_error("Client: %s", e.what());
                result = 1;
                DestroyWindow(window);
                continue;
            }
            if (app->verifyHz && app->host) app->captureEvidence();
            if (app->verifyHz && app->host && app->ranTicks == room::probeTicks) {
                result = app->verifyResult();
                DestroyWindow(window);
            }
            if (app->verifyHz) app->verifyBackBuffer = {};
        }
    }
    wi::jobsystem::ShutDown();
    return result;
}
