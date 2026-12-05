#include "episode_surfaces.h"
#include "WickedEngine.h"
#include <stdexcept>

namespace episode {
namespace {
using namespace wi::graphics;
using namespace wi::enums;
using Material = wi::scene::MaterialComponent;

struct SurfaceShader {
    Shader pixel;
    const char* file;
    int id;

    wi::renderer::CustomShader create() {
        using namespace wi::renderer;
        if (!LoadShader(ShaderStage::PS, pixel, std::string(file) + ".cso"))
            throw std::runtime_error(std::string("Cannot load surface shader ") + file);
        CustomShader shader;
        shader.name = file;
        PipelineStateDesc desc;
        desc.rs = GetRasterizerState(RSTYPE_DOUBLESIDED);
        desc.bs = GetBlendState(BSTYPE_OPAQUE);
        desc.dss = GetDepthStencilState(DSSTYPE_DEPTHREADEQUAL);
        desc.vs = GetShader(VSTYPE_OBJECT_COMMON);
        desc.ps = &pixel;
        auto pass = [&](RENDERPASS p) {
            if (!GetDevice()->CreatePipelineState(&desc, &shader.pso[p]))
                throw std::runtime_error(std::string("Cannot create surface pipeline ") + file);
        };
        pass(RENDERPASS_MAIN);
        desc.vs = GetShader(VSTYPE_OBJECT_PREPASS);
        desc.ps = GetShader(PSTYPE_OBJECT_PREPASS);
        desc.dss = GetDepthStencilState(DSSTYPE_DEFAULT);
        pass(RENDERPASS_PREPASS);
        desc.ps = nullptr;
        desc.bs = GetBlendState(BSTYPE_COLORWRITEDISABLE);
        pass(RENDERPASS_PREPASS_DEPTHONLY);
        return shader;
    }

    explicit SurfaceShader(const char* filename) : file(filename), id(wi::renderer::RegisterCustomShader(create())) {}
    wi::eventhandler::Handle reload = wi::eventhandler::Subscribe(wi::eventhandler::EVENT_RELOAD_SHADERS,
        [this](uint64_t) { wi::renderer::UpdateCustomShader(id, create()); });
};

void bindDDS(Material& material, Material::TEXTURESLOT type, const std::filesystem::path& path) {
    auto& slot = material.textures[type];
    slot.name = path.u8string();
    slot.resource = wi::resourcemanager::Load(slot.name, wi::resourcemanager::Flags::STREAMING);
    slot.uvset = 0;
    if (!slot.resource.IsValid() || !slot.resource.GetTexture().IsValid())
        throw std::runtime_error("Missing surface texture " + slot.name);
}
}

bool applyQuakeSurface(Material& material, const std::string& name, const std::filesystem::path& textures) {
    const bool sky = name.rfind("sky", 0) == 0;
    if (!sky && (name.empty() || name.front() != '*')) return false;
    if (sky) {
        static SurfaceShader shader("episodeSkyPS");
        material.SetCustomShaderID(shader.id);
        material.textures[Material::EMISSIVEMAP] = {};
        if (std::filesystem::is_directory(textures)) {
            bindDDS(material, Material::BASECOLORMAP, textures / (name + "-back.dds"));
            bindDDS(material, Material::EMISSIVEMAP, textures / (name + "-cloud.dds"));
        }
    } else {
        static SurfaceShader shader("episodeLiquidPS");
        material.SetCustomShaderID(shader.id);
        if (std::filesystem::is_directory(textures))
            bindDDS(material, Material::BASECOLORMAP, textures / (name.substr(1) + ".dds"));
        material.roughness = name.rfind("*slime", 0) == 0 ? .78f : .62f;
        material.reflectance = .012f;
        if (name == "*teleport" || name.rfind("*lava", 0) == 0) {
            material.textures[Material::EMISSIVEMAP] = material.textures[Material::BASECOLORMAP];
            material.SetEmissiveColor({1, 1, 1, .7f});
        }
    }
    material.SetDoubleSided(true);
    material.SetCastShadow(false);
    material.SetTextureStreamingDisabled(false);
    material.SetDirty();
    return true;
}
}
