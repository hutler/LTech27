# The Qt GUI thread already owns a single-threaded COM apartment. Compile the
# Windows audio adapter for that apartment only in the editor executable.
set(audio_source "${donor}/WickedEngine/wiAudio.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${audio_source}")
file(READ "${audio_source}" audio)
function(replace_audio original replacement)
    string(FIND "${audio}" "${original}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "The Wicked audio adapter changed. Review the Qt apartment integration.")
    endif()
    string(REPLACE "${original}" "${replacement}" patched "${audio}")
    set(audio "${patched}" PARENT_SCOPE)
endfunction()
replace_audio("Microsoft::WRL::ComPtr<IXAudio2> audioEngine;" "bool ownsApartment = false;\n\t\tMicrosoft::WRL::ComPtr<IXAudio2> audioEngine;")
replace_audio("hr = xaudio_check(CoInitializeEx(NULL, COINIT_MULTITHREADED));"
    "hr = xaudio_check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));\n\t\t\townsApartment = SUCCEEDED(hr);")
replace_audio("audioEngine->StopEngine();\n\n\t\t\tCoUninitialize();"
    "if (audioEngine) audioEngine->StopEngine();\n\t\t\treverbEffect.Reset();\n\t\t\taudioEngine.Reset();\n\t\t\tif (ownsApartment) CoUninitialize();")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/qt_wiAudio.cpp" CONTENT "${audio}")
add_library(ltech_qt_audio OBJECT "${CMAKE_CURRENT_BINARY_DIR}/qt_wiAudio.cpp")
target_link_libraries(ltech_qt_audio PRIVATE WickedEngine)
target_sources(ltech_qt_editor PRIVATE $<TARGET_OBJECTS:ltech_qt_audio>)

