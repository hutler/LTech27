#pragma once
#include <array>

namespace studio {
enum class RenderMode { wireframe, lit, unlit, detailLighting, shadedUnlit };
struct RenderModeChoice {RenderMode mode; const wchar_t* label;};
inline constexpr std::array renderModes{
    RenderModeChoice{RenderMode::wireframe,L"Wireframe"}, RenderModeChoice{RenderMode::lit,L"Lit"},
    RenderModeChoice{RenderMode::unlit,L"Unlit"}, RenderModeChoice{RenderMode::detailLighting,L"Detail Lighting"},
    RenderModeChoice{RenderMode::shadedUnlit,L"Shaded Unlit"}
};
}
