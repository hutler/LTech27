#include "WickedEngine.h"
#include "wiGraphicsDevice_DX12.h"
#include "ModelImporter.h"
#include "Utility/stb_image.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <wincodec.h>
#include <wrl/client.h>

namespace fs=std::filesystem;
using namespace wi::graphics;
namespace {
// Wicked uses WIC for HEIF on Windows. Emit the same RGBA image through its DDS writer.
void heifTexture(const fs::path& input,const fs::path& output) {
    using Microsoft::WRL::ComPtr;
    CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> image;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateDecoderFromFilename(input.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)) ||
        FAILED(decoder->GetFrame(0,&frame)) || FAILED(factory->CreateFormatConverter(&image)) ||
        FAILED(image->Initialize(frame.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))
        throw std::runtime_error("Windows could not decode this HEIF image. Check the installed HEIF codec.");
    UINT w=0,h=0;
    if (FAILED(image->GetSize(&w,&h)) || !w || !h || uint64_t(w)*h>UINT_MAX/4) throw std::runtime_error("Invalid HEIF dimensions");
    wi::vector<uint8_t> pixels(size_t(w)*h*4);
    TextureDesc desc;desc.width=w;desc.height=h;desc.format=Format::R8G8B8A8_UNORM;desc.mip_levels=1;
    if (FAILED(image->CopyPixels(nullptr,w*4,UINT(pixels.size()),pixels.data())) || !wi::helper::saveTextureToFile(pixels,desc,output.u8string()))
        throw std::runtime_error("Could not write HEIF as DDS");
}
void texture(const fs::path& input,const fs::path& output) {
    if (!_wcsicmp(input.extension().c_str(),L".heif") || !_wcsicmp(input.extension().c_str(),L".heic")) {
        heifTexture(input,output);return;
    }
    wi::vector<uint8_t> encoded;
    if (!wi::helper::FileRead(input.u8string(),encoded) || encoded.empty() || encoded.size()>INT_MAX)
        throw std::runtime_error("Cannot read texture");
    // Use Wicked's bundled decoder and DDS writer. Expand grayscale and grayscale/alpha
    // to RGBA so sampling the standalone DDS does not require a separate view swizzle.
    int w=0,h=0,channels=0;
    const int size=static_cast<int>(encoded.size());
    TextureDesc desc;
    void* data=nullptr;
    if (stbi_is_hdr_from_memory(encoded.data(),size)) {
        desc.format=Format::R32G32B32A32_FLOAT;
        data=stbi_loadf_from_memory(encoded.data(),size,&w,&h,&channels,4);
    } else if (stbi_is_16_bit_from_memory(encoded.data(),size)) {
        desc.format=Format::R16G16B16A16_UNORM;
        data=stbi_load_16_from_memory(encoded.data(),size,&w,&h,&channels,4);
    } else {
        desc.format=Format::R8G8B8A8_UNORM;
        data=stbi_load_from_memory(encoded.data(),size,&w,&h,&channels,4);
    }
    std::unique_ptr<void,decltype(&stbi_image_free)> storage(data,stbi_image_free);
    if (!data) throw std::runtime_error("Wicked could not decode the texture");
    desc.width=w;desc.height=h;desc.mip_levels=1;
    const auto* start=static_cast<const uint8_t*>(data);
    wi::vector<uint8_t> pixels(start,start+size_t(w)*h*GetFormatStride(desc.format));
    if (!wi::helper::saveTextureToFile(pixels,desc,output.u8string())) throw std::runtime_error("Could not write DDS");
}
void projectMeshes(const wi::scene::Scene& scene,const fs::path& output) {
    std::ofstream lines(output);
    lines.exceptions(std::ios::badbit|std::ios::failbit);
    size_t triangles=0;
    for (size_t i=0;i<scene.objects.GetCount();++i) {
        const auto* mesh=scene.meshes.GetComponent(scene.objects[i].meshID);
        if (mesh) triangles+=mesh->indices.size()/3;
    }
    const size_t stride=std::max<size_t>(1,(triangles+511)/512);
    size_t triangle=0;
    for (size_t i=0;i<scene.objects.GetCount();++i) {
        const auto* mesh=scene.meshes.GetComponent(scene.objects[i].meshID);
        if (!mesh) continue;
        const auto world=scene.ComputeEntityMatrixRecursive(scene.objects.GetEntity(i));
        for (size_t j=0;j+2<mesh->indices.size();j+=3,++triangle) {
            if (triangle%stride) continue;
            XMFLOAT3 v[3];
            for (size_t k=0;k<3;++k) {
                const auto index=mesh->indices[j+k];
                if (index>=mesh->vertex_positions.size()) throw std::runtime_error("Invalid mesh vertex index");
                XMStoreFloat3(&v[k],XMVector3TransformCoord(XMLoadFloat3(&mesh->vertex_positions[index]),world));
            }
            for (size_t k=0;k<3;++k)
                lines<<v[k].x<<' '<<v[k].y<<' '<<v[k].z<<' '
                     <<v[(k+1)%3].x<<' '<<v[(k+1)%3].y<<' '<<v[(k+1)%3].z<<'\n';
        }
    }
}
void model(const fs::path& input,const fs::path& output,bool preview) {
    auto device=std::make_unique<GraphicsDevice_DX12>();
    GetDevice()=device.get();
    wi::jobsystem::Initialize(2);
    wi::resourcemanager::SetMode(wi::resourcemanager::Mode::EMBED_FILE_DATA);
    wi::scene::Scene scene;
    if (preview) {
        wi::Archive archive(input.u8string(),true,false);
        if (!archive.IsOpen()) throw std::runtime_error("Could not read prefab");
        scene.Serialize(archive);
        projectMeshes(scene,output);
        device->WaitForGPU();
        return;
    }
    const auto ext=wi::helper::toUpper(wi::helper::GetExtensionFromFileName(input.u8string()));
    if (ext=="OBJ") ImportModel_OBJ(input.u8string(),scene);
    else if (ext=="FBX") ImportModel_FBX(input.u8string(),scene);
    else if (ext=="PLY") ImportModel_PLY(input.u8string(),scene);
    else ImportModel_GLTF(input.u8string(),scene);
    if (!scene.meshes.GetCount() && !scene.animations.GetCount() && !scene.cameras.GetCount() &&
        !scene.lights.GetCount() && !scene.gaussian_splats.GetCount())
        throw std::runtime_error("Wicked found no importable objects in the model");
    {
        wi::Archive archive(output.u8string(),false,false);
        scene.Serialize(archive);
    }
    wi::Archive check(output.u8string(),true,false);
    if (!check.IsOpen()) throw std::runtime_error("Could not save Wicked scene");
    wi::scene::Scene restored;
    restored.Serialize(check);
    if (restored.transforms.GetCount()!=scene.transforms.GetCount() || restored.meshes.GetCount()!=scene.meshes.GetCount())
        throw std::runtime_error("Wicked scene readback failed");
    device->WaitForGPU();
}
}
int wmain(int argc,wchar_t**argv) {
    if (argc!=4) return 2;
    try {
        const fs::path source=argv[2],output=argv[3];
        if (std::wstring(argv[1])==L"model" || std::wstring(argv[1])==L"preview") model(source,output,std::wstring(argv[1])==L"preview");
        else if (std::wstring(argv[1])==L"texture") texture(source,output);
        else return 2;
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        std::ofstream(fs::path(argv[3]).parent_path()/L"import-error.txt")<<e.what();
        return 1;
    }
}
