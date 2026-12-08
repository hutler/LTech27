# Build Studio's Win32 adapters against the pinned XnWidgets sources.
get_target_property(xn_root xn_workspace SOURCE_DIR)
macro(read_adapter filename)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${xn_root}/src/${filename}")
    file(READ "${xn_root}/src/${filename}" adapter_text)
endmacro()
function(insert_hook anchor replacement)
    string(FIND "${adapter_text}" "${anchor}" at)
    if(at EQUAL -1)
        message(FATAL_ERROR "XnWidgets changed. Review the Studio toolbar adapter: ${anchor}")
    endif()
    string(REPLACE "${anchor}" "${replacement}" adapter_text "${adapter_text}")
    set(adapter_text "${adapter_text}" PARENT_SCOPE)
endfunction()
function(use_adapter target filename)
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/studio_${filename}")
    file(CONFIGURE OUTPUT "${generated}" CONTENT "${adapter_text}" @ONLY)
    get_target_property(sources ${target} SOURCES)
    list(REMOVE_ITEM sources "src/${filename}")
    set_property(TARGET ${target} PROPERTY SOURCES ${sources} "${generated}")
    target_include_directories(${target} PRIVATE "${xn_root}/src")
endfunction()

read_adapter(workspace_win32.cpp)
# Resolve a captured browser drag against the current dock layout in logical pixels,
# including floating hosts and the physical-to-logical conversion used by Surface.
insert_hook("switch (msg) {" "if (auto* query=studio::SurfaceQuery::current; query && msg==studio::SurfaceQuery::message() && h) {
        const auto p=local(*h,query->screen);
        for (const auto& area:areas(*h)) {
            const Rect body{area.bounds.x,area.bounds.y+tabHeight,area.bounds.w,area.bounds.h-tabHeight};
            const auto id=area.group->active;
            if (id && body.contains(p) && (std::holds_alternative<Surface>(panels.at(id).definition.content) ||
                    std::holds_alternative<NativePanel>(panels.at(id).definition.content)))
                query->hit={id,p.x-body.x,p.y-body.y,body.w,body.h};
        }
        return 0;
    }
    switch (msg) {")
# View remains the final submenu. Studio prepends File and Edit, whose items use
# WM_MENUCOMMAND so their IDs cannot collide with XnWidgets visibility toggles.
insert_hook("if (AppendMenuW(popup, MF_SEPARATOR, 0, nullptr) &&"
    "if ((!studio::WorkspaceMenus::current || studio::WorkspaceMenus::current->prepend(bar)) &&
        AppendMenuW(popup, MF_SEPARATOR, 0, nullptr) &&")
insert_hook("GetSubMenu(GetMenu(h.hwnd), 0)" "GetSubMenu(GetMenu(h.hwnd), GetMenuItemCount(GetMenu(h.hwnd)) - 1)")
insert_hook("case WM_COMMAND:"
    "case WM_INITMENUPOPUP:
        if (studio::WorkspaceMenus::current) studio::WorkspaceMenus::current->update(reinterpret_cast<HMENU>(wp));
        break;
    case WM_MENUCOMMAND:
        if (studio::WorkspaceMenus::current && studio::WorkspaceMenus::current->invoke(reinterpret_cast<HMENU>(lp), static_cast<UINT>(wp))) return 0;
        break;
    case WM_COMMAND:")
insert_hook("Перетащите вкладку сюда" "Drop a tab here")
insert_hook("Потяните вкладку к стрелке, чтобы пристыковать  ·  Esc — отмена" "Drag a tab to an arrow to dock it. Press Esc to cancel.")
insert_hook("Отпустите, чтобы открыть вкладку в отдельном окне" "Release to open the tab in a separate window")
insert_hook("Разделитель панелей" "Panel splitter")
insert_hook("r.h = std::max(0, r.h - footerHeight);"
    "r = studio::dockAreaBelowToolbar(r, footerHeight, h.keepWhenEmpty, studio::WorkspaceBand::current != nullptr);")
insert_hook("void Session::arrangePanels(Host& h) {"
    "void Session::arrangePanels(Host& h) {
    if (h.keepWhenEmpty && studio::WorkspaceBand::current &&
        !studio::WorkspaceBand::current->arrange(h.hwnd, h.dpi, h.theme)) { fail(); return; }")
insert_hook("bool handled = false;"
    "if (studio::WorkspaceBand::current && studio::WorkspaceBand::current->preTranslate(msg)) continue;
        bool handled = false;")
string(PREPEND adapter_text "#include \"workspace_band.h\"\n")
use_adapter(xn_workspace workspace_win32.cpp)
target_include_directories(xn_workspace PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

read_adapter(dock_overlay_win32.cpp)
insert_hook("Добавить во вкладки" "Add as tab")
insert_hook("Пристыковать слева" "Dock left")
insert_hook("Пристыковать справа" "Dock right")
insert_hook("Пристыковать сверху" "Dock above")
insert_hook("Пристыковать снизу" "Dock below")
insert_hook("Предпросмотр стыковки" "Docking preview")
use_adapter(xn_workspace dock_overlay_win32.cpp)

# XnWidgets measures push-like checkboxes using the hidden caption and
# draws a check over their centered artwork. Keep the native checked state.
read_adapter(ui_win32.cpp)
string(PREPEND adapter_text "#include \"native_control.h\"\n")
insert_hook("class Dialog final : public win32::EmbeddedForm {"
    "class Dialog final : public win32::EmbeddedForm, public studio::NativeControl {")
insert_hook("HWND window() const override { return window_; }"
    "HWND window() const override { return window_; }
    HWND widgetWindow(int id) const override { return control(id); }
    int tileAt(int id,int x,int y) const override {
        auto it=tileControls_.find(id);
        return it==tileControls_.end() ? 0 : it->second->grid.hit(x,y);
    }")
target_include_directories(xn_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
insert_hook("Область прокрутки" "Scroll area")
insert_hook("Разделитель панелей" "Panel splitter")
insert_hook("case Type::toggleButton: item.minimum = {std::max<LONG>(px(88), extent.cx + px(44)), lineHeight + px(14)};"
    "case Type::toggleButton: item.minimum = {w.showsIconOnly() ? lineHeight + px(14) : std::max<LONG>(px(88), extent.cx + px(44)), lineHeight + px(14)};")
use_adapter(xn_ui ui_win32.cpp)
read_adapter(control_win32.cpp)
insert_hook("if (toggle && checked) {" "if (toggle && checked && !widget->showsIconOnly()) {")
insert_hook("void drawIcon(HDC dc, const Icon& resource, int left, int top, int side)"
    "void drawIcon(HDC dc, const Icon& resource, int left, int top, int side, BYTE opacity)")
insert_hook("{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA}" "{AC_SRC_OVER, 0, opacity, AC_SRC_ALPHA}")
insert_hook("drawIcon(dc, *widget->icon, left, top, size);" "drawIcon(dc, *widget->icon, left, top, size, IsWindowEnabled(window) ? 255 : 96);")
use_adapter(xn_ui control_win32.cpp)
read_adapter(tabs_win32.cpp)
insert_hook("Вкладки" "Tabs")
use_adapter(xn_ui tabs_win32.cpp)
