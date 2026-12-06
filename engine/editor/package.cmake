# Explicit distribution inputs keep other games, saves and test outputs out of the editor ZIP.
set(editor_component COMPONENT WorldEditor EXCLUDE_FROM_ALL)
install(TARGETS ltech_xn_editor RUNTIME DESTINATION "." ${editor_component})
install(FILES "$<TARGET_FILE:ltech_brush_tool>" DESTINATION editor-plugins ${editor_component})
install(FILES ${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}
    "${donor}/WickedEngine/dxcompiler.dll" "$<TARGET_FILE:room_das>" "${room_das}/bin/libDaScriptDyn_runtime.dll"
    DESTINATION "." ${editor_component})
install(DIRECTORY "${room_das}/daslib" "${donor}/WickedEngine/shaders" DESTINATION "." ${editor_component})
# Wicked treats a compiled shader without development metadata as a packaged shader.
# Keep sources too, for permutations first requested on another GPU.
install(DIRECTORY "$<TARGET_FILE_DIR:ltech_xn_editor>/shadercache/hlsl6/" DESTINATION shadercache/hlsl6
    OPTIONAL ${editor_component} FILES_MATCHING PATTERN "*.cso")
install(FILES maps/test-room.wiscene DESTINATION maps ${editor_component})
install(DIRECTORY editor/examples/ DESTINATION maps/BrushRoom ${editor_component})
get_target_property(xn_source xn_workspace SOURCE_DIR)
install(FILES "${xn_source}/LICENSE" DESTINATION licenses RENAME XnWidgets.txt ${editor_component})
install(FILES "${donor}/LICENSE.txt" DESTINATION licenses RENAME WickedEngine.txt ${editor_component})
install(FILES "${donor}/third_party_software.txt" DESTINATION licenses ${editor_component})
install(FILES "${room_das}/LICENSE" ${room_notices} DESTINATION licenses/daslang ${editor_component})
install(FILES ../LICENSE ../THIRD-PARTY-NOTICES.md DESTINATION licenses ${editor_component})
install(FILES editor/START-HERE.txt DESTINATION "." ${editor_component})
