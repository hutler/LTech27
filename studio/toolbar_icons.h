#pragma once
#include <xn/ui.hpp>
#include <map>
#include <initializer_list>

namespace studio {
enum class Glyph { newProject, openProject, newMap, openMap, save, grid, refresh, more, tool, importScene,
                   back, forward, up, scene, sublevel, file, prefab, script, move, rotate, scale };
xn::ui::Icon drawGlyph(Glyph glyph);
using CommandIcons = std::map<std::string,std::shared_ptr<const xn::ui::Icon>>;
bool stockCommandIcon(const char* id,xn::ui::Icon& out,
                     std::initializer_list<std::pair<std::string_view,Glyph>> icons);
}
