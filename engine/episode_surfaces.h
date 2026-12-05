#pragma once
#include <filesystem>
#include <string>

namespace wi::scene { struct MaterialComponent; }
namespace episode {
bool applyQuakeSurface(wi::scene::MaterialComponent& material, const std::string& name,
                       const std::filesystem::path& textures);
}
