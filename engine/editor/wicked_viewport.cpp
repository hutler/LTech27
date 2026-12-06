#include "wicked_viewport.h"
#include "../room_map.h"
#include "WickedEngine.h"
#include <algorithm>
#include <cmath>
#include <map>

class WickedViewport::Renderer final : public wi::Application {
public:
    explicit Renderer(const std::filesystem::path& file) : sceneFile(file) { allow_hdr = false; }
    ~Renderer() { if (graphicsDevice) graphicsDevice->WaitForGPU(); }
    wi::scene::Scene scene;
    wi::RenderPath3D path;
    std::filesystem::path sceneFile;
    room::RoomMap map;
    DirectX::XMFLOAT3 eye{};
    float yaw = 0, pitch = 0;
    std::vector<EditorObject> objects;
    wi::graphics::Texture presented;
    struct Brush { wi::ecs::Entity entity{}; BoxBounds bounds; };
    std::map<std::string,Brush> brushes;
    std::string selected;
    int face = -1;
    float grid = 0;
    bool pickReady = false;

    void guides() const {
        using namespace wi::renderer;
        if (grid > 0) {
            const float cx = std::round(eye.x/grid)*grid, cz = std::round(eye.z/grid)*grid;
            const float radius = 32*grid;
            for (int i=-32; i<=32; ++i) {
                const float d = grid*i;
                const DirectX::XMFLOAT4 color{.34f,.65f,.7f,.36f};
                DrawLine({{cx+d,.012f,cz-radius},{cx+d,.012f,cz+radius},color,color},true);
                DrawLine({{cx-radius,.012f,cz+d},{cx+radius,.012f,cz+d},color,color},true);
            }
        }
        const auto it = brushes.find(selected);
        if (it == brushes.end()) return;
        const auto& b = it->second.bounds;
        DrawBox(wi::primitive::AABB({b.low[0],b.low[1],b.low[2]}, {b.high[0],b.high[1],b.high[2]}),
                {1,.73f,.12f,1},true);
        if (face < 0 || face >= 6) return;
        const int axis = face/2, a = (axis+1)%3, c = (axis+2)%3;
        DirectX::XMFLOAT3 corners[4];
        for (int i=0; i<4; ++i) {
            auto p = b.low;
            p[axis] = face%2 ? b.high[axis]+.003f : b.low[axis]-.003f;
            p[a] = (i==1 || i==2) ? b.high[a] : b.low[a];
            p[c] = i>=2 ? b.high[c] : b.low[c];
            corners[i] = {p[0],p[1],p[2]};
        }
        const DirectX::XMFLOAT4 tint{1,.54f,.07f,.45f};
        for (int i=1; i<=2; ++i)
            DrawTriangle({corners[0],tint,corners[i],tint,corners[i+1],tint},false,true);
        const DirectX::XMFLOAT4 edge{1,.75f,.15f,1};
        for (int i=0; i<4; ++i) DrawLine({corners[i],corners[(i+1)%4],edge,edge},true);
    }

    void Initialize() override {
        wi::Application::Initialize();
        wi::initializer::WaitForInitializationsToFinish();
        room::readScene(scene, sceneFile);
        map = room::inspectScene(scene).map;
        for (const auto& entry : map.objects)
            objects.push_back({entry.guid, entry.name, entry.type});
        const auto& spawn = map.first("SpawnPoint");
        eye = spawn.position;
        DirectX::XMFLOAT3 forward;
        DirectX::XMStoreFloat3(&forward, DirectX::XMVector3Rotate(DirectX::XMVectorSet(0,0,1,0),
                                                                 DirectX::XMLoadFloat4(&spawn.rotation)));
        yaw = std::atan2(forward.x, forward.z);
        pitch = std::asin(std::clamp(forward.y, -1.f, 1.f));
        wi::physics::SetSimulationEnabled(false);
        path.scene = &scene;
        path.init(canvas);
        path.Load();
        ActivatePath(&path);
        alwaysactive = true;
    }
    void Update(float dt) override {
        path.camera->Eye = eye;
        path.camera->At = {std::sin(yaw)*std::cos(pitch), std::sin(pitch), std::cos(yaw)*std::cos(pitch)};
        path.camera->Up = {0,1,0};
        path.camera->UpdateCamera();
        guides();
        presented = graphicsDevice->GetBackBuffer(&swapChain);
        wi::Application::Update(dt);
    }
    void detach() {
        if (graphicsDevice) graphicsDevice->WaitForGPU();
        presented = {};
        swapChain = {};
        window = nullptr;
        pickReady = false;
    }
    void bind(HWND target) {
        RECT bounds{};
        GetClientRect(target, &bounds);
        const auto width = static_cast<unsigned>(bounds.right);
        const auto height = static_cast<unsigned>(bounds.bottom);
        if (!width || !height) return;
        if (swapChain.IsValid() && window == target && width == swapChain.desc.width &&
            height == swapChain.desc.height && GetDpiForWindow(target) == canvas.GetDPI()) return;
        presented = {};
        if (swapChain.IsValid() && window != target) {
            graphicsDevice->WaitForGPU();
            swapChain = {};
        }
        SetWindow(target);
    }
};

