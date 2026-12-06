if(NOT WIN32)
    message(FATAL_ERROR "The LTech27 Wicked/DX12 editor requires Windows")
endif()

set(LTECH_XNWIDGETS_SOURCE_DIR "" CACHE PATH "Optional local XnWidgets checkout")
function(add_editor_widgets)
    set(BUILD_TESTING OFF)
    set(XN_BUILD_EXAMPLES OFF)
    if(LTECH_XNWIDGETS_SOURCE_DIR)
        add_subdirectory("${LTECH_XNWIDGETS_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/widgets" EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(xnwidgets GIT_REPOSITORY https://github.com/hutler/XnWidgets.git
            GIT_TAG 939084e6520c835d97593554d363f3d841f17620) # v0.16.0
        FetchContent_MakeAvailable(xnwidgets)
    endif()
endfunction()
add_editor_widgets()

configure_file(version.rc.in version.rc @ONLY)
add_executable(ltech_xn_editor WIN32 main.cpp workspace.cpp perspective.cpp check_hierarchy.cpp check_commands.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
target_compile_definitions(ltech_xn_editor PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(ltech_xn_editor PRIVATE xn_workspace xn_keyed_tree ltech_world_document ltech_wicked_viewport comdlg32 comctl32 shell32)
add_dependencies(ltech_xn_editor brush_room_assets room_client_maps script_runtime ltech_brush_tool)
add_custom_command(TARGET ltech_xn_editor POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${donor}/WickedEngine/dxcompiler.dll" "$<TARGET_FILE_DIR:ltech_xn_editor>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${donor}/WickedEngine/shaders"
        "$<TARGET_FILE_DIR:ltech_xn_editor>/shaders" VERBATIM)
add_test(NAME xn_editor_document COMMAND ltech_xn_editor --check-document
    "${CMAKE_CURRENT_SOURCE_DIR}/../examples/BrushRoom.ltmap" "${CMAKE_BINARY_DIR}/xn-editor-check")
add_test(NAME xn_editor_commands COMMAND ltech_xn_editor --check-commands
    "${CMAKE_CURRENT_SOURCE_DIR}/../examples/BrushRoom.ltmap" "${CMAKE_BINARY_DIR}/xn-command-check")
add_test(NAME xn_editor_discard COMMAND ltech_xn_editor --check-discard
    "${CMAKE_CURRENT_SOURCE_DIR}/../examples/BrushRoom.ltmap" "${CMAKE_BINARY_DIR}/xn-command-check")
set_tests_properties(xn_editor_document xn_editor_commands xn_editor_discard PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 90)
