find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)
add_library(ltech_wicked_viewport STATIC wicked_viewport.cpp)
target_link_libraries(ltech_wicked_viewport PRIVATE room_map)
add_library(ltech_brush_tool MODULE plugins/brush_tool.cpp)
set_target_properties(ltech_brush_tool PROPERTIES AUTOMOC ON
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/editor-plugins"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/editor-plugins")
target_link_libraries(ltech_brush_tool PRIVATE Qt6::Widgets)
target_compile_options(ltech_brush_tool PRIVATE /utf-8)
add_library(ltech_world_document STATIC map_store.cpp editor_document.cpp world_document.cpp world_moves.cpp submap_script.cpp)
target_link_libraries(ltech_world_document PUBLIC Qt6::Widgets game_script)
target_compile_options(ltech_world_document PRIVATE /utf-8)
qt_add_executable(ltech_qt_editor WIN32 main.cpp host.cpp host_files.cpp hierarchy_tree.cpp viewport.cpp dock_check.cpp brush_check.cpp manager_check.cpp)
add_dependencies(ltech_qt_editor ltech_brush_tool script_runtime)
target_compile_definitions(ltech_qt_editor PRIVATE QT_NO_KEYWORDS NOMINMAX)
target_compile_options(ltech_qt_editor PRIVATE /utf-8)
target_link_libraries(ltech_qt_editor PRIVATE Qt6::Widgets ltech_wicked_viewport ltech_world_document)
# Embed the adapted object so the static Wicked archive uses the editor's audio backend.
include(qt_audio.cmake)
add_dependencies(ltech_qt_editor room_client_maps)
add_custom_command(TARGET ltech_qt_editor POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::Widgets>" "$<TARGET_FILE:Qt6::Gui>"
        "$<TARGET_FILE:Qt6::Core>" "${donor}/WickedEngine/dxcompiler.dll" "$<TARGET_FILE_DIR:ltech_qt_editor>"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:ltech_qt_editor>/platforms"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
        "$<TARGET_FILE_DIR:ltech_qt_editor>/platforms"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${donor}/WickedEngine/shaders"
        "$<TARGET_FILE_DIR:ltech_qt_editor>/shaders" VERBATIM)
add_test(NAME qt_editor_docking COMMAND "${CMAKE_COMMAND}" "-DEDITOR=$<TARGET_FILE:ltech_qt_editor>"
    "-DREPORTS=${CMAKE_BINARY_DIR}/qt-docking" -P "${CMAKE_CURRENT_SOURCE_DIR}/check_docking.cmake")
set_tests_properties(qt_editor_docking PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)
add_executable(ltech_editor_history_tests history_tests.cpp editor_document.cpp)
target_link_libraries(ltech_editor_history_tests PRIVATE Qt6::Widgets)
target_compile_options(ltech_editor_history_tests PRIVATE /utf-8)
add_test(NAME qt_editor_history COMMAND ltech_editor_history_tests)
add_test(NAME qt_editor_brush COMMAND "$<TARGET_FILE:ltech_qt_editor>" --check-brush "${CMAKE_BINARY_DIR}/brush-check")
set_tests_properties(qt_editor_brush PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 90)
add_test(NAME qt_editor_submap_manager COMMAND "$<TARGET_FILE:ltech_qt_editor>" --check-submaps "${CMAKE_BINARY_DIR}/submap-manager")
set_tests_properties(qt_editor_submap_manager PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 90)
add_executable(ltech_world_tests world_tests.cpp)
target_link_libraries(ltech_world_tests PRIVATE ltech_world_document)
add_dependencies(ltech_world_tests script_runtime)
add_test(NAME qt_world_submap_async COMMAND ltech_world_tests stream "${CMAKE_CURRENT_SOURCE_DIR}/examples/stream_west.das")
add_test(NAME qt_world_object_transfers COMMAND ltech_world_tests transfers)
set_tests_properties(qt_world_submap_async PROPERTIES TIMEOUT 25)
add_test(NAME qt_world_coauthors COMMAND "${CMAKE_COMMAND}" "-DTEST=$<TARGET_FILE:ltech_world_tests>"
    "-DREPORTS=${CMAKE_BINARY_DIR}/world-coauthors" -P "${CMAKE_CURRENT_SOURCE_DIR}/check_coauthors.cmake")
add_test(NAME qt_world_brush_roundtrip COMMAND "${CMAKE_COMMAND}" "-DEDITOR=$<TARGET_FILE:ltech_qt_editor>"
    "-DREPORTS=${CMAKE_BINARY_DIR}/world-roundtrip" -P "${CMAKE_CURRENT_SOURCE_DIR}/check_world.cmake")
set_tests_properties(qt_world_brush_roundtrip PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)