WickedViewport::WickedViewport(const std::filesystem::path& scene) : renderer_(std::make_unique<Renderer>(scene)) {
    const auto bin = scene.parent_path().parent_path();
    wi::renderer::SetShaderSourcePath((bin/"shaders").generic_u8string() + "/");
    wi::renderer::SetShaderPath((bin/"shadercache").generic_u8string() + "/");
}
WickedViewport::~WickedViewport() {
    wi::jobsystem::ShutDown();
}
bool WickedViewport::render(void* window) {
    renderer_->bind(static_cast<HWND>(window));
    if (!renderer_->swapChain.IsValid()) return false;
    renderer_->Run();
    renderer_->pickReady = true;
    return renderer_->presented.IsValid();
}
bool WickedViewport::capture(const std::string& path) {
    return renderer_->presented.IsValid() && wi::helper::saveTextureToFile(renderer_->presented, path);
}
void WickedViewport::detach() {
    renderer_->detach();
}
float WickedViewport::yaw() const { return renderer_->yaw; }
void WickedViewport::turn(float horizontal, float vertical) {
    renderer_->yaw += horizontal;
    renderer_->pitch = std::clamp(renderer_->pitch + vertical, -1.5f, 1.5f);
}
void WickedViewport::move(float right, float forward) {
    renderer_->eye.x += std::sin(yaw()) * forward + std::cos(yaw()) * right;
    renderer_->eye.z += std::cos(yaw()) * forward - std::sin(yaw()) * right;
}
const std::vector<EditorObject>& WickedViewport::objects() const { return renderer_->objects; }
ViewRay WickedViewport::ray(float u,float v,bool hitTest) const {
    auto& r = *renderer_;
    ViewRay result;
    if (!r.presented.IsValid() || (hitTest && !r.pickReady)) return result;
    auto ray = wi::renderer::GetPickRay(std::lround(u*r.canvas.GetLogicalWidth()),
        std::lround(v*r.canvas.GetLogicalHeight()),r.canvas,*r.path.camera);
    const auto vec = [](const DirectX::XMFLOAT3& p){return std::array<float,3>{p.x,p.y,p.z};};
    result.ready = true;
    result.origin = vec(ray.origin);
    result.direction = vec(ray.direction);
    if (hitTest) {
        const auto hit = r.scene.Intersects(ray);
        result.hit = hit.entity != wi::ecs::INVALID_ENTITY;
        result.position = vec(hit.position);
        result.normal = vec(hit.normal);
        for (const auto& [id,brush] : r.brushes)
            if (brush.entity == hit.entity) { result.object = id; break; }
    }
    return result;
}
std::array<float,2> WickedViewport::project(const std::array<float,3>& p) const {
    using namespace DirectX;
    const auto& camera = *renderer_->path.camera;
    const auto uv = XMVector3Project(XMVectorSet(p[0],p[1],p[2],1),0,0,1,1,0,1,
                                     camera.GetProjection(),camera.GetView(),XMMatrixIdentity());
    return {XMVectorGetX(uv),XMVectorGetY(uv)};
}
void WickedViewport::putBox(const std::string& id, const std::optional<BoxBounds>& box) {
    auto& r = *renderer_;
    auto it = r.brushes.find(id);
    if (!box) {
        if (it != r.brushes.end()) {
            r.scene.Entity_Remove(it->second.entity);
            r.brushes.erase(it);
            r.pickReady = false;
        }
        return;
    }
    auto& brush = r.brushes[id];
    if (!brush.entity) {
        brush.entity = r.scene.Entity_CreateCube("Box Brush");
        auto* material = r.scene.materials.GetComponent(brush.entity);
        material->SetBaseColor({.26f,.49f,.65f,1});
        material->roughness = .8f;
    }
    brush.bounds = *box;
    const auto& l = box->low;
    const auto& h = box->high;
    auto* transform = r.scene.transforms.GetComponent(brush.entity);
    transform->ClearTransform();
    transform->Scale(DirectX::XMFLOAT3{(h[0]-l[0])*.5f,(h[1]-l[1])*.5f,(h[2]-l[2])*.5f});
    transform->Translate(DirectX::XMFLOAT3{(l[0]+h[0])*.5f,(l[1]+h[1])*.5f,(l[2]+h[2])*.5f});
    transform->UpdateTransform();
    r.pickReady = false;
}
void WickedViewport::highlight(const std::string& id,int face) { renderer_->selected=id; renderer_->face=face; }
void WickedViewport::showGrid(float spacing) { renderer_->grid=spacing; }

