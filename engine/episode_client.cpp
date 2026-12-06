#include "WickedEngine.h"
#include "episode_art.h"
#include "episode_view_rules.h"
#include "episode_monster_check.h"
#include "episode_step_check.h"
#include "episode_pickup_check.h"
#include "episode_footsteps.h"
#include "episode_impacts.h"
#include "episode_impact_check.h"
#include "episode_lighting_menu.h"
#include "episode_view_weapon.h"
#include "episode_net.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <shellapi.h>

namespace fs = std::filesystem;
namespace {
using namespace episode;
using namespace DirectX;
class Client final : public wi::Application {
  public:
    fs::path content, evidence;
    std::string firstLevel = "e1m1", endpoint;
    std::unique_ptr<Campaign> host;
    std::unique_ptr<Remote> server;
    Data remoteLevel;
    wi::RenderPath3D path;
    std::unique_ptr<wi::scene::Scene> scene;
    std::unique_ptr<Art> art;
    wi::SpriteFont stats, cross, info, hint;
    LightingMenu lighting;
    std::array<bool, 256> keys{};
    Input input;
    unsigned generation = 0, turn = 0, firstTick = 0, seenGuns = 0;
    bool paused = false, captured = false, passed = false, wantCapture = false, seenPeer = false;
    bool ddgi = true, shadows = true, strata = true, checkLighting = false;
    bool checkMonsters = false, skeletal = true;
    MonsterCheck monsterCheck;
    StepRoute stepRoute;
    bool checkSteps = false, spraySeen = false;
    unsigned splashTick = 0;
    unsigned firstPeerTick = 0;
    bool checkImpacts = false, checkPickup = false;
    PickupWitness pickupWitness;
    bool libre = false;
    unsigned impactGPU = 0, lastImpact = 0, impactReady = 0;
    unsigned capturedMaterials = 0;
    std::ostringstream impactTrace;
    std::wstring lightingView = L"start";
    wi::renderer::Tonemap e1m1Tonemap = wi::renderer::Tonemap::Reinhard;
    unsigned lightingFrames = 0;
    std::map<std::string, unsigned> initialMips;
    unsigned firstShotTick = 0;
    unsigned capturedGuns = 0;
    bool savedEjection = false, savedJump = false, savedLanding = false, checkGrounded = false;
    const char* intermediateCapture = nullptr;
    float yaw = 0, pitch = 0;
    double accumulator = 0;
    std::string loaded;
    wi::graphics::Texture buffer;
    bool menuOpen() const { return loaded == "e1m1" && lighting.open(); }
    void toggleLighting() {
        const bool open = !menuOpen();
        keys.fill(false);
        lighting.panel.SetVisible(open);
        if (open)
            cursor(false);
    }
    void cursor(bool enabled) {
        if (enabled == captured)
            return;
        captured = enabled;
        if (enabled) {
            RECT rect;
            GetClientRect(window, &rect);
            MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(&rect), 2);
            ClipCursor(&rect);
        } else
            ClipCursor(nullptr);
        wi::input::HidePointer(enabled);
    }
    void blur() {
        keys.fill(false);
        cursor(false);
    }
    void updateGI() {
        const bool active = ddgi && art && art->supportsDDGI();
        // E1M1 spans about 109 x 28 x 66 m. Wicked resets the grid with its buffers
        // when disabled, so restore its resolution on every activation.
        if (active)
            scene->ddgi.grid_dimensions = {32, 9, 20};
        wi::renderer::SetDDGIEnabled(active);
    }
    void key(unsigned k, bool down) {
        if (k >= keys.size())
            return;
        if (menuOpen())
            return;
        if (down && !keys[k]) {
            if (k == VK_F6 && art && art->supportsDDGI()) {
                ddgi = !ddgi;
                updateGI();
            }
            if (k == 'P')
                paused = !paused;
            if (!paused) {
                if (k >= '1' && k <= '4')
                    input.walk.combat.weapon = static_cast<arena::Weapon>(k - '1');
                if (k == VK_SPACE)
                    ++input.walk.combat.jump;
                if (k == VK_LBUTTON || k == 'F')
                    ++input.walk.combat.press;
                if (k == 'E')
                    ++input.use;
            }
        }
        keys[k] = down;
    }
    void Initialize() override {
        wi::Application::Initialize();
        wi::initializer::WaitForInitializationsToFinish();
        wi::physics::SetFrameRate(room::tickRate);
        wi::physics::SetInterpolationEnabled(false);
        if (checkMonsters) {
            MonsterCheck::verifyCombat(content, evidence);
            MonsterCheck::verifyBite(content, evidence);
        }
        if (endpoint.empty()) {
            host = std::make_unique<Campaign>(content, firstLevel);
            host->join(1);
            if (checkSteps) host->join(2);
        } else
            server = std::make_unique<Remote>(endpoint);
        alwaysactive = server || !evidence.empty();
        scene = std::make_unique<wi::scene::Scene>();
        path.scene = scene.get();
        path.init(canvas);
        path.Load();
        lighting.create(path.GetGUI(), e1m1Tonemap);
        path.setShadowsEnabled(shadows);
        const bool hardwareRT =
            graphicsDevice->CheckCapability(wi::graphics::GraphicsDeviceCapability::RAYTRACING);
        wi::renderer::SetDDGIRayCount(hardwareRT ? 48 : 16);
        wi::renderer::SetDDGIBlendSpeed(.12f);
        if (checkLighting)
            wi::renderer::SetTemporalAAEnabled(false);
        for (auto* f : {&stats, &cross, &info, &hint}) {
            f->params.shadowColor = wi::Color(0, 0, 0, 235);
            f->params.shadow_offset_x = f->params.shadow_offset_y = 1;
            path.AddFont(f);
        }
        stats.params.size = 21;
        stats.params.posX = 18;
        stats.params.posY = 12;
        hint.params.size = 15;
        hint.params.posX = 18;
        hint.params.v_align = wi::font::WIFALIGN_BOTTOM;
        info.params.size = 18;
        info.params.h_align = wi::font::WIFALIGN_CENTER;
        cross.params.size = 18;
        cross.params.h_align = cross.params.v_align = wi::font::WIFALIGN_CENTER;
        cross.SetText(L"+");
        wi::font::TextSize(L"0123456789 HP Shotgun Nailgun Grenade Launcher Rocket Frags Keys Rune",
                           stats.params);
        ActivatePath(&path);
    }
    void show(const Frame& f, float dt) {
        if (checkMonsters) showScene(monsterCheck.pose(f), dt);
        else showScene(f, dt);
    }
    void showScene(const Frame& f, float dt) {
        if (loaded != f.level || generation != f.generation) {
            graphicsDevice->WaitForGPU();
            art.reset();
            scene = std::make_unique<wi::scene::Scene>();
            path.scene = scene.get();
            art = std::make_unique<Art>();
            if (host) {
                libre = !host->data().entities.front().get("ltech_source_map").empty();
                art->load(*scene, content, host->data(), shadows, strata, skeletal);
            } else {
                remoteLevel = readLevel(content, f.level);
                for (const auto& pickup : f.pickups) pickup.apply(remoteLevel);
                libre = !remoteLevel.entities.front().get("ltech_source_map").empty();
                art->load(*scene, content, remoteLevel, shadows, strata, skeletal);
                // Only the BSP point-contents tree is needed between level changes.
                remoteLevel.brushes.clear();
                remoteLevel.entities.clear();
            }
            loaded = f.level;
            lighting.parallax.SetEnabled(art->hasStrata());
            lighting.panel.SetVisible(false);
            path.setTonemap(wi::renderer::Tonemap::ACES);
            path.setExposure(1);
            updateGI();
            std::string title = std::string(libre ? "LTech27 | LibreQuake | " : "LTech27 | Quake Episode 1 | ") + f.level + " - " + f.title;
            SetWindowTextA((HWND)window, title.c_str());
        }
        const bool discontinuity = f.generation != generation || f.turn != turn;
        if (discontinuity) {
            generation = f.generation;
            turn = f.turn;
            yaw = f.yaw;
            pitch = f.pitch;
            input.walk.yaw = yaw;
            input.walk.pitch = pitch;
        }
        path.camera->Eye = {f.eye.x, f.eye.y, f.eye.z};
        path.camera->At = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
        const bool surfaceView = checkLighting && lightingView != L"start" && lightingView != L"hall";
        if (checkSteps) {
            path.camera->At = {0,0,1};
            if (stepRoute.tick >= 190 && stepRoute.tick < 280) {
                path.camera->Eye = libre ? XMFLOAT3{-63.1f,-.93f,16.5f} : XMFLOAT3{-36.4f,-8.30f,6.95f};
                path.camera->At = libre ? XMFLOAT3{-.79f,-.46f,.40f} : XMFLOAT3{-.869f,-.431f,-.24f};
            }
        } else if (checkMonsters) {
            path.camera->Eye = {11.3f, 2.85f, 15};
            path.camera->At = {-1, -.10f, 0};
            if (monsterCheck.frame >= 110 && monsterCheck.frame <= 260) {
                path.camera->Eye = {8.6f, 3.65f, 14.5f};
                path.camera->At = {-.81f, -.58f, -.08f};
            } else if (monsterCheck.frame > 385 && monsterCheck.frame <= 650) {
                path.camera->Eye = {-16.85f, 4.65f, 23.9f};
                path.camera->At = {.39f, -.84f, .39f};
            } else if (monsterCheck.frame > 650) {
                path.camera->Eye = {7.6f,2.55f,16.9f};
                path.camera->At = {-.49f,-.23f,-.84f};
            }
        } else if (lightingView == L"hall") {
            // LibreQuake's authored intermission camera overlooks the base interior.
            path.camera->Eye = libre ? XMFLOAT3{.25f,2,-5} : XMFLOAT3{-91.5f,-.447178f,-7.72588f};
            path.camera->At = {0,0,libre ? -1.f : 1.f};
        } else if (lightingView == L"sky") {
            path.camera->Eye = libre ? XMFLOAT3{-64,1,16} : XMFLOAT3{-89.8f,-.3f,4.f};
            path.camera->At = {0, .8f, .6f};
        } else if (lightingView == L"water" || lightingView == L"underwater") {
            const bool below = lightingView == L"underwater";
            path.camera->Eye = libre ? XMFLOAT3{-65,below ? -2.7f : -.6f,below ? 18.f : 13.f} :
                XMFLOAT3{-36.5f,below ? -10.25f : -7.6f,3.2f};
            path.camera->At = {0, below ? .65f : -.65f, .76f};
        } else if (lightingView == L"slime") {
            path.camera->Eye = libre ? XMFLOAT3{20,-7.2f,10} : XMFLOAT3{-72.f,-12.85f,31.63f};
            path.camera->At = {0, -.64f, .77f};
        } else if (lightingView == L"teleport") {
            path.camera->Eye = {-31.75f, -11.5f, 41};
            path.camera->At = {-1, 0, 0};
        }
        path.camera->Up = {0, 1, 0};
        path.camera->UpdateCamera();
        if (loaded == "e1m1") {
            art->setLighting(lighting.brightness.GetValue(), lighting.range.GetValue());
            art->setParallax(*scene, lighting.pom);
            path.setTonemap(lighting.tone);
            path.setExposure(lighting.exposure.GetValue());
        }
        const unsigned surfaceTick = surfaceView ? (lightingFrames < 132 ? 0u : 120u) : f.tick;
        const auto eye = path.camera->Eye;
        const int cameraContents = loaded == "e1m1"
            ? (host ? host->data() : remoteLevel).contents({eye.x, eye.y, eye.z}) : -1;
        art->update(*scene, f, *path.camera, dt, discontinuity, surfaceTick, cameraContents);
        art->peers(*scene, f.peers, f.tick);
        auto& self = f.combat.self;
        size_t slot = static_cast<size_t>(self.weapon);
        auto& viewRules = episode::viewRules();
        std::wstring text;
        wi::helper::StringConvert(viewRules.hud(self.hp, int(slot), self.ammo.at(slot), self.frags, f.keys, f.rune), text);
        stats.SetText(text);
        cross.params.posX = info.params.posX = canvas.GetLogicalWidth() * .5f;
        cross.params.posY = canvas.GetLogicalHeight() * .5f;
        info.params.posY = 55;
        cross.SetHidden(!viewRules.crosshair(self.hp, paused || menuOpen(), f.finished));
        hint.params.posY = canvas.GetLogicalHeight() - 12;
        std::wstring controls =
            paused ? L"P - resume"
                   : L"WASD   Mouse   Space - jump / swim   1-4 - weapon   LMB - fire   E - use   P - pause";
        if (art->supportsDDGI()) {
            controls += L"   F2 - lighting";
            controls += ddgi ? L"   F6 - DDGI on" : L"   F6 - DDGI off";
        }
        if (menuOpen())
            controls = L"F2 / Esc — вернуться в игру";
        hint.SetText(controls);
        auto msg = std::wstring(f.message.begin(), f.message.end());
        if (!self.hp)
            msg = L"Respawn in " + std::to_wstring((self.respawnIn + 59) / 60);
        info.SetText(msg);
        if (checkPickup) {
            const auto& pickup = testPickup(f, pickupWitness.key);
            if (pickupWitness.observe(f, art->pickupRendered(*scene, pickup.index), evidence)) {
                wantCapture = true;
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
        } else if (checkImpacts) {
            const auto& fx = art->impactStats();
            const unsigned live = art->liveImpactMaterials(*scene);
            impactGPU |= live;
            for (const auto& hit : f.impacts) {
                if (hit.id <= lastImpact) continue;
                lastImpact = hit.id;
                impactTrace << hit.id << ' ' << hit.player << ' ' << unsigned(hit.weapon) << ' ' << unsigned(hit.surface)
                    << ' ' << hit.point.x << ' ' << hit.point.y << ' ' << hit.point.z << '\n';
            }
            for (auto material : {Surface::Metal,Surface::Stone,Surface::Water}) {
                const unsigned bit = 1u << unsigned(material);
                if (!(live & bit) || (capturedMaterials & bit) || (!libre && f.eye.x > -30)) continue;
                const bool recent = std::any_of(f.impacts.begin(),f.impacts.end(),[&](const auto& hit) {
                    const unsigned age = f.tick-hit.tick;
                    return hit.surface == material && hit.player == f.player && hit.weapon == arena::Weapon::Shotgun &&
                           arena::length(hit.point-f.eye) < 12.f && age >= 5 && age <= 13;
                });
                if (!recent) continue;
                capturedMaterials |= bit;
                intermediateCapture = material == Surface::Metal ? "metal.png" :
                                      material == Surface::Stone ? "stone.png" : "water.png";
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
                break;
            }
            constexpr unsigned materials = 1u | 2u | 8u; // impactTag indexes metal, stone, water at 0,1,3
            constexpr unsigned weapons = materials | (materials << 5);
            constexpr unsigned both = weapons | (weapons << 10);
            if (!impactReady && (fx.played & fx.emitted & both) == both && (impactGPU & 22u) == 22u)
                impactReady = f.tick;
            if (impactReady && f.tick >= impactReady + 36) {
                std::ofstream(evidence / "impacts.txt") << impactTrace.str();
                std::ofstream(evidence / "play.txt") << "player=" << f.player << " events=" << fx.events
                    << " played=" << fx.played << " emitted=" << fx.emitted << " gpu=" << impactGPU << '\n';
                wantCapture = true;
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
            if (!firstPeerTick && !f.peers.empty()) firstPeerTick = f.tick;
            if (firstPeerTick && f.tick-firstPeerTick > 1600 && !wantCapture) {
                std::ofstream(evidence / "impacts.txt") << impactTrace.str();
                throw std::runtime_error("Incomplete impact range: played="+std::to_string(fx.played)+
                    " emitted="+std::to_string(fx.emitted)+" GPU="+std::to_string(impactGPU));
            }
        } else if (checkSteps) {
            for (auto* label : {&stats,&cross,&info,&hint}) label->SetHidden(true);
            const auto& fx = art->footstepStats();
            const auto spray = scene->Entity_FindByName("Footstep water droplets");
            if (spray && scene->emitters.GetComponent(spray)->GetStatistics().aliveCount) spraySeen = true;
            if (!splashTick && fx.splashes) splashTick = stepRoute.tick;
            if (splashTick && stepRoute.tick == splashTick + 5) intermediateCapture = "water-step.png";
            if (stepRoute.tick == stepRoute.endTick) {
                std::ofstream(evidence / "footsteps.txt") << stepRoute.trace.str() << "remote=" << fx.remote
                    << " played=" << fx.played << " splashes=" << fx.splashes << " GPU=" << spraySeen
                    << " left=" << fx.minRight << " right=" << fx.maxRight << " maxDistance=" << fx.maxDistance << '\n';
                stepRoute.verify();
                if (fx.remote != stepRoute.count || (fx.played & 62) != 62 || !(fx.played & FootstepStats::remoteTag) ||
                    !spraySeen || fx.minRight >= -.5f || fx.maxRight <= .5f)
                    throw std::runtime_error("Footstep audio/particle check failed; see footsteps.txt");
                wantCapture = true;
            }
            if (intermediateCapture || wantCapture) buffer = graphicsDevice->GetBackBuffer(&swapChain);
        } else if (checkMonsters) {
            for (auto* label : {&stats, &cross, &info, &hint}) label->SetHidden(true);
            intermediateCapture = monsterCheck.inspect(*scene, evidence, art->enemyAttackStats());
            wantCapture = monsterCheck.frame == 855;
            if (intermediateCapture || wantCapture) buffer = graphicsDevice->GetBackBuffer(&swapChain);
        } else if (checkLighting) {
            if (lightingFrames == 0) {
                for (size_t i = 0; i < scene->materials.GetCount(); ++i)
                    for (const auto& slot : scene->materials[i].textures)
                        if (slot.resource.IsValid() && fs::path(slot.name).extension() == ".dds")
                            initialMips.emplace(slot.name, slot.resource.GetTexture().desc.mip_levels);
            }
            for (auto* label : {&stats, &cross, &info, &hint})
                label->SetHidden(true);
            ++lightingFrames;
            if (surfaceView && lightingFrames == 130) {
                intermediateCapture = "surface-t0.png";
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
            if (lightingFrames == 150) {
                const auto& grid = scene->ddgi;
                bool active =
                    grid.probe_buffer.IsValid() && grid.depth_texture.IsValid() && grid.frame_index > 0;
                if (active != (ddgi && art->supportsDDGI()))
                    throw std::runtime_error("Unexpected DDGI probe state");
                size_t lit = 0, bakedObjects = 0, bakedMaterials = 0;
                double intensitySum = 0, rangeSum = 0;
                for (size_t i = 0; i < scene->lights.GetCount(); ++i) {
                    const auto& light = scene->lights[i];
                    if (light.IsStatic() || light.IsCastingShadow() != shadows)
                        throw std::runtime_error("Unexpected dynamic light configuration");
                    lit += !light.IsInactive();
                    intensitySum += light.intensity;
                    rangeSum += light.range;
                }
                size_t pbrMaterials = 0, parallaxMaterials = 0, reduced = 0, streamedIn = 0;
                std::set<std::string> measured;
                for (size_t i = 0; i < scene->materials.GetCount(); ++i) {
                    using M = wi::scene::MaterialComponent;
                    const auto& m = scene->materials[i];
                    bakedMaterials += m.textures[M::OCCLUSIONMAP].resource.IsValid();
                    pbrMaterials += m.textures[M::NORMALMAP].resource.IsValid() &&
                                    m.textures[M::SURFACEMAP].resource.IsValid() && m.IsOcclusionEnabled_Primary();
                    parallaxMaterials += m.shaderType == M::SHADERTYPE_PBR_PARALLAXOCCLUSIONMAPPING &&
                                         m.textures[M::DISPLACEMENTMAP].resource.IsValid();
                    for (const auto& slot : m.textures) {
                        const auto entry = initialMips.find(slot.name);
                        if (entry == initialMips.end() || !measured.insert(slot.name).second) continue;
                        reduced += entry->second < slot.resource.GetTextureFullMipCount();
                        streamedIn += entry->second < slot.resource.GetTexture().desc.mip_levels;
                    }
                }
                for (size_t i = 0; i < scene->objects.GetCount(); ++i)
                    bakedObjects += scene->objects[i].lightmap.IsValid();
                if (loaded == "e1m1" && (bakedObjects || bakedMaterials))
                    throw std::runtime_error("E1M1 still has baked lighting");
                size_t shadowMaps = 0;
                for (const auto& rect : path.visibility_main.visibleLightShadowRects)
                    shadowMaps += rect.w > 0 && rect.h > 0;
                if (loaded == "e1m1" && ((shadowMaps > 0) != (shadows && lit > 0)))
                    throw std::runtime_error("Unexpected shadow atlas state");
                std::ofstream(evidence / "lighting.txt")
                    << "map=" << loaded << " active=" << active << " frames=" << grid.frame_index
                    << " grid=" << grid.grid_dimensions.x << "x" << grid.grid_dimensions.y << "x"
                    << grid.grid_dimensions.z << " rays=" << wi::renderer::GetDDGIRayCount()
                    << " lights=" << scene->lights.GetCount() << " lit=" << lit
                    << " shadowLightsInAtlas=" << shadowMaps << " bspLightmaps=" << bakedObjects
                    << " bspOcclusion=" << bakedMaterials << " TLAS=" << scene->TLAS.IsValid()
                    << " BVH=" << scene->BVH.IsValid() << " eye=" << path.camera->Eye.x << "," << path.camera->Eye.y << ","
                    << path.camera->Eye.z << " at=" << path.camera->At.x << "," << path.camera->At.y << "," << path.camera->At.z
                    << " tonemap=" << (path.getTonemap() == wi::renderer::Tonemap::Reinhard ? "Reinhard" : "ACES")
                    << " exposure=" << path.getExposure() << " brightness=" << lighting.brightness.GetValue()
                    << " rangeScale=" << lighting.range.GetValue() << " intensitySum=" << intensitySum
                    << " rangeSum=" << rangeSum << " menu=" << menuOpen() << " tick=" << f.tick << " surfaceTick=" << surfaceTick
                    << " cameraContents=" << cameraContents << " fogDensity=" << scene->weather.fogDensity
                    << " pbrMaterials=" << pbrMaterials << " parallaxMaterials=" << parallaxMaterials
                    << " ddsTextures=" << measured.size() << " initialReduced=" << reduced << " streamedIn=" << streamedIn << "\n";
                wantCapture = true;
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
        } else if (!evidence.empty()) {
            checkGrounded = f.motion.grounded;
            if (!firstTick)
                firstTick = f.tick;
            seenPeer |= !f.peers.empty();
            if (!firstPeerTick && !f.peers.empty()) firstPeerTick = f.tick;
            seenGuns |= 1u << slot;
            const auto& fx = art->weaponStats();
            if (host && loaded == "e1m1" && !intermediateCapture) {
                if (!savedJump && fx.takeoffs && !f.motion.grounded && fx.jumpOffset < -.015f) {
                    savedJump = true;
                    intermediateCapture = "jump.png";
                } else if (!savedLanding && fx.takeoffs && fx.landings && f.motion.grounded && fx.jumpOffset < -.01f) {
                    savedLanding = true;
                    intermediateCapture = "landing.png";
                }
                if (intermediateCapture) buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
            if (host && loaded == "e1m1" && self.fired >= 2 && !intermediateCapture) {
                if (!firstShotTick) {
                    firstShotTick = f.tick;
                    intermediateCapture = "muzzle.png";
                } else if (!savedEjection && f.tick >= firstShotTick + 8) {
                    savedEjection = true;
                    intermediateCapture = "ejection.png";
                }
                if (intermediateCapture) buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
            const bool checkedEffects = loaded != "e1m1" || (fx.muzzleMask == 15 && fx.smokeMask == 15 && fx.casingMask == 7);
            if (host && loaded == "e1m1" && !intermediateCapture && !(capturedGuns & (1u << slot))) {
                static constexpr const char* shots[] = {"shotgun.png", "nailgun.png", "grenade-launcher.png", "rocket-launcher.png"};
                intermediateCapture = shots[slot];
                capturedGuns |= 1u << slot;
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
            }
            const auto& steps = art->footstepStats();
            const bool heardPeer = !server || loaded != "e1m1" ||
                (firstPeerTick && f.tick-firstPeerTick >= 165 && (steps.played & FootstepStats::remoteTag));
            const bool recovered = !libre || (fx.takeoffs && fx.landings && f.motion.grounded && std::abs(fx.jumpOffset) <= .005f);
            if (f.tick-firstTick > 1200 && libre)
                throw std::runtime_error("LibreQuake play check timed out at " + std::to_string(f.eye.x) + "," +
                    std::to_string(f.eye.y) + "," + std::to_string(f.eye.z) + " jumps=" + std::to_string(fx.takeoffs));
            if (f.tick - firstTick > 155 && recovered && seenGuns == 15 && self.fired >= 4 && checkedEffects && (!server || seenPeer) && heardPeer) {
                wantCapture = true;
                buffer = graphicsDevice->GetBackBuffer(&swapChain);
                std::ofstream out(evidence / "play.txt");
                out << "map=" << f.level << " shots=" << self.fired << " gunMask=" << seenGuns
                    << " actors=" << f.combat.enemies.size() << " peer=" << seenPeer << " tick=" << f.tick
                    << " flashMask=" << fx.muzzleMask << " smokeMask=" << fx.smokeMask << " casingMask=" << fx.casingMask
                    << " sway=" << fx.peakSway << " bob=" << fx.peakBob << " kick=" << fx.peakKick
                    << " takeoffs=" << fx.takeoffs << " landings=" << fx.landings << " jumpPeak=" << fx.peakJumpOffset
                    << " jumpRemaining=" << fx.jumpOffset << " aimErrorMrad=" << fx.maxAimErrorMrad
                    << " remoteSteps=" << steps.remote << " remoteStepAudio=" << bool(steps.played & FootstepStats::remoteTag)
                    << " remoteStepDistance=" << steps.maxDistance << "\n";
                if (loaded == "e1m1" && (!fx.takeoffs || !fx.landings || fx.peakJumpOffset < .01f ||
                    std::abs(fx.jumpOffset) > .005f || fx.maxAimErrorMrad > .1f))
                    throw std::runtime_error("Weapon convergence or jump recovery check failed");
            }
        }
    }
    void Update(float dt) override {
        if (checkSteps) {
            stepRoute.advance(*host);
            show(host->view(1),1.f/60);
            wi::Application::Update(1.f/60);
            return;
        }
        if (checkMonsters) dt = 1.f / 60; // Advance the diagnostic snapshots, animation and Jolt together.
        const bool blocked = paused || menuOpen();
        const bool wasCaptured = captured;
        cursor(evidence.empty() && !blocked && GetForegroundWindow() == window && !IsIconic(window));
        if (!blocked) {
            auto delta = wi::input::GetMouseState().delta_position;
            yaw += 1.8f * dt * (keys[VK_RIGHT] - keys[VK_LEFT]) + (captured && wasCaptured ? delta.x * .0025f : 0);
            pitch = std::clamp(pitch + 1.8f * dt * (keys[VK_UP] - keys[VK_DOWN]) -
                                   (captured && wasCaptured ? delta.y * .0025f : 0),
                               -1.5f, 1.5f);
        }
        auto& w = input.walk;
        w.forward = blocked ? 0.f : float(keys['W'] - keys['S']);
        w.right = blocked ? 0.f : float(keys['D'] - keys['A']);
        w.yaw = yaw;
        w.pitch = pitch;
        w.combat.fire = !blocked && (keys[VK_LBUTTON] || keys['F']);
        input.swimUp = keys[VK_SPACE] && !blocked;
        if (checkPickup) {
            input = {};
            input.walk.forward = pickupWitness.before && !pickupWitness.after ? 1.f : 0.f;
            yaw = pitch = 0;
        } else if (checkImpacts && server && server->view()) {
            input = impactRangeInput(*server->view(),libre);
            yaw = input.walk.yaw;
            pitch = input.walk.pitch;
        } else if (!evidence.empty() && firstTick) {
            auto tick = host                       ? host->view(1).tick
                        : server && server->view() ? server->view()->tick
                                                   : firstTick;
            unsigned age = tick - firstTick;
            if (loaded == "e1m1" && age < 45 && !blocked) {
                yaw += dt * .55f;
                w.yaw = yaw;
            }
            w.forward = age < 22 ? .6f : 0;
            if (server && loaded == "e1m1" && firstPeerTick && tick >= firstPeerTick + 45) {
                const unsigned walkPhase = (tick-firstPeerTick-45)/36;
                w.forward = walkPhase % 4 == 0 ? .8f : walkPhase % 4 == 1 ? -.8f : 0;
                w.right = walkPhase % 4 == 2 ? .8f : walkPhase % 4 == 3 ? -.8f : 0;
            }
            w.combat.fire = true;
            if (loaded == "e1m1") {
                if (age > 20 && checkGrounded) w.combat.jump = 1;
            } else w.combat.jump = age > 10 ? 1 : 0;
            w.combat.weapon = static_cast<arena::Weapon>(loaded == "e1m1" ? (age / 43) % 4 : std::min(3u, age / 36));
            if (libre && age < 250) {
                // Follow the authored drop into the pool, then cross the shallow bank for the jump check.
                yaw = w.yaw = 0;
                w.forward = 1;
                input.swimUp = true;
            }
        }
        if (host) {
            // Apply the authored spawn angle before collecting the first local command.
            if (!generation)
                show(host->view(1), 0);
            if (!blocked && !checkLighting)
                accumulator += std::min(double(dt), .15);
            while (accumulator + 1e-10 >= 1. / 60) {
                host->command(1, input);
                host->step();
                accumulator -= 1. / 60;
            }
            show(host->view(1), blocked || (checkLighting && !checkMonsters) ? 0.f : dt);
        } else {
            server->update(input);
            if (auto* f = server->view())
                show(*f, dt);
            else
                stats.SetText(L"Connecting to server...");
        }
        wi::Application::Update(dt);
    }
};
LRESULT CALLBACK events(HWND w, UINT m, WPARAM k, LPARAM l) {
    auto* a = reinterpret_cast<Client*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    switch (m) {
    case WM_SIZE:
        if (a && k != SIZE_MINIMIZED)
            a->SetWindow(w);
        return 0;
    case WM_KEYDOWN:
        if (a && a->loaded == "e1m1" && (k == VK_F2 || (k == VK_ESCAPE && a->menuOpen()))) {
            if (!(l & (1u << 30)))
                a->toggleLighting();
            return 0;
        }
        if (k == VK_ESCAPE) {
            if (!(l & (1u << 30))) DestroyWindow(w);
            return 0;
        }
        if (a)
            a->key(unsigned(k), true);
        return 0;
    case WM_CHAR:
        if (a && a->menuOpen()) {
            if (k == VK_BACK) wi::gui::TextInputField::DeleteFromInput();
            else if (k >= 32) wi::gui::TextInputField::AddInput(wchar_t(k));
            return 0;
        }
        break;
    case WM_KEYUP:
        if (a)
            a->key(unsigned(k), false);
        return 0;
    case WM_LBUTTONDOWN:
        if (a)
            a->key(VK_LBUTTON, true);
        return 0;
    case WM_LBUTTONUP:
        if (a)
            a->key(VK_LBUTTON, false);
        return 0;
    case WM_SETFOCUS:
        if (a)
            a->is_window_active = true;
        return 0;
    case WM_KILLFOCUS:
        if (a) {
            a->blur();
            a->is_window_active = false;
        }
        return 0;
    case WM_INPUT:
        wi::input::rawinput::ParseMessage(reinterpret_cast<void*>(l));
        break;
    case WM_DESTROY:
        if (a)
            a->blur();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, k, l);
}
} // namespace
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto a = std::make_unique<Client>();
    wchar_t exe[32768];
    auto n = GetModuleFileNameW(nullptr, exe, 32768);
    if (!n || n == 32768)
        return 1;
    auto dir = fs::path(exe).parent_path();
    a->content = dir / "content";
    int argc;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv)
        return 2;
    for (int i = 1; i < argc; ++i) {
        std::wstring flag = argv[i];
        if (++i >= argc) {
            LocalFree(argv);
            return 2;
        }
        fs::path v = argv[i];
        if (flag == L"--map")
            a->firstLevel = v.string();
        else if (flag == L"--content")
            a->content = fs::absolute(v);
        else if (flag == L"--scripts")
            script::setGameDirectory(v);
        else if (flag == L"--race-pickup")
            a->pickupWitness.key = v.u8string();
        else if (flag == L"--connect")
            a->endpoint = v.string();
        else if (flag == L"--ddgi" && (v == L"on" || v == L"off"))
            a->ddgi = v == L"on";
        else if (flag == L"--shadows" && (v == L"on" || v == L"off"))
            a->shadows = v == L"on";
        else if (flag == L"--monsters" && (v == L"skeletal" || v == L"classic"))
            a->skeletal = v == L"skeletal";
        else if (flag == L"--strata" && (v == L"on" || v == L"off"))
            a->strata = v == L"on";
        else if (flag == L"--pom" && (v == L"on" || v == L"off"))
            a->lighting.pom = v == L"on";
        else if (flag == L"--tonemap" && (v == L"aces" || v == L"reinhard"))
            a->e1m1Tonemap = v == L"aces" ? wi::renderer::Tonemap::ACES : wi::renderer::Tonemap::Reinhard;
        else if (flag == L"--lighting-view" && (v == L"start" || v == L"hall" || v == L"sky" || v == L"water" ||
                 v == L"underwater" || v == L"slime" || v == L"teleport"))
            a->lightingView = v.wstring();
        else if (flag == L"--check" || flag == L"--check-lighting" || flag == L"--check-enemies" || flag == L"--check-steps" || flag == L"--check-impacts" || flag == L"--check-pickup") {
            a->checkPickup = flag == L"--check-pickup";
            a->checkImpacts = flag == L"--check-impacts";
            a->checkSteps = flag == L"--check-steps";
            a->checkMonsters = flag == L"--check-enemies";
            a->checkLighting = flag == L"--check-lighting" || a->checkMonsters;
            a->evidence = fs::absolute(v);
            fs::create_directories(a->evidence);
        } else {
            LocalFree(argv);
            return 2;
        }
    }
    LocalFree(argv);
    if (a->checkPickup && (a->endpoint.empty() || a->pickupWitness.key.empty())) return 2;
    if (a->checkImpacts && a->endpoint.empty()) return 2;
    if ((a->checkMonsters || a->checkSteps) && (a->firstLevel != "e1m1" || !a->endpoint.empty())) return 2;
    if (a->lightingView != L"start" && (!a->checkLighting || a->firstLevel != "e1m1" || !a->endpoint.empty()))
        return 2;
    wi::renderer::SetShaderSourcePath((dir / "shaders").generic_string() + "/");
    wi::renderer::SetShaderPath((dir / "shadercache").generic_string() + "/");
    WNDCLASSW wc{};
    wc.hInstance = inst;
    wc.lpfnWndProc = events;
    wc.lpszClassName = L"LTech27Episode";
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc))
        return 1;
    auto w = CreateWindowW(wc.lpszClassName, L"LTech27 | Quake Episode 1", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                           CW_USEDEFAULT, 1100, 680, nullptr, nullptr, inst, nullptr);
    if (!w)
        return 1;
    a->SetWindow(w);
    SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(a.get()));
    ShowWindow(w, a->evidence.empty() ? show : SW_SHOWNOACTIVATE);
    MSG msg{};
    int result = 0;
    try {
        while (msg.message != WM_QUIT) {
            if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            } else {
                a->Run();
                if (a->intermediateCapture) {
                    if (!wi::helper::saveTextureToFile(a->buffer, (a->evidence / a->intermediateCapture).string()))
                        throw std::runtime_error("Intermediate frame capture failed");
                    a->intermediateCapture = nullptr;
                }
                if (a->wantCapture) {
                    a->passed =
                        wi::helper::saveTextureToFile(a->buffer, (a->evidence / "scene.png").string());
                    DestroyWindow(w);
                }
            }
        }
    } catch (const std::exception& e) {
        std::ofstream(a->evidence.empty() ? dir / "episode-error.txt" : a->evidence / "error.txt")
            << e.what();
        result = 1;
    }
    if (!a->evidence.empty() && !a->passed)
        result = 1;
    wi::jobsystem::ShutDown();
    return result;
}
