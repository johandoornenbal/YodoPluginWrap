cmake_minimum_required(VERSION 3.22)
if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Supported Mac architecture")
    set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version")
endif()
project(YodoPluginWrap VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(CTest)
include(FetchContent)
set(JUCE_PATH "" CACHE PATH "Optional JUCE 8.0.12 checkout")
if(JUCE_PATH)
    add_subdirectory("${JUCE_PATH}" "${CMAKE_BINARY_DIR}/JUCE")
else()
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 29396c22c93392d6738e021b83196283d6e4d850 GIT_SHALLOW FALSE)
    FetchContent_MakeAvailable(JUCE)
endif()
juce_add_plugin(YodoPluginWrap
    COMPANY_NAME "Doornenbal Audio"
    BUNDLE_ID "nl.doornenbal.yodopluginwrap"
    PLUGIN_MANUFACTURER_CODE Jdau
    PLUGIN_CODE YpW1
    FORMATS VST3
    PRODUCT_NAME "YODO Plugin Wrap"
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE VST3_CATEGORIES Fx)
juce_generate_juce_header(YodoPluginWrap)
target_sources(YodoPluginWrap PRIVATE Source/Processor.cpp Source/Editor.cpp Source/ReaperActions.cpp Source/ReaperImport.cpp)
target_compile_definitions(YodoPluginWrap PUBLIC DONT_SET_USING_JUCE_NAMESPACE=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>)
target_link_libraries(YodoPluginWrap PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
if(BUILD_TESTING)
    add_library(ebur128_reference STATIC third_party/libebur128/ebur128.c)
    target_include_directories(ebur128_reference PUBLIC third_party/libebur128 PRIVATE third_party/libebur128/queue)
    if(UNIX)
        target_link_libraries(ebur128_reference PUBLIC m)
    endif()
    add_executable(loudness_tests tests/LoudnessTests.cpp)
    target_include_directories(loudness_tests PRIVATE Source)
    target_link_libraries(loudness_tests PRIVATE ebur128_reference)
    add_test(NAME loudness_match COMMAND loudness_tests)
endif()

if(BUILD_TESTING)
    add_executable(plugin_checks tests/PluginChecks.cpp)
    target_include_directories(plugin_checks PRIVATE Source "${JUCE_MODULES_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/YodoPluginWrap_artefacts/JuceLibraryCode")
    target_compile_definitions(plugin_checks PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
    target_link_libraries(plugin_checks PRIVATE YodoPluginWrap)
    add_test(NAME plugin_state_and_comparison COMMAND plugin_checks)
    set_tests_properties(plugin_state_and_comparison PROPERTIES TIMEOUT 20)
endif()
