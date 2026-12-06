cmake_minimum_required(VERSION 3.26)
project(LTechWicked VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(MSVC)
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT EpisodeRuntime)
    include(InstallRequiredSystemLibraries)
endif()
set(WICKED_EDITOR ON)
set(WICKED_TESTS OFF)
set(WICKED_IMGUI_EXAMPLE OFF)
set(WICKED_WINDOWS_TEMPLATE OFF)
set(donor "${CMAKE_CURRENT_SOURCE_DIR}/../WickedEngine")
add_subdirectory("${donor}" wicked EXCLUDE_FROM_ALL)
add_custom_target(ltech_editor ALL DEPENDS Editor
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${donor}/WickedEngine/shaders" "$<TARGET_FILE_DIR:Editor>/shaders")
add_custom_target(export_test_room
    COMMAND "$<TARGET_FILE:Editor>" --export-room
        "${CMAKE_CURRENT_SOURCE_DIR}/maps/test-room.wiscene" "${CMAKE_CURRENT_SOURCE_DIR}/maps/test-room.server.json"
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/wicked/Editor"
    DEPENDS ltech_editor VERBATIM)

add_library(room_map STATIC room_map.cpp)
target_link_libraries(room_map PUBLIC WickedEngine)
target_include_directories(room_map PRIVATE "${donor}/Editor")
set_property(SOURCE "${donor}/Editor/main_Windows.cpp" TARGET_DIRECTORY Editor
    APPEND PROPERTY COMPILE_DEFINITIONS wWinMain=WickedEditorMain)
target_sources(Editor PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/room_editor.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/arena_map.cpp")
target_include_directories(Editor PRIVATE "${donor}/Editor")
target_link_libraries(Editor PRIVATE room_map)
add_library(room_physics STATIC room_physics.cpp)
add_library(game_protocol INTERFACE)
target_include_directories(game_protocol INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/../game")
target_link_libraries(room_physics PUBLIC room_map game_protocol PRIVATE Jolt)
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../examples/pickup" pickup)
include(room_das_sdk.cmake)
add_library(game_script STATIC game_script.cpp stream_commands.cpp)
target_include_directories(game_script PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(game_script PUBLIC DAS_ENABLE_DLL=1)
target_link_libraries(game_script PUBLIC room_das)
add_library(arena_rules STATIC "../game/arena/world.cpp" "../game/arena/player_controller.cpp"
    "../game/arena/weapons.cpp" "../game/arena/enemies.cpp" "../game/arena/projectile.cpp")
target_link_libraries(arena_rules PUBLIC game_protocol game_script)
add_dependencies(arena_rules episode_scripts)
add_library(room_host STATIC room_host.cpp room_save.cpp room_script.cpp gameplay_world.cpp patrol.cpp arena_host.cpp room_stream.cpp submap_stream.cpp)
target_include_directories(room_host PRIVATE "${donor}/Editor")
target_link_libraries(room_host PUBLIC room_physics pickup_core arena_rules)
add_executable(ltech_client WIN32 client.cpp room_hud.cpp check_lan.cpp arena_view.cpp check_arena_client.cpp gameplay_view.cpp)
target_include_directories(ltech_client PRIVATE "${donor}/Editor")
add_library(room_lan STATIC lan_wire.cpp lan_client.cpp arena_wire.cpp)
target_include_directories(room_lan PRIVATE "${donor}/Editor")
target_link_libraries(room_lan PUBLIC game_protocol PRIVATE pickup_core ws2_32 ole32)
target_link_libraries(ltech_client PRIVATE room_lan room_host)
add_executable(ltech_server lan_server.cpp)
target_include_directories(ltech_server PRIVATE "${donor}/Editor")
target_link_libraries(ltech_server PRIVATE room_lan room_host)
target_compile_options(ltech_client PRIVATE /utf-8)
add_executable(ltech_server_probe server_probe.cpp check_pickup.cpp check_door.cpp check_arena_host.cpp check_gameplay_world.cpp)
target_include_directories(ltech_server_probe PRIVATE "${donor}/Editor")
target_link_libraries(ltech_server_probe PRIVATE room_host)

function(package_maps target)
    foreach(asset IN LISTS ARGN)
        list(APPEND files "${CMAKE_CURRENT_SOURCE_DIR}/maps/${asset}")
    endforeach()
    add_custom_target(${target}
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/maps"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${files} "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/maps"
        VERBATIM)
endfunction()
package_maps(room_client_maps test-room.wiscene arena.wiscene)
package_maps(room_server_maps test-room.server.json arena.server.json)
add_custom_target(brush_room_assets
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/maps/BrushRoom" VERBATIM)
add_dependencies(ltech_client brush_room_assets)
add_dependencies(ltech_server brush_room_assets)
add_dependencies(ltech_client room_client_maps)
add_dependencies(ltech_server room_server_maps)
add_dependencies(ltech_server_probe room_server_maps room_scripts)
add_dependencies(ltech_server room_scripts)
add_dependencies(ltech_client room_scripts)
add_custom_target(room_client_assets
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/librequake/room_models" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/models"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${CMAKE_CURRENT_SOURCE_DIR}/../game/librequake/licenses" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/licenses/LibreQuake"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/audio"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/audio/battery.wav"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/audio/battery.wav"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/checkpoints"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/checkpoints/door-40.json"
        "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/$<CONFIG>/checkpoints/door-40.json" VERBATIM)
add_dependencies(ltech_client room_client_assets)
add_custom_command(TARGET ltech_client POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${donor}/WickedEngine/dxcompiler.dll" "$<TARGET_FILE_DIR:ltech_client>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
        "${donor}/WickedEngine/shaders" "$<TARGET_FILE_DIR:ltech_client>/shaders"
    VERBATIM)
enable_testing()
option(LTECH_XN_EDITOR "Build the Windows XnWidgets world editor" OFF)
if(LTECH_XN_EDITOR)
    add_subdirectory(editor)
    include(editor/package.cmake)
endif()
add_test(NAME gameplay_room_two_clients COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_gameplay_room.ps1" -Bin "$<TARGET_FILE_DIR:ltech_client>" -Reports "${CMAKE_BINARY_DIR}/gameplay-runs")
add_test(NAME gameplay_enemy_two_clients COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_gameplay_room.ps1" -Enemy -Bin "$<TARGET_FILE_DIR:ltech_client>" -Reports "${CMAKE_BINARY_DIR}/enemy-runs")
set_tests_properties(gameplay_room_two_clients gameplay_enemy_two_clients PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 100)
add_test(NAME brush_room_stream_two_clients COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_gameplay_room.ps1" -Stream -Bin "$<TARGET_FILE_DIR:ltech_client>" -Reports "${CMAKE_BINARY_DIR}/brush-stream-runs")
set_tests_properties(brush_room_stream_two_clients PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 100)
add_executable(ltech_stream_io_tests check_stream_io.cpp)
target_include_directories(ltech_stream_io_tests PRIVATE "${donor}/Editor")
target_link_libraries(ltech_stream_io_tests PRIVATE room_host)
add_test(NAME brush_room_stream_async COMMAND ltech_stream_io_tests "${CMAKE_CURRENT_SOURCE_DIR}/editor/examples/BrushRoom.ltmap")
set_tests_properties(brush_room_stream_async PROPERTIES TIMEOUT 20)
add_library(episode_data STATIC episode_data.cpp)
target_link_libraries(episode_data PUBLIC arena_rules)
add_executable(quake_cook episode_cook.cpp)
target_link_libraries(quake_cook PRIVATE episode_data)
add_library(episode_host STATIC episode_host.cpp episode_net.cpp)
target_include_directories(episode_host PRIVATE "${donor}/Editor")
target_link_libraries(episode_host PUBLIC episode_data room_host room_lan)
add_executable(quake_server episode_server.cpp check_episode_scripts.cpp)
target_link_libraries(quake_server PRIVATE episode_host)
target_include_directories(quake_server PRIVATE "${donor}/Editor")
add_executable(quake_client WIN32 episode_client.cpp episode_art.cpp episode_view_weapon.cpp episode_surfaces.cpp episode_monsters.cpp episode_enemy_fx.cpp episode_footsteps.cpp episode_impacts.cpp)
target_include_directories(quake_client PRIVATE "${donor}/Editor")
target_link_libraries(quake_client PRIVATE episode_host)
target_compile_options(quake_client PRIVATE /utf-8)
add_custom_command(TARGET quake_client POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${donor}/WickedEngine/dxcompiler.dll" "$<TARGET_FILE_DIR:quake_client>"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different "${donor}/WickedEngine/shaders" "$<TARGET_FILE_DIR:quake_client>/shaders")
add_custom_target(episode_surface_shaders
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:quake_client>/shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders/episodeSkyPS.hlsl" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/episodeLiquidPS.hlsl"
        "$<TARGET_FILE_DIR:quake_client>/shaders" VERBATIM)
add_dependencies(quake_client episode_surface_shaders)
set(LTECH_EPISODE_CONTENT "" CACHE PATH "Optional locally cooked Episode 1 content to use for integration tests")
if(LTECH_EPISODE_CONTENT)
    add_test(NAME quake_episode_campaign COMMAND quake_server --verify --content "${LTECH_EPISODE_CONTENT}")
    if(EXISTS "${LTECH_EPISODE_CONTENT}/visual/sources.json")
        file(READ "${LTECH_EPISODE_CONTENT}/visual/sources.json" episode_sources LIMIT 4096)
        if(episode_sources MATCHES "lq_e0m1")
            add_test(NAME quake_game_script_reload COMMAND quake_server --content "${LTECH_EPISODE_CONTENT}"
                --verify-scripts "${CMAKE_BINARY_DIR}/game-reload")
            add_test(NAME quake_registered_pickup_lan COMMAND powershell -NoProfile -ExecutionPolicy Bypass
                -File "${CMAKE_CURRENT_SOURCE_DIR}/test_episode_lan.ps1" -Package "$<TARGET_FILE_DIR:quake_client>"
                -Content "${LTECH_EPISODE_CONTENT}" -Reports "${CMAKE_BINARY_DIR}/pickup-race"
                -PickupRace bank_nail_cache -AmmoSlot 1 -Amount 18)
            set_tests_properties(quake_registered_pickup_lan PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)
        endif()
    endif()
    add_test(NAME quake_episode_solo COMMAND quake_client --content "${LTECH_EPISODE_CONTENT}" --check "${CMAKE_BINARY_DIR}/episode-solo")
    set_tests_properties(quake_episode_solo PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 120)
endif()
add_executable(arena_rules_tests "../game/arena/tests.cpp")
target_link_libraries(arena_rules_tests PRIVATE arena_rules)
add_test(NAME arena_gameplay_rules COMMAND arena_rules_tests)
add_test(NAME arena_solo_playthrough COMMAND ltech_client --verify-arena-solo "${CMAKE_BINARY_DIR}/arena-solo")
set_tests_properties(arena_solo_playthrough PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 90)
add_test(NAME headless_physics COMMAND ltech_server_probe)
add_test(NAME gameplay_core_state COMMAND ltech_server_probe --verify-gameplay-core "${CMAKE_BINARY_DIR}/gameplay-core")
add_test(NAME headless_arena_combat COMMAND ltech_server_probe --verify-arena "${CMAKE_CURRENT_SOURCE_DIR}/maps/arena.server.json")
add_test(NAME headless_room_pickup COMMAND ltech_server_probe --verify-pickup)
add_test(NAME moving_door_script_reload COMMAND ltech_server_probe --verify-script "${CMAKE_BINARY_DIR}/moving-door-script")
add_test(NAME door_write_40 COMMAND ltech_server_probe --save-door "${CMAKE_BINARY_DIR}/door-test/room.json")
add_test(NAME door_load_40 COMMAND ltech_server_probe --load-door "${CMAKE_BINARY_DIR}/door-test/room.json")
add_test(NAME door_packaged_checkpoint COMMAND ltech_server_probe --load-door "${CMAKE_CURRENT_SOURCE_DIR}/checkpoints/door-40.json")
add_test(NAME door_legacy_save COMMAND "${CMAKE_COMMAND}" "-DPROBE=$<TARGET_FILE:ltech_server_probe>"
    "-DCHECKPOINT=${CMAKE_CURRENT_SOURCE_DIR}/checkpoints/door-40.json" "-DSCRATCH=${CMAKE_BINARY_DIR}/legacy-save"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/test_legacy_save.cmake")
set_tests_properties(door_write_40 PROPERTIES FIXTURES_SETUP door_checkpoint)
set_tests_properties(door_load_40 PROPERTIES FIXTURES_REQUIRED door_checkpoint)
add_test(NAME gameplay_pickup COMMAND pickup_demo)
add_executable(room_map_tests room_map_tests.cpp)
target_link_libraries(room_map_tests PRIVATE room_physics)
add_test(NAME room_map_validation COMMAND room_map_tests "${CMAKE_CURRENT_SOURCE_DIR}/maps/test-room.server.json")
add_test(NAME editor_map_roundtrip COMMAND "${CMAKE_COMMAND}" "-DEDITOR=$<TARGET_FILE:Editor>"
    "-DCOMPARE=$<TARGET_FILE:room_map_tests>" "-DMAPS=${CMAKE_CURRENT_SOURCE_DIR}/maps"
    "-DSCRATCH=${CMAKE_BINARY_DIR}/map-roundtrip" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_editor_export.cmake")
set_tests_properties(editor_map_roundtrip PROPERTIES LABELS gpu TIMEOUT 240)
foreach(hz IN ITEMS 30 60 144)
    add_test(NAME room_playthrough_${hz} COMMAND ltech_client "--verify${hz}")
    set_tests_properties(room_playthrough_${hz} PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 180)
endforeach()
set_tests_properties(editor_map_roundtrip PROPERTIES RESOURCE_LOCK wicked_gpu)
add_test(NAME arena_editor_roundtrip COMMAND "${CMAKE_COMMAND}" "-DEDITOR=$<TARGET_FILE:Editor>"
    "-DCOMPARE=$<TARGET_FILE:room_map_tests>" "-DMAPS=${CMAKE_CURRENT_SOURCE_DIR}/maps" "-DMAP_NAME=arena"
    "-DSCRATCH=${CMAKE_BINARY_DIR}/arena-roundtrip" -P "${CMAKE_CURRENT_SOURCE_DIR}/test_editor_export.cmake")
set_tests_properties(arena_editor_roundtrip PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 240)
find_program(NODE_EXECUTABLE node)
if(NODE_EXECUTABLE)
    execute_process(COMMAND "${NODE_EXECUTABLE}" -p "process.versions.node"
        OUTPUT_VARIABLE node_version OUTPUT_STRIP_TRAILING_WHITESPACE)
endif()
if(node_version VERSION_GREATER_EQUAL 20)
    add_test(NAME quake_asset_converters COMMAND "${NODE_EXECUTABLE}" --test
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/quake_assets/test/convert.test.mjs")
    add_test(NAME quake_editor_import COMMAND "${NODE_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../tools/quake_assets/test/editor-smoke.mjs" "$<TARGET_FILE:Editor>")
    set_tests_properties(quake_editor_import PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 250)
endif()
add_test(NAME lan_room_playthrough COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_lan.ps1" -Server "$<TARGET_FILE:ltech_server>"
    -Client "$<TARGET_FILE:ltech_client>" -Scratch "${CMAKE_BINARY_DIR}/lan-tests")
set_tests_properties(lan_room_playthrough PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)
add_test(NAME lan_room_script_reload COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_lan.ps1" -Server "$<TARGET_FILE:ltech_server>"
    -Client "$<TARGET_FILE:ltech_client>" -Scratch "${CMAKE_BINARY_DIR}/lan-tests" -Reload)
add_test(NAME lan_room_restore_door COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_lan.ps1" -Server "$<TARGET_FILE:ltech_server>"
    -Client "$<TARGET_FILE:ltech_client>" -Scratch "${CMAKE_BINARY_DIR}/lan-tests"
    -Checkpoint "${CMAKE_CURRENT_SOURCE_DIR}/checkpoints/door-40.json")
set_tests_properties(lan_room_script_reload lan_room_restore_door PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)
add_test(NAME arena_lan_playthrough COMMAND powershell -NoProfile -ExecutionPolicy Bypass
    -File "${CMAKE_CURRENT_SOURCE_DIR}/test_lan.ps1" -Server "$<TARGET_FILE:ltech_server>"
    -Client "$<TARGET_FILE:ltech_client>" -Scratch "${CMAKE_BINARY_DIR}/arena-tests" -Arena)
set_tests_properties(arena_lan_playthrough PROPERTIES LABELS gpu RESOURCE_LOCK wicked_gpu TIMEOUT 150)
