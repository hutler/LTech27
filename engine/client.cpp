#include "WickedEngine.h"
#include "room_host.h"
#include "room_hud.h"
#include "arena_view.h"
#include "check_arena_client.h"
#include "lan.h"
#include "check_lan.h"
#include "check_gameplay_client.h"
#include "check_stream_client.h"
#include <shellapi.h>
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
    std::string endpoint;
    fs::path roomScript;
    fs::path streamFile;
    std::unique_ptr<StreamView> streamView;
    std::unique_ptr<StreamCheck> streamCheck;
    bool arenaMode=false, gameplayMode=false;
    GameplayView gameplayView;
    std::unique_ptr<GameplayCheck> gameplayCheck;
    std::string gameplayRequest;
    std::string gameplayFocus;
    arena::Command combat{};
    ArenaView arenaView;
    std::unique_ptr<ArenaPlaythrough> arenaTest;
    fs::path sceneFile() const { return directory/(arenaMode?"maps/arena.wiscene":"maps/test-room.wiscene"); }
    arena::Command combatInput() const {
        auto c=combat; c.fire=!paused && (keys[VK_LBUTTON] || keys['F']); return c;
    }
    std::unique_ptr<lan::Client> network;
    std::map<unsigned,wi::ecs::Entity> avatars;
    std::unique_ptr<LanPlaythrough> lanTest;
    unsigned networkEffects=0;
    unsigned shownTick = 0;
    std::string shownEpoch;
    wi::ecs::Entity patrolRoot = wi::ecs::INVALID_ENTITY;
    bool patrolVisible = true;
    std::string patrolGuid;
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
        if (gameplayMode) folder /= "gameplay";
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
        room::readScene(*scene,sceneFile());
        auto bindings = room::inspectScene(*scene);
        const auto& map = bindings.map;
        std::optional<room::RoomSave> saved;
        if (!saveFile.empty()) saved = room::readSave(saveFile, map);
        auto nextHost = std::make_unique<room::RoomHost>(map, saved ? &*saved : nullptr, roomScript,
            gameplayMode ? directory/"maps/test-room.gameplay.json" : fs::path{});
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
        gameplayView={}; gameplayRequest.clear(); gameplayFocus.clear();
        if (gameplayMode) combat={};
        path.scene = scene.get();
        visualScene = std::move(scene);
        placements = std::move(bindings);
        bindPatrol();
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
        if (arenaTest) alwaysactive = true;
        if (endpoint.empty()) loadRoom();
        else {
            alwaysactive=true;
            if (!streamFile.empty()) streamView=std::make_unique<StreamView>(streamFile);
            network=std::make_unique<lan::Client>(endpoint,lanTest || arenaTest || streamCheck,arenaMode,gameplayMode,
                streamView ? streamView->world.id() : std::string{});
            visualScene=std::make_unique<Scene>();
            room::readScene(*visualScene,sceneFile());
            placements=room::inspectScene(*visualScene);
            path.scene=visualScene.get();
            const auto& crate=placements.map.first("DynamicBox");
            const auto& gate=placements.map.first("Door");
            box=placements.entities.at(crate.guid); boxScale=crate.half;
            door=placements.entities.at(gate.guid); doorScale=gate.half;
            bindPatrol();
            presentPatrol(nullptr);
        }

        if(arenaMode) arenaView.load(*path.scene);
        path.init(canvas);
        path.Load();
        hud.load(path, directory / "audio/battery.wav");
        path.camera->Eye = host ? host->eye() : placements.map.first("SpawnPoint").position;
        path.camera->At = host ? host->aim() : XMFLOAT3{0,0,1};
        path.camera->Up = {0,1,0};
        path.camera->UpdateCamera();
        ActivatePath(&path);
    }

    void key(unsigned code, bool down, bool repeat = false) {
        if (code >= keys.size()) return;
        if (down && !keys[code] && !repeat) {
            if (code == (arenaMode ? 'P' : VK_SPACE)) paused = !paused;
            if(arenaMode && !paused){
                if(code>='1' && code<='4')combat.weapon=static_cast<arena::Weapon>(code-'1');
                if(code==VK_SPACE)++combat.jump;
            }
            if ((arenaMode || gameplayMode) && !paused && (code==VK_LBUTTON || code=='F')) ++combat.press;
            if (network) {
                if (code==VK_F9) { network->reconnect(); shownTick=0; hud.stopPickup(); }
                if (code=='E' && !paused && network->frame()) {
                    const auto& f=*network->frame();
                    network->interact(f.gameplay && !f.gameplay->focus.empty() ? f.gameplay->focus : f.doorFocused ? "door" : f.focus);
                }
                keys[code]=down;
                return;
            }
            if (!arenaMode && code == VK_F5) fileAction = FileAction::Save;
            if (!arenaMode && code == VK_F8) fileAction = FileAction::LoadCheckpoint;
            if (!arenaMode && code == VK_F9) fileAction = FileAction::LoadQuick;
            if (code == 'E' && !paused && replica) {
                if (!gameplayFocus.empty()) gameplayRequest=gameplayFocus;
                else if (doorFocused) doorRequested = true;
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

    lan::Frame localArenaTestFrame() const {
        lan::Frame frame;
        frame.tick = host->ticks();
        frame.player = 1;
        frame.eye = host->eye();
        frame.aim = host->aim();
        frame.players.emplace(frame.player, frame.eye);
        frame.arena = host->arenaFrame();
        return frame;
    }

    void verifyArenaPresentation(const lan::Frame& frame) {
        if (frame.arena->self.fired >= 3 && frame.arena->self.weapon == arena::Weapon::Nailgun && !arenaTest->evidence)
            verifyBackBuffer = graphicsDevice->GetBackBuffer(&swapChain);
        if (arenaTest->presented(frame, arenaView.matches(*path.scene, *frame.arena), hud.inventoryText()))
            PostQuitMessage(0);
    }

    void gameplayTick() {
        if (verifyHz) verificationKeys();
        constexpr float turnStep = 1.8f / room::tickRate;
        yaw = std::remainder(yaw + turnStep * (keys[VK_RIGHT] - keys[VK_LEFT]), XM_2PI);
        pitch = std::clamp(pitch + turnStep * (keys[VK_UP] - keys[VK_DOWN]), -1.50f, 1.50f);
        const auto priorStep = host->doorStep();
        room::WalkInput input{float(keys['W']-keys['S']), float(keys['D']-keys['A']), yaw, pitch, combatInput()};
        if (arenaTest) {
            const auto frame = localArenaTestFrame();
            input = arenaTest->drive(&frame);
        }
        host->step(input);
        ++ranTicks;
        if (!gameplayRequest.empty()) host->useGameplay(1,std::exchange(gameplayRequest,{}));
        for (const auto& request : requests) use(request);
        requests.clear();
        if (std::exchange(doorRequested, false)) host->openDoor(peer);
        if (!arenaMode && priorStep < room::doorCheckpointTick && host->doorStep() == room::doorCheckpointTick) {
            const bool saved = saveSlot(true);
            if (verifyHz) savedForty = saved && atForty();
        }
        if (verifyHz && ranTicks == 1) closedRay = host->rayHitsDoor(0);
        if (verifyHz && host->doorStep() == room::doorTravelTicks / 2)
            middlePose = std::abs(host->pose().door.x - 1.2f) < 0.03f;
    }

    void setPose(wi::ecs::Entity id, XMFLOAT3 scale, XMFLOAT3 pos, XMFLOAT4 rotation) {
        auto* t = path.scene->transforms.GetComponent(id);
        const auto world = XMMatrixAffineTransformation(XMLoadFloat3(&scale), XMVectorZero(),
            XMLoadFloat4(&rotation), XMLoadFloat3(&pos));
        const auto parent = path.scene->ComputeParentMatrixRecursive(id);
        t->ClearTransform();
        t->MatrixTransform(world * XMMatrixInverse(nullptr, parent));
    }

    void bindPatrol() {
        patrolRoot=wi::ecs::INVALID_ENTITY;
        patrolGuid.clear();
        patrolVisible=true;
        for (const auto& p:placements.map.objects) if (p.type=="PatrolNPC") {
            patrolGuid=p.guid;
            patrolRoot=placements.entities.at(p.guid);
        }
    }

    void presentPatrol(const room::PatrolView* npc) {
        if (npc && npc->guid!=patrolGuid) throw std::runtime_error("Patrol GUID differs from client map");
        if (!patrolRoot) return;
        const bool visible=npc!=nullptr;
        if (visible!=patrolVisible) {
            for (size_t i=0;i<path.scene->objects.GetCount();++i)
                if (path.scene->Entity_IsDescendant(path.scene->objects.GetEntity(i),patrolRoot))
                    path.scene->objects[i].SetRenderable(visible);
            patrolVisible=visible;
        }
        if (npc) {
            XMFLOAT4 rotation;
            XMStoreFloat4(&rotation,XMQuaternionRotationAxis(XMVectorSet(0,1,0,0),npc->yaw));
            setPose(patrolRoot,{1,1,1},npc->feet,rotation);
        }
    }

    bool patrolModelMatches(const room::PatrolView* npc) const {
        if (!npc || !patrolRoot || !patrolVisible || npc->guid!=patrolGuid) return false;
        const auto* t=path.scene->transforms.GetComponent(patrolRoot);
        const auto pos=t->GetPosition();
        const auto rot=t->GetRotation();
        const auto facing=XMVector3Rotate(XMVectorSet(0,0,1,0),XMLoadFloat4(&rot));
        return XMVector3NearEqual(XMLoadFloat3(&pos),XMLoadFloat3(&npc->feet),XMVectorReplicate(0.0002f)) &&
            XMVector3NearEqual(facing,XMVectorSet(std::sin(npc->yaw),0,std::cos(npc->yaw),0),XMVectorReplicate(0.0002f));
    }

    void updateNetwork(float dt) {
        captureMouse(!lanTest && !arenaTest && !gameplayCheck && !streamCheck && !paused && GetForegroundWindow()==window && !IsIconic(window));
        if (lanTest && lanTest->waiting()) { wi::Application::Update(dt); return; }
        if (!paused) {
            const auto delta=wi::input::GetMouseState().delta_position;
            yaw+=1.8f*dt*(keys[VK_RIGHT]-keys[VK_LEFT]) + (captured ? delta.x*0.0025f : 0);
            pitch=std::clamp(pitch+1.8f*dt*(keys[VK_UP]-keys[VK_DOWN])-(captured ? delta.y*0.0025f : 0),-1.5f,1.5f);
        }
        room::WalkInput walk{paused ? 0.f : float(keys['W']-keys['S']),paused ? 0.f : float(keys['D']-keys['A']),yaw,pitch,combatInput()};
        if (lanTest) walk=lanTest->drive(*network,placements.map);
        if (arenaTest) walk=arenaTest->drive(network->frame());
        if (gameplayCheck) walk=gameplayCheck->drive(*network);
        if (streamCheck) walk=streamCheck->drive(network->frame());
        network->update(walk);
        const auto* f=network->frame();
        if (!f) {
            hud.update(canvas,0,false,false,true,L"Подключение к серверу…");
            wi::Application::Update(dt);
            return;
        }
        if (!shownTick || shownEpoch!=network->epoch()) {
            yaw=std::atan2(f->aim.x,f->aim.z); pitch=std::asin(std::clamp(f->aim.y,-1.f,1.f));
            shownEpoch=network->epoch(); shownTick=0;
        }
        if (shownTick!=f->tick) {
            shownTick=f->tick;
            setPose(box,boxScale,f->pose.box,f->pose.boxRotation);
            setPose(door,doorScale,f->pose.door,f->pose.doorRotation);
            presentPatrol(f->patrol ? &*f->patrol : nullptr);
            for (const auto& p:placements.map.objects) if (p.type=="PickupItem") {
                const auto entity=placements.entities.at(p.guid);
                for (size_t i=0;i<path.scene->objects.GetCount();++i) {
                    const auto child=path.scene->objects.GetEntity(i);
                    if (child==entity || path.scene->Entity_IsDescendant(child,entity))
                        path.scene->objects[i].SetRenderable(f->available.count(p.guid)!=0);
                }
            }
            for (auto [id,avatar]:avatars) path.scene->objects.GetComponent(avatar)->SetRenderable(false);
            for (auto [id,pos]:f->players) if (id!=f->player && (!f->arena ||
                std::find(f->arena->alivePlayers.begin(),f->arena->alivePlayers.end(),int(id))!=f->arena->alivePlayers.end())) {
                auto& avatar=avatars[id];
                if (!avatar) {
                    avatar=path.scene->Entity_CreateCube("LAN player");
                    path.scene->materials.GetComponent(avatar)->SetBaseColor({0.91f,0.42f,0.12f,1});
                }
                pos.y-=0.82f;
                setPose(avatar,{0.28f,0.9f,0.28f},pos,{0,0,0,1});
                path.scene->objects.GetComponent(avatar)->SetRenderable(true);
            }
        }
        if (streamView) streamView->update(*path.scene,f->submaps);
        path.camera->Eye=f->eye;
        path.camera->At=(lanTest || arenaTest || gameplayCheck || streamCheck) ? f->aim : XMFLOAT3{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        path.camera->UpdateCamera();
        for (auto pos:network->takeSounds()) { ++networkEffects; hud.playPickup(pos,f->eye,path.camera->At); }
        hud.update(canvas,f->batteries,!f->focus.empty(),f->doorFocused,paused,L"LAN    E — использовать    F9 — переподключиться");
        if (f->gameplay) {
            gameplayView.update(*path.scene,directory,*f->gameplay,*path.camera,f->tick);
            hud.gameplayStatus(*f->gameplay,paused);
            if(gameplayCheck && (gameplayCheck->observe(*f,gameplayView,*path.scene,hud.inventoryText()) ||
                (gameplayCheck->enemy && !gameplayCheck->enemy->capture.empty()))) {
                verifyBackBuffer=graphicsDevice->GetBackBuffer(&swapChain);
            }
        }
        if(f->arena){arenaView.update(*path.scene,*f->arena,*path.camera,f->tick);hud.arenaStatus(*f->arena,paused);}
        wi::Application::Update(dt);
        if (lanTest && lanTest->presented(*f,path.scene->transforms.GetComponent(door)->GetPosition().x,
            path.scene->objects.GetComponent(placements.entities.at(placements.map.first("PickupItem").guid))->IsRenderable(),
            networkEffects,hud.inventoryText(),patrolModelMatches(f->patrol ? &*f->patrol : nullptr))) PostQuitMessage(0);
        if (arenaTest && f->arena) verifyArenaPresentation(*f);
        if (streamCheck && streamCheck->observe(*f,*streamView,*path.scene,*path.camera))
            verifyBackBuffer=graphicsDevice->GetBackBuffer(&swapChain);
    }

    void Update(float dt) override {
        if (network) { updateNetwork(dt); return; }
        // Retain the buffer drawn this frame. Present advances the swap chain before readback.
        if (verifyHz) verifyBackBuffer = graphicsDevice->GetBackBuffer(&swapChain);
        restoredFrame = false;
        statusSeconds -= dt;
        if (statusSeconds <= 0) status.clear();
        // Verification drives presentation at a specified virtual rate, including a short pause.
        const bool pauseStep = verifyHz ? frames >= unsigned(verifyHz) && frames < unsigned(verifyHz + 5) : paused;
        captureMouse(!verifyHz && !arenaTest && !paused && GetForegroundWindow() == window && !IsIconic(window));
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
            setPose(box, boxScale, pose.box, pose.boxRotation);
            setPose(door, doorScale, pose.door, pose.doorRotation);
            presentPatrol(host->patrol());
        }
        path.camera->Eye = host->eye();
        path.camera->At = host->aim();
        path.camera->Up = {0,1,0};
        path.camera->UpdateCamera();
        focused = pauseStep ? 0 : host->focus();
        doorFocused = !pauseStep && host->doorInReach();
        hud.update(canvas, replica->hudCount(pickup::ItemKind::Battery), focused != 0, doorFocused, pauseStep, status);
        if (gameplayMode) {
            auto f=host->gameplayFrame(1); gameplayFocus=f.focus;
            gameplayView.update(*path.scene,directory,f,*path.camera,host->ticks()); hud.gameplayStatus(f,paused);
        }
        if(arenaMode){auto frame=host->arenaFrame();arenaView.update(*path.scene,frame,*path.camera,host->ticks());hud.arenaStatus(frame,paused);}
        if (verifyHz && hud.plays()) samplePeak = std::max(samplePeak, hud.playedSamples());
        if (verifyHz && !samePickup && host->ticks() && visuals.count(host->pickups().front().id)) {
            const auto p = path.scene->transforms.GetComponent(pickup)->GetPosition();
            const auto& authored = placements.map.first("PickupItem").position;
            samePickup = XMVector3NearEqual(XMLoadFloat3(&p), XMLoadFloat3(&authored), XMVectorReplicate(0.0001f));
        }
        wi::Application::Update(dt);
        if (arenaTest) verifyArenaPresentation(localArenaTestFrame());
        if (verifyHz && restoredFrame) {
            const auto shown = path.scene->transforms.GetComponent(door)->GetPosition();
            auto body = host->pose().door;
            verifiedModel = XMVector3NearEqual(XMLoadFloat3(&shown), XMLoadFloat3(&body), XMVectorReplicate(0.0001f)) &&
                hud.inventoryText() == L"Батареи: 1" && patrolModelMatches(host->patrol());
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
    case WM_LBUTTONDOWN: if(app) app->key(VK_LBUTTON,true); return 0;
    case WM_LBUTTONUP: if(app) app->key(VK_LBUTTON,false); return 0;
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
    int argc=0;
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!argv) return 2;
    const std::wstring_view mode=argc>1 ? argv[1] : L"";
    if (mode==L"--brush-room" && argc==4 && std::wstring_view(argv[2])==L"--connect") {
        app->streamFile=script::binaryDirectory()/"maps/BrushRoom/BrushRoom.ltmap";
        app->endpoint=fs::path(argv[3]).string();
    } else if (mode==L"--world" && argc==5 && std::wstring_view(argv[3])==L"--connect") {
        app->streamFile=fs::absolute(argv[2]); app->endpoint=fs::path(argv[4]).string();
    } else if (mode==L"--verify-stream" && argc==5) {
        app->streamFile=script::binaryDirectory()/"maps/BrushRoom/BrushRoom.ltmap";
        app->endpoint=fs::path(argv[2]).string();
        app->streamCheck=std::make_unique<StreamCheck>();
        app->streamCheck->walker=std::wstring_view(argv[3])==L"walker";
        app->streamCheck->directory=fs::absolute(argv[4]);
    } else if(mode==L"--gameplay-room" && (argc==2 || (argc==4 && std::wstring_view(argv[2])==L"--connect"))) {
        app->gameplayMode=true;
        if(argc==4) app->endpoint=fs::path(argv[3]).string();
    } else if((mode==L"--verify-gameplay-room" || mode==L"--verify-enemy-room") && argc==4) {
        app->gameplayMode=true; app->endpoint=fs::path(argv[2]).string();
        app->gameplayCheck=std::make_unique<GameplayCheck>();
        if (mode==L"--verify-enemy-room") app->gameplayCheck->enemy.emplace();
        app->gameplayCheck->directory=fs::absolute(argv[3]); fs::create_directories(app->gameplayCheck->directory);
    } else if (mode==L"--arena" && (argc==2 || (argc==4 && std::wstring_view(argv[2])==L"--connect"))) {
        app->arenaMode=true;
        if(argc==4) app->endpoint=fs::path(argv[3]).string();
    } else if (mode == L"--verify-arena-solo" && argc == 3) {
        app->arenaMode = true;
        fs::create_directories(argv[2]);
        app->arenaTest = std::make_unique<ArenaPlaythrough>("solo", fs::path(argv[2]));
    } else if(mode==L"--verify-arena" && argc==5) {
        app->arenaMode=true;app->endpoint=fs::path(argv[2]).string();
        app->arenaTest=std::make_unique<ArenaPlaythrough>(fs::path(argv[3]).string(),fs::path(argv[4]));
    } else if (mode==L"--connect" && argc==3) app->endpoint=fs::path(argv[2]).string();
    else if (mode==L"--room-script" && argc==3) app->roomScript = fs::absolute(argv[2]);
    else if (mode==L"--verify-lan" && argc==5) {
        app->endpoint=fs::path(argv[2]).string();
        app->lanTest=std::make_unique<LanPlaythrough>(fs::path(argv[3]).string(),fs::path(argv[4]));
    } else if (mode==L"--verify30") app->verifyHz=30;
    else if (mode==L"--verify60") app->verifyHz=60;
    else if (mode==L"--verify144") app->verifyHz=144;
    else if (argc>1) { LocalFree(argv); return 2; }
    LocalFree(argv);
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
    HWND window = CreateWindowW(wc.lpszClassName, app->arenaMode ? L"LTech27 | Foundry Arena" : L"LTech | Wicked physics room", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 960, 600, nullptr, nullptr, instance, nullptr);
    if (!window) return 1;
    app->SetWindow(window);
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app.get()));
    ShowWindow(window, app->verifyHz || app->lanTest || app->arenaTest || app->gameplayCheck || app->streamCheck ? SW_SHOWNOACTIVATE : show);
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
                if(app->gameplayCheck) std::ofstream(app->gameplayCheck->directory/"error.txt")<<e.what();
                if(app->streamCheck) std::ofstream(app->streamCheck->directory/"error.txt")<<e.what();
                wilog_error("Client: %s", e.what());
                result = 1;
                DestroyWindow(window);
                continue;
            }
            if (app->verifyHz && app->host) app->captureEvidence();
            if (app->streamCheck && app->verifyBackBuffer.IsValid()) {
                app->streamCheck->complete=wi::helper::saveTextureToFile(app->verifyBackBuffer,(app->streamCheck->directory/"west.png").string());
                app->verifyBackBuffer={};
                DestroyWindow(window);
            }
            if(app->gameplayCheck && app->verifyBackBuffer.IsValid()) {
                auto& check=*app->gameplayCheck;
                const auto stage=check.enemy?std::exchange(check.enemy->capture,{}):std::string{};
                const auto file=check.directory/(stage.empty()?"room.png":stage+".png");
                const bool saved=wi::helper::saveTextureToFile(app->verifyBackBuffer,file.string());
                if (stage.empty() || !saved) { check.completed=saved; result=saved?0:1; DestroyWindow(window); }
                app->verifyBackBuffer={};
            }
            if(app->arenaTest && !app->arenaTest->evidence && app->verifyBackBuffer.IsValid()){
                auto file=app->arenaTest->directory()/(app->arenaTest->role()+".png");
                app->arenaTest->evidence=wi::helper::saveTextureToFile(app->verifyBackBuffer,file.string());
                app->verifyBackBuffer={};
            }
            if (app->verifyHz && app->host && app->ranTicks == room::probeTicks) {
                result = app->verifyResult();
                DestroyWindow(window);
            }
            if (app->verifyHz) app->verifyBackBuffer = {};
        }
    }
    wi::jobsystem::ShutDown();
    return (app->arenaTest && !app->arenaTest->passed) || (app->gameplayCheck && !app->gameplayCheck->completed) ||
        (app->streamCheck && !app->streamCheck->complete) ? 1 : result;
}
