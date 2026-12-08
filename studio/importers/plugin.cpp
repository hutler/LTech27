#include "../plugin.h"
#include <windows.h>
using namespace studio;
#include "run_worker.h"
extern "C" __declspec(dllexport) bool ltechRegisterPlugin(std::uint32_t version,EditorHost&,Plugin& p) {
    if (version!=pluginApiVersion) return false;
#if defined(STUDIO_IMPORT_MODEL)
    p.id="wicked.import.models";
    p.importers={{{L".obj",L".gltf",L".glb",L".fbx",L".vrm",L".vrma",L".ply"},L".prefab.wiscene",
        [](const fs::path& source,const fs::path& out){runWickedWorker(L"model",source,out);}}};
#elif defined(STUDIO_IMPORT_TEXTURE)
    p.id="wicked.import.textures";
    p.importers={{{L".png",L".jpg",L".jpeg",L".tga",L".bmp",L".hdr",L".heic",L".heif"},L".dds",
        [](const fs::path& source,const fs::path& out){runWickedWorker(L"texture",source,out);}},{{L".dds"},{},{},"texture"}};
#else
    p.id="wicked.import.sounds";
    p.importers={{{L".wav",L".ogg"},{},{},"sound"}}; // Both containers are native Wicked resources.
#endif
    return true;
}
