#include "level_views.h"
#include "WickedEngine.h"
#include "../shaders/studio_modes.h"
#include "../studio_theme.h"
#include "embedded_win32.hpp"
#include <commctrl.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace studio {
namespace {
using namespace DirectX;
using Entity=wi::ecs::Entity;
XMFLOAT3 vector3(const Point3& p) {return {float(p[0]),float(p[1]),float(p[2])};}
XMFLOAT3 gizmoPoint(gizmo::Vec3 p) {return {float(p.x),float(p.y),float(p.z)};}
XMVECTOR quaternion(const PrefabTransform& t) {
    return XMVectorSet(float(t.rotation[0]),float(t.rotation[1]),float(t.rotation[2]),float(t.rotation[3]));
}
constexpr double gizmoPixels=88.0;
double snapStep(gizmo::Operation tool) {
    if (tool==gizmo::Operation::rotate) return 3.14159265358979323846/12;
    return tool==gizmo::Operation::scale?.1:1.;
}

struct RenderView final : wi::Application {
    explicit RenderView(LevelViews& data):views(data) {
        allow_hdr=false;
        wchar_t exe[32768]{};
        GetModuleFileNameW(nullptr,exe,DWORD(std::size(exe)));
        const auto bin=fs::path(exe).parent_path();
        wi::renderer::SetShaderSourcePath((bin/L"shaders").generic_u8string()+"/");
        wi::renderer::SetShaderPath((bin/L"shadercache").generic_u8string()+"/");
    }
    LevelViews& views;
    wi::scene::Scene scene;
    struct Target {
        wi::scene::CameraComponent camera;
        std::unique_ptr<wi::RenderPath3D> path;
        wi::graphics::SwapChain swap;
        wi::Canvas canvas;
        OrthoView* ortho=nullptr;
        RenderMode mode=RenderMode::lit;
        std::uint64_t revision=0;
        std::array<double,3> orthoCamera{};
        bool grid=false;
        int warmup=0;
    };
    std::map<int,Target> targets;
    Target* drawing=nullptr;
    using Material=wi::scene::MaterialComponent;
    struct Original {
        decltype(Material::shaderType) shader;
        int custom;
        decltype(Material::userdata) userdata;
        XMFLOAT4 emissive;
        float metalness,roughness;
    };
    std::vector<Original> originals;
    std::optional<RenderMode> applied;
    std::vector<gizmo::Line> handles;
    struct Instance {fs::path source; fs::file_time_type stamp; Entity root; bool hasMesh;};
    std::map<std::string,Instance> loaded;
    float yaw=.35f,pitch=-.36f,distance=7.f;
    XMFLOAT3 target{};
    bool frameDocument=true;
    ~RenderView() { if (graphicsDevice) graphicsDevice->WaitForGPU(); }
    void Initialize() override {
        wi::Application::Initialize();
        wi::initializer::WaitForInitializationsToFinish();
        wi::physics::SetSimulationEnabled(false);
        wi::renderer::SetTemporalAAEnabled(false);
        alwaysactive=true;
    }
    void setMaterials(RenderMode mode) {
        if (applied==mode) return;
        for (size_t i=0;i<originals.size();++i) {
            auto& m=scene.materials[i];
            const auto& base=originals[i];
            m.shaderType=base.shader;m.customShaderID=base.custom;m.userdata=base.userdata;
            m.emissiveColor=base.emissive;m.metalness=base.metalness;m.roughness=base.roughness;
            if (mode==RenderMode::detailLighting) {
                m.customShaderID=-1;m.shaderType=Material::SHADERTYPE_PBR;
                m.userdata={STUDIO_MATERIAL_OVERRIDE,STUDIO_DETAIL_LIGHTING,0,0};
                m.emissiveColor.w=0;m.roughness=.55f;m.metalness=0;
            } else if (mode==RenderMode::shadedUnlit) {
                m.customShaderID=-1;
                m.userdata={STUDIO_MATERIAL_OVERRIDE,STUDIO_SHADED_UNLIT,0,0};
            } else if (mode==RenderMode::unlit) {
                m.customShaderID=-1;m.shaderType=Material::SHADERTYPE_UNLIT;
                m.userdata={STUDIO_MATERIAL_OVERRIDE,0,0,0};
            }
            m.SetDirty();
        }
        applied=mode;
    }
    void sync() {
        bool rebuild=frameDocument || loaded.size()!=views.items.size();
        for (const auto& item:views.items) {
            auto it=loaded.find(item.id);
            if (it==loaded.end() || it->second.source!=item.source || it->second.stamp!=item.stamp) rebuild=true;
        }
        if (rebuild) {
            scene.Clear();
            loaded.clear();
            for (const auto& item:views.items) {
                wi::scene::Scene model;
                Entity root=wi::ecs::INVALID_ENTITY;
                bool hasMesh=false;
                if (!item.source.empty()) {
                    root=wi::scene::LoadModel(model,item.source.u8string(),XMMatrixIdentity(),true);
                    model.scripts.Clear();
                    model.sounds.Clear();
                    for (size_t i=0;i<model.animations.GetCount();++i) model.animations[i].Pause();
                    hasMesh=model.objects.GetCount()!=0 && model.meshes.GetCount()!=0;
                    scene.Merge(model);
                }
                loaded.emplace(item.id,Instance{item.source,item.stamp,root,hasMesh});
            }
            if (scene.lights.GetCount()==0) {
                using Light=wi::scene::LightComponent;
                const auto key=scene.Entity_CreateLight("Studio key",{},{1,.95f,.89f},3,100,Light::DIRECTIONAL);
                scene.transforms.GetComponent(key)->RotateRollPitchYaw(XMFLOAT3{-.85f,0,.4f});
                const auto fill=scene.Entity_CreateLight("Studio fill",{},{.78f,.87f,1},1.2f,100,Light::DIRECTIONAL);
                scene.transforms.GetComponent(fill)->RotateRollPitchYaw(XMFLOAT3{1.2f,0,-.8f});
            }
            if (scene.weathers.GetCount()==0) {
                auto& sky=scene.weathers.Create(wi::ecs::CreateEntity());
                sky.horizon={.18f,.20f,.23f};sky.zenith={.055f,.07f,.095f};
            }
            originals.clear();
            for (size_t i=0;i<scene.materials.GetCount();++i) {
                const auto& m=scene.materials[i];
                originals.push_back({m.shaderType,m.customShaderID,m.userdata,m.emissiveColor,m.metalness,m.roughness});
            }
            applied.reset();
            if (frameDocument) {
                target=views.items.empty()?XMFLOAT3{}:vector3(views.items.front().transform.position);
                distance=7;
                frameDocument=false;
            }
        }
        for (const auto& item:views.items) {
            const auto& instance=loaded.at(item.id);
            auto* transform=scene.transforms.GetComponent(instance.root);
            if (!transform) continue;
            const auto& t=views.transform(item);
            const auto p=vector3(t.position),s=vector3(t.scale);
            XMFLOAT4 q;XMStoreFloat4(&q,quaternion(t));
            if (!XMVector3Equal(XMLoadFloat3(&p),XMLoadFloat3(&transform->translation_local)) ||
                !XMVector3Equal(XMLoadFloat3(&s),XMLoadFloat3(&transform->scale_local)) ||
                !XMVector4Equal(XMLoadFloat4(&q),XMLoadFloat4(&transform->rotation_local))) {
                transform->translation_local=p;
                transform->rotation_local=q;
                transform->scale_local=s;
                transform->SetDirty();
            }
        }
    }
    const ViewInstance* selected() const {
        const auto* map=views.host.document();
        if (map) for (const auto& item:views.items) if (map->selectedObject==item.id) return &item;
        return nullptr;
    }
    gizmo::Frame handleFrame(const Target& view,const PrefabTransform& t) const {
        gizmo::Frame frame;
        frame.pivot={t.position[0],t.position[1],t.position[2]};
        if (view.ortho) frame.size=gizmoPixels/view.ortho->zoom;
        else {
            const auto p=vector3(t.position);
            const float depth=XMVectorGetX(XMVector3Dot(XMLoadFloat3(&p)-XMLoadFloat3(&view.camera.Eye),
                                                       XMLoadFloat3(&view.camera.At)));
            frame.size=depth*2*std::tan(view.camera.fov*.5)*gizmoPixels/view.canvas.GetLogicalHeight();
        }
        if (views.tool==gizmo::Operation::scale) {
            for (auto& axis:frame.axes) {
                XMFLOAT3 local=gizmoPoint(axis);
                XMStoreFloat3(&local,XMVector3Rotate(XMLoadFloat3(&local),quaternion(t)));
                axis={local.x,local.y,local.z};
            }
        }
        return frame;
    }
    gizmo::Ray handleRay(int panel,double u,double v) const {
        const auto ray=pickRay(targets.at(panel),u,v);
        return {{ray.origin.x,ray.origin.y,ray.origin.z},{ray.direction.x,ray.direction.y,ray.direction.z}};
    }
    bool beginHandle(int panel,double u,double v,bool snap) {
        auto it=targets.find(panel);
        const auto* item=selected();
        if (!item || views.move || it==targets.end() || !it->second.path) return false;
        gizmo::Manipulator manipulator;
        if (!manipulator.begin(views.tool,handleFrame(it->second,item->transform),handleRay(panel,u,v),
                               snap?snapStep(views.tool):0)) return false;
        views.move=LevelViews::Move{panel,item->id,item->transform,item->transform,std::move(manipulator)};
        ++views.revision;views.host.repaint();
        return true;
    }
    void updateHandle(int panel,double u,double v) {
        auto& move=*views.move;
        auto d=move.handle->update(handleRay(panel,u,v));
        if (!d) return;
        auto t=move.start;
        if (d->operation==gizmo::Operation::translate) {
            const auto p=d->applyToPoint(d->pivot);
            t.position={p.x,p.y,p.z};
        } else if (d->operation==gizmo::Operation::scale) {
            t.scale[size_t(d->axis)]*=d->amount;
        } else if (std::abs(std::sin(d->amount*.5))>1e-10) {
            const auto axis=gizmoPoint(d->direction);
            const auto turn=XMQuaternionRotationAxis(XMLoadFloat3(&axis),float(d->amount));
            XMFLOAT4 q;XMStoreFloat4(&q,XMQuaternionNormalize(XMQuaternionMultiply(quaternion(t),turn)));
            t.rotation={q.x,q.y,q.z,q.w};
        }
        if (t.position!=move.preview.position || t.rotation!=move.preview.rotation || t.scale!=move.preview.scale) {
            move.preview=t;++views.revision;views.host.repaint();
        }
    }
    void Update(float dt) override {
        sync();
        setMaterials(drawing->mode);
        auto& camera=drawing->camera;
        if (const auto* o=drawing->ortho) {
            auto axis=[](int a) {
                XMFLOAT3 v{};
                if (std::abs(a)==1) v.x=a>0?1.f:-1.f;
                if (std::abs(a)==2) v.y=a>0?1.f:-1.f;
                if (std::abs(a)==3) v.z=a>0?1.f:-1.f;
                return XMLoadFloat3(&v);
            };
            const auto right=axis(o->horizontal),up=axis(o->vertical);
            const auto at=XMVector3Cross(right,up);
            const auto center=right*float(o->centerX)+up*float(o->centerY);
            XMStoreFloat3(&camera.At,at);
            XMStoreFloat3(&camera.Up,up);
            XMStoreFloat3(&camera.Eye,center-at*2000.f);
            camera.SetOrtho(true);
            camera.ortho_vertical_size=float(canvas.GetLogicalHeight()/o->zoom);
        } else {
            camera.At={std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
            camera.Eye={target.x-distance*camera.At.x,target.y-distance*camera.At.y,target.z-distance*camera.At.z};
            camera.Up={0,1,0};
        }
        camera.UpdateCamera();
        if (views.grid && drawing->ortho) {
            auto& o=*drawing->ortho;
            auto line=[&](Point3 a,Point3 b) {
                const XMFLOAT4 color{.25f,.31f,.37f,.55f};
                wi::renderer::DrawLine({vector3(a),vector3(b),color,color},true);
            };
            const int ax=std::abs(o.horizontal)-1,ay=std::abs(o.vertical)-1;
            auto point=[&](double x,double y){
                Point3 p{};p[ax]=o.horizontal>0?x:-x;p[ay]=o.vertical>0?y:-y;return p;
            };
            const auto halfW=canvas.GetLogicalWidth()/(2*o.zoom),halfH=canvas.GetLogicalHeight()/(2*o.zoom);
            for (double x=std::ceil(o.centerX-halfW);x<=o.centerX+halfW;++x)
                line(point(x,o.centerY-halfH),point(x,o.centerY+halfH));
            for (double y=std::ceil(o.centerY-halfH);y<=o.centerY+halfH;++y)
                line(point(o.centerX-halfW,y),point(o.centerX+halfW,y));
        } else if (views.grid) {
            const float cx=std::round(target.x),cz=std::round(target.z);
            for (int i=-24;i<=24;++i) {
                const XMFLOAT4 grey{.28f,.32f,.38f,.55f};
                wi::renderer::DrawLine({{cx+i,0,cz-24},{cx+i,0,cz+24},grey,grey},true);
                wi::renderer::DrawLine({{cx-24,0,cz+i},{cx+24,0,cz+i},grey,grey},true);
            }
        }
        wi::Application::Update(dt);
        auto* map=views.host.document();
        if (map) {
            if (const auto* item=selected()) {
                gizmo::buildLines(views.tool,handleFrame(*drawing,views.transform(*item)),handles);
                const XMFLOAT4 colors[]={{1,.18f,.12f,1},{.2f,.9f,.23f,1},{.22f,.52f,1,1}};
                const auto active=views.move && views.move->handle?views.move->handle->activeAxis():gizmo::Axis::none;
                for (const auto& line:handles) {
                    const auto color=line.axis==active?XMFLOAT4{1,.85f,.12f,1}:colors[size_t(line.axis)];
                    wi::renderer::DrawLine({gizmoPoint(line.from),gizmoPoint(line.to),color,color},false);
                }
            }
            if (drawing->ortho) for (const auto& item:views.items) {
                const auto pos=vector3(views.position(item));
                const XMFLOAT4 color=item.id==map->selectedObject?XMFLOAT4{1,.72f,.24f,1}:XMFLOAT4{.57f,.73f,.92f,1};
                wi::renderer::DrawPoint({pos,float(4/drawing->ortho->zoom),color},false);
                const auto& o=*drawing->ortho;
                auto labelPos=views.position(item);
                labelPos[std::abs(o.horizontal)-1]+=(o.horizontal>0?10.:-10.)/o.zoom;
                wi::renderer::DebugTextParams label;
                label.position=vector3(labelPos);label.pixel_height=16;
                label.scaling=float(14/o.zoom);label.color=color;
                label.flags=wi::renderer::DebugTextParams::CAMERA_FACING;
                wi::renderer::DrawDebugText(item.name.c_str(),label);
            }
            for (const auto& item:views.items) if (!loaded.at(item.id).hasMesh) {
                const bool selected=item.id==map->selectedObject;
                wi::renderer::DrawSphere({vector3(views.position(item)),.18f},selected?
                    XMFLOAT4{1,.72f,.24f,1}:XMFLOAT4{.57f,.73f,.92f,1},true);
            }
            auto it=loaded.find(map->selectedObject);
            if (it!=loaded.end() && it->second.root!=wi::ecs::INVALID_ENTITY) {
                for (size_t i=0;i<scene.objects.GetCount() && i<scene.aabb_objects.size();++i)
                    if (scene.Entity_IsDescendant(scene.objects.GetEntity(i),it->second.root))
                        wi::renderer::DrawBox(scene.aabb_objects[i],{1,.72f,.24f,1},true);
            }
        }
    }
    void frame(int id,OrthoView* ortho,RenderMode mode,HWND child,int w,int h) {
        auto& t=targets[id];
        const bool resized=!t.swap.IsValid() || w!=int(t.swap.desc.width) || h!=int(t.swap.desc.height)
            || GetDpiForWindow(child)!=t.canvas.GetDPI();
        if (ortho) {
            std::array<double,3> pose{ortho->centerX,ortho->centerY,ortho->zoom};
            if (resized || t.orthoCamera!=pose || t.mode!=mode || t.revision!=views.revision || t.grid!=views.grid ||
                (initialized && wi::renderer::IsPipelineCreationActive()))
                t.warmup=3;
            if (t.warmup==0) return;
            --t.warmup;t.orthoCamera=pose;t.revision=views.revision;t.grid=views.grid;
        }
        drawing=&t;t.ortho=ortho;t.mode=mode;
        window=child;swapChain=t.swap;canvas=t.canvas;
        if (resized) {
            SetWindow(child);
            t.canvas=canvas;t.swap=swapChain;
        }
        if (!swapChain.IsValid()) return;
        if (!initialized) Initialize();
        if (!t.path) {
            t.path=std::make_unique<wi::RenderPath3D>();
            t.path->scene=&scene;t.path->camera=&t.camera;
            t.path->init(canvas);t.path->Load();
            t.path->setEyeAdaptionEnabled(false);t.path->setMotionBlurEnabled(false);
            t.path->setDitherEnabled(false);
            t.path->setOcclusionCullingEnabled(false);
            t.path->Start();
        }
        activePath=t.path.get();
        wi::renderer::SetWireframeMode(mode==RenderMode::wireframe?wi::renderer::WIREFRAME_ONLY:wi::renderer::WIREFRAME_DISABLED);
        Run();
        wi::renderer::SetWireframeMode(wi::renderer::WIREFRAME_DISABLED);
    }
    void detach(int id) {
        auto it=targets.find(id);
        if (it==targets.end()) return;
        graphicsDevice->WaitForGPU();
        if (drawing==&it->second) {activePath=nullptr;drawing=nullptr;swapChain={};window=nullptr;}
        targets.erase(it);
    }
    static wi::primitive::Ray pickRay(const Target& t,double u,double v) {
        return wi::renderer::GetPickRay(std::lround(u*t.canvas.GetLogicalWidth()),
            std::lround(v*t.canvas.GetLogicalHeight()),t.canvas,t.camera);
    }
    std::string pick(double u,double v) const {
        const auto cursor=pickRay(targets.at(viewport),u,v);
        const auto hit=scene.Intersects(cursor);
        float nearest=hit.distance;
        std::string marker;
        for (const auto& item:views.items) {
            auto it=loaded.find(item.id);
            if (it==loaded.end() || it->second.hasMesh) continue;
            float t=0;
            if (cursor.intersects(wi::primitive::Sphere(vector3(views.position(item)),.18f),t) && t<nearest) {
                nearest=t;marker=item.id;
            }
        }
        if (!marker.empty()) return marker;
        if (hit.entity!=wi::ecs::INVALID_ENTITY) for (const auto& [id,item]:loaded) {
            if (hit.entity==item.root || scene.Entity_IsDescendant(hit.entity,item.root)) return id;
        }
        return {};
    }
    std::optional<Point3> plane(double u,double v,double height) const {
        const auto r=pickRay(targets.at(viewport),u,v);
        if (std::abs(r.direction.y)<1e-5) return {};
        const double t=(height-r.origin.y)/r.direction.y;
        if (t<=0 || t>10000) return {};
        return Point3{r.origin.x+t*r.direction.x,height,r.origin.z+t*r.direction.z};
    }
};
}

class WickedViewports final : public ViewportRenderer {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    explicit WickedViewports(LevelViews&);
    ~WickedViewports() override;
    xn::dock::NativePanel panel(OrthoView*) override;
    bool compilingPipelines() const override { return wi::renderer::IsPipelineCreationActive()!=0; }
    bool capture(int panel,const fs::path& output) const override;
    std::optional<Point3> ground(const SurfacePoint&) const override;
    void documentChanged() override;
};
struct WickedViewports::Impl {
    LevelViews& views;
    std::unique_ptr<RenderView> renderer;
    HWND child=nullptr;
    bool orbit=false,pan=false,ready=false;
    POINT pointer{};
    std::optional<Point3> anchor;
    explicit Impl(LevelViews& v):views(v){}
    struct Pane {
        Impl& owner;
        OrthoView* ortho;
        RenderMode mode;
        HWND host=nullptr,render=nullptr;
        std::unique_ptr<xn::ui::win32::EmbeddedForm> header;
        int id() const {return ortho?ortho->panel:viewport;}
        void createHeader() {
            std::vector<std::wstring> labels;
            int current=0;
            for (const auto& entry:renderModes) {
                if (entry.mode==mode) current=int(labels.size());
                labels.emplace_back(entry.label);
            }
            xn::ui::Form form;
            form.theme=studioTheme();
            form.padding=2;
            form.content=xn::ui::row({xn::ui::comboBox(viewportModeControl,std::move(labels),current)});
            form.onChange=[this](xn::ui::FormView& view,xn::ui::Id id) {
                if (id!=viewportModeControl) return;
                const int index=view.selectedIndex(id);
                if (index>=0 && size_t(index)<renderModes.size()) mode=renderModes[index].mode;
                SetFocus(render);
            };
            header=xn::ui::win32::embed(host,std::move(form));
            if (!header) throw std::runtime_error("Cannot create the viewport mode selector");
        }
        void layout(int w,int h) {
            const int bar=std::min(h,MulDiv(viewportHeaderHeight,GetDpiForWindow(host),96));
            constexpr UINT flags=SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS;
            SetWindowPos(header->window(),nullptr,0,0,w,bar,flags|SWP_SHOWWINDOW);
            SetWindowPos(render,nullptr,0,bar,w,h-bar,flags);
        }
        bool handleInput(UINT msg,WPARAM wp,LPARAM lp) {
            auto& views=owner.views;
            auto* renderer=owner.renderer.get();
            if (!renderer) return false;
            const bool editing=views.move && views.move->panel==id() && views.move->handle.has_value();
            if (editing && (msg==WM_CANCELMODE || msg==WM_KILLFOCUS || msg==WM_CAPTURECHANGED ||
                            (msg==WM_KEYDOWN && wp==VK_ESCAPE))) {
                views.finish(id(),false);
                if (GetCapture()==render) ReleaseCapture();
                return true;
            }
            if (msg==WM_KEYDOWN && (wp=='W' || wp=='E' || wp=='R') &&
                !(GetKeyState(VK_CONTROL)&0x8000) && !(GetKeyState(VK_MENU)&0x8000)) {
                if (!views.move && !owner.orbit && !owner.pan) {
                    views.host.execute(wp=='W'?"level.move":wp=='E'?"level.rotate":"level.scale");
                }
                return true;
            }
            if (msg!=WM_LBUTTONDOWN && !(editing && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP))) return false;
            RECT r{};GetClientRect(render,&r);
            if (r.right<=0 || r.bottom<=0) return false;
            const double u=double(GET_X_LPARAM(lp))/r.right,v=double(GET_Y_LPARAM(lp))/r.bottom;
            if (msg==WM_LBUTTONDOWN) {
                if (!renderer->beginHandle(id(),u,v,!(wp&MK_CONTROL))) return false;
                SetFocus(render);SetCapture(render);
            } else {
                renderer->updateHandle(id(),u,v);
                if (msg==WM_LBUTTONUP) {
                    const bool changed=views.move->handle->finish().has_value();
                    views.finish(id(),changed);
                    if (GetCapture()==render) ReleaseCapture();
                }
            }
            return true;
        }
        bool orthoInput(UINT msg,WPARAM wp,LPARAM lp) {
            namespace dock=xn::dock;
            using Kind=dock::InputKind;
            using Button=dock::MouseButton;
            dock::SurfaceInput e{};
            switch (msg) {
            case WM_LBUTTONDOWN: case WM_MBUTTONDOWN: e.kind=Kind::down;break;
            case WM_LBUTTONUP: case WM_MBUTTONUP: e.kind=Kind::up;break;
            case WM_MOUSEMOVE:e.kind=Kind::move;break;
            case WM_MOUSEWHEEL:e.kind=Kind::wheel;e.wheel=GET_WHEEL_DELTA_WPARAM(wp)/120.;break;
            case WM_KEYDOWN:if (wp!=VK_ESCAPE) return false;[[fallthrough]];
            case WM_KILLFOCUS: case WM_CAPTURECHANGED: case WM_CANCELMODE:e.kind=Kind::cancel;break;
            default:return false;
            }
            POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            if (msg==WM_MOUSEWHEEL) ScreenToClient(render,&p);
            const int dpi=GetDpiForWindow(render);
            RECT r{};GetClientRect(render,&r);
            e.x=MulDiv(p.x,96,dpi);e.y=MulDiv(p.y,96,dpi);
            e.width=MulDiv(r.right,96,dpi);e.height=MulDiv(r.bottom,96,dpi);
            e.ctrl=(wp&MK_CONTROL)!=0;
            e.button=(msg==WM_MBUTTONDOWN || msg==WM_MBUTTONUP)?Button::middle:Button::primary;
            if (e.kind==Kind::down) SetFocus(render);
            if (!ortho->input(owner.views,e)) return false;
            if (e.kind==Kind::down) SetCapture(render);
            if ((e.kind==Kind::up || e.kind==Kind::cancel) && GetCapture()==render) ReleaseCapture();
            return true;
        }
    };
    std::map<int,Pane> panes;
    static LRESULT CALLBACK paneProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
        auto& p=*reinterpret_cast<Pane*>(data);
        if (p.handleInput(msg,wp,lp)) return 0;
        if (!p.ortho) return input(h,msg,wp,lp,1,reinterpret_cast<DWORD_PTR>(&p.owner));
        if (p.orthoInput(msg,wp,lp)) return 0;
        return DefSubclassProc(h,msg,wp,lp);
    }
    void cancel() {
        anchor.reset();orbit=false;pan=false;
        views.finish(viewport,false);
        if (child && GetCapture()==child) ReleaseCapture();
    }
    static LRESULT CALLBACK input(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
        auto& self=*reinterpret_cast<Impl*>(data);
        auto* r=self.renderer.get();
        if (!r || !self.ready) return DefSubclassProc(h,msg,wp,lp);
        RECT rect{};
        GetClientRect(h,&rect);
        const int x=GET_X_LPARAM(lp),y=GET_Y_LPARAM(lp);
        const double u=double(x)/std::max(1L,rect.right),v=double(y)/std::max(1L,rect.bottom);
        switch (msg) {
        case WM_LBUTTONDOWN: {
            self.cancel();
            SetFocus(h);
            const auto picked=r->pick(u,v);
            if (self.views.tool!=gizmo::Operation::translate) {self.views.select(picked);return 0;}
            self.views.begin(viewport,picked);
            if (self.views.move) {
                self.anchor=r->plane(u,v,self.views.move->start.position[1]);
                if (self.anchor) SetCapture(h); else self.cancel();
            }
            return 0;
        }
        case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
            self.cancel();SetFocus(h);SetCapture(h);
            self.pointer={x,y};self.orbit=msg==WM_RBUTTONDOWN;self.pan=msg==WM_MBUTTONDOWN;return 0;
        case WM_MOUSEMOVE: case WM_LBUTTONUP:
            if (self.pan && msg==WM_MOUSEMOVE) {
                const float speed=r->distance*2*std::tan(r->targets.at(viewport).camera.fov*.5f)/std::max(1L,rect.bottom);
                const float right=(self.pointer.x-x)*speed,up=(y-self.pointer.y)*speed;
                r->target.x+=right*std::cos(r->yaw)-up*std::sin(r->yaw)*std::sin(r->pitch);
                r->target.y+=up*std::cos(r->pitch);
                r->target.z-=right*std::sin(r->yaw)+up*std::cos(r->yaw)*std::sin(r->pitch);
                self.pointer={x,y};return 0;
            }
            if (self.orbit && msg==WM_MOUSEMOVE) {
                r->yaw+=(x-self.pointer.x)*.006f;
                r->pitch=std::clamp(r->pitch-(y-self.pointer.y)*.006f,-1.5f,1.5f);
                self.pointer={x,y};return 0;
            }
            if (self.anchor && self.views.move) {
                if (auto now=r->plane(u,v,(*self.anchor)[1])) {
                    self.views.translate(viewport,{(*now)[0]-(*self.anchor)[0],0,(*now)[2]-(*self.anchor)[2]},!(wp&MK_CONTROL));
                }
                if (msg==WM_LBUTTONUP) {
                    self.anchor.reset();
                    self.views.finish(viewport,true);
                    ReleaseCapture();
                }
                return 0;
            }
            if (msg==WM_LBUTTONUP && self.anchor) {self.cancel();return 0;}
            break;
        case WM_RBUTTONUP: case WM_MBUTTONUP: if (self.orbit || self.pan) {self.cancel();return 0;} break;
        case WM_CANCELMODE: case WM_CAPTURECHANGED: case WM_KILLFOCUS: self.cancel();break;
        case WM_MOUSEWHEEL:
            r->distance=std::clamp(r->distance*std::pow(.84f,GET_WHEEL_DELTA_WPARAM(wp)/120.f),.1f,2000.f);
            return 0;
        case WM_KEYDOWN:
            if (wp==VK_ESCAPE) {self.cancel();return 0;}
            if (wp=='F') {
                const auto* map=self.views.host.document();
                for (const auto& item:self.views.items) if (map && item.id==map->selectedObject) {
                    r->target=vector3(self.views.position(item));return 0;
                }
            }
            break;
        }
        return DefSubclassProc(h,msg,wp,lp);
    }
};
WickedViewports::WickedViewports(LevelViews& v):impl(std::make_unique<Impl>(v)) {}
WickedViewports::~WickedViewports()=default;
std::unique_ptr<ViewportRenderer> makeWickedViewports(LevelViews& v) {return std::make_unique<WickedViewports>(v);}
void WickedViewports::documentChanged() {
    impl->cancel();
    if (impl->renderer) impl->renderer->frameDocument=true;
}
std::optional<Point3> WickedViewports::ground(const SurfacePoint& hit) const {
    if (!impl->ready || !impl->renderer || hit.width<=0 || hit.height<=0) return {};
    return impl->renderer->plane(double(hit.x)/hit.width,double(hit.y)/hit.height,0);
}
bool WickedViewports::capture(int id,const fs::path& output) const {
    if (!impl->renderer) return false;
    const auto& targets=impl->renderer->targets;
    const auto it=targets.find(id);
    return it!=targets.end() && it->second.path &&
        wi::helper::saveTextureToFile(it->second.path->GetRenderResult3D(),output.u8string());
}
xn::dock::NativePanel WickedViewports::panel(OrthoView* ortho) {
    xn::dock::NativePanel panel;
    const int id=ortho?ortho->panel:viewport;
    auto& p=impl->panes.emplace(id,Impl::Pane{*impl,ortho,ortho?RenderMode::wireframe:RenderMode::lit}).first->second;
    panel.onCreate=[this,&p](const auto& s) {
        p.host=static_cast<HWND>(s.handle.view);
        auto instance=GetModuleHandleW(nullptr);
        p.render=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_NOTIFY|WS_CLIPSIBLINGS,
            0,0,1,1,p.host,reinterpret_cast<HMENU>(INT_PTR(viewportRenderControl)),instance,nullptr);
        p.createHeader();
        SetWindowSubclass(p.render,Impl::paneProc,1,reinterpret_cast<DWORD_PTR>(&p));
        if (!p.ortho) impl->child=p.render;
        p.layout(s.width,s.height);
    };
    panel.onChange=[this,&p](const auto& s){
        p.layout(s.width,s.height);
        if (s.visible && impl->renderer) {
            auto it=impl->renderer->targets.find(p.id());
            if (it!=impl->renderer->targets.end()) it->second.warmup=3;
        } else if (!s.visible) {
            if (p.ortho) p.orthoInput(WM_CANCELMODE,0,0);else impl->cancel();
        }
    };
    panel.onFrame=[this,&p](const auto&) {
        RECT rect{};GetClientRect(p.render,&rect);
        if (rect.right<=0 || rect.bottom<=0) return;
        if (!impl->renderer) impl->renderer=std::make_unique<RenderView>(impl->views);
        impl->renderer->frame(p.id(),p.ortho,p.mode,p.render,rect.right,rect.bottom);
        if (!p.ortho) impl->ready=impl->renderer->swapChain.IsValid();
    };
    panel.onDestroy=[this,&p](auto) {
        if (p.ortho) p.orthoInput(WM_CANCELMODE,0,0);
        else {impl->cancel();impl->ready=false;impl->child=nullptr;}
        RemoveWindowSubclass(p.render,Impl::paneProc,1);
        if (impl->renderer) {
            impl->renderer->detach(p.id());
            if (impl->renderer->targets.empty()) {wi::jobsystem::ShutDown();impl->renderer.reset();}
        }
        p.header.reset();DestroyWindow(p.render);
        p.host=p.render=nullptr;
    };
    return panel;
}
}
