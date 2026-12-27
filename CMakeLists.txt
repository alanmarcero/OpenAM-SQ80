# OpenAM-SQ80: Hardware-Level 1987 SQ-80 Cross-Wave Synthesizer Emulator
cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment target")
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS Universal architectures")
    endif()
endif()
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
endif()

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" OPENAM_SQ80_VERSION LIMIT_COUNT 1)
string(STRIP "${OPENAM_SQ80_VERSION}" OPENAM_SQ80_VERSION)

project(OpenAM-SQ80 VERSION ${OPENAM_SQ80_VERSION} LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_compile_options(
        $<$<COMPILE_LANGUAGE:CXX>:/clang:-fdelayed-template-parsing>
        $<$<COMPILE_LANGUAGE:CXX>:/clang:-Wno-delayed-template-parsing-in-cxx20>)
endif()

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(OpenAMSuite)
include(CTest)

option(OPENAM_SQ80_BUILD_PLUGIN "Build JUCE VST3 / AU / LV2 / CLAP / Standalone plugin" ON)
option(OPENAM_SQ80_BUILD_TESTS "Build CTest unit and UI test suites" ON)
option(OPENAM_SQ80_BUILD_SHOT "Build headless OpenAMSQ80Shot screenshot tool" ON)
option(OPENAM_SQ80_TRADEMARK_FREE "Swap third-party hardware branding to OpenAM-SQ80" OFF)
set(OPENAM_SQ80_JUCE_DIR "" CACHE PATH "Optional local JUCE 8.0.9 source directory")
set(OPENAM_SQ80_EMBED_ROM_DIR "" CACHE PATH "Optional private directory containing SQ-80 ROM files or zip to embed")

function(openam_sq80_apply_flags TARGET_NAME)
    if(MSVC)
        target_compile_options(${TARGET_NAME} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/O2> /fp:precise /W3 /wd4244 /wd4267)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${TARGET_NAME} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/clang:-O3>)
        endif()
    else()
        # Use -iquote so root VERSION never shadows libc++ <version> on case-insensitive APFS.
        target_compile_options(${TARGET_NAME} PRIVATE
            -iquote "${CMAKE_CURRENT_SOURCE_DIR}"
            -ffp-contract=off
            -Wall -Wextra)
    endif()
endfunction()

# Pure C++20 hardware & DSP core (zero JUCE dependency).
add_library(sq80_core STATIC
    src/hw/Cpu6809e.cpp
    src/hw/Mc68681Duart.cpp
    src/hw/Es5503Doc.cpp
    src/hw/Sq80KpcVfd.cpp
    src/hw/Sq80Rom.cpp
    src/hw/Sq80Board.cpp
    src/sysex/Sq80Patch.cpp
    src/dsp/Sq80Engine.cpp
    src/dsp/Sq80StandaloneEngine.cpp
)
set_target_properties(sq80_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(sq80_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(NOT MSVC)
    target_compile_options(sq80_core PUBLIC -iquote "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
openam_sq80_apply_flags(sq80_core)

if(OPENAM_SQ80_BUILD_TESTS)
    foreach(t IN ITEMS test_6809e test_es5503 test_duart test_cem3379 test_sq80_rom test_sq80_hw test_sq80_sysex)
        add_executable(${t} "tests/${t}.cpp")
        target_link_libraries(${t} PRIVATE sq80_core)
        target_compile_definitions(${t} PRIVATE SQ80_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/presets")
        openam_sq80_apply_flags(${t})
        add_test(NAME ${t} COMMAND ${t})
    endforeach()
endif()

if(OPENAM_SQ80_BUILD_PLUGIN OR OPENAM_SQ80_BUILD_SHOT)
    if(OPENAM_SQ80_JUCE_DIR AND EXISTS "${OPENAM_SQ80_JUCE_DIR}/CMakeLists.txt")
        message(STATUS "[OpenAM-SQ80] Using local JUCE at: ${OPENAM_SQ80_JUCE_DIR}")
        add_subdirectory("${OPENAM_SQ80_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
    else()
        include(FetchContent)
        FetchContent_Declare(
            JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.9
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(JUCE)
    endif()

    set(SQ80_ASSET_FILES
        fonts/Archivo-BoldItalic.ttf
        fonts/Archivo-SemiBoldItalic.ttf
        fonts/ArchivoCondensed-Bold.ttf
        fonts/ArchivoCondensed-BoldItalic.ttf
        fonts/ArchivoSemiCondensed-Bold.ttf
        fonts/JetBrainsMono-Medium.ttf
        fonts/Jost-Bold.ttf
        fonts/Jost-SemiBold.ttf
        fonts/Jost-Medium.ttf
        presets/Alan_M_SQ80_Bank_A.syx
        presets/sq80_factory_v180.syx
    )

    juce_add_binary_data(Sq80Assets
        HEADER_NAME "Sq80BinaryData.h"
        NAMESPACE Sq80BinaryData
        SOURCES ${SQ80_ASSET_FILES}
    )
    set_target_properties(Sq80Assets PROPERTIES POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(Sq80Assets PRIVATE -iquote "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    set(SQ80_EMBED_TARGET "")
    set(SQ80_EMBED_DEFS "")
    if(OPENAM_SQ80_EMBED_ROM_DIR AND EXISTS "${OPENAM_SQ80_EMBED_ROM_DIR}")
        file(GLOB _sq80_embed_files LIST_DIRECTORIES false
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.bin"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.BIN"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.rom"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.ROM"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.low"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.hig"
            "${OPENAM_SQ80_EMBED_ROM_DIR}/*.zip")
        if(_sq80_embed_files)
            juce_add_binary_data(Sq80EmbeddedRomData
                HEADER_NAME "Sq80EmbeddedRomData.h"
                NAMESPACE Sq80EmbeddedRomData
                SOURCES ${_sq80_embed_files}
            )
            set_target_properties(Sq80EmbeddedRomData PROPERTIES POSITION_INDEPENDENT_CODE ON)
            set(SQ80_EMBED_TARGET Sq80EmbeddedRomData)
            list(APPEND SQ80_EMBED_DEFS OPENAM_SQ80_HAS_EMBEDDED_ROM=1)
            message(STATUS "[OpenAM-SQ80] Private embedded ROM dir enabled: ${OPENAM_SQ80_EMBED_ROM_DIR}")
        endif()
    endif()

    set(SQ80_PLUGIN_SOURCES
        src/plugin/Sq80Params.h
        src/plugin/PluginProcessor.h
        src/plugin/PluginProcessor.cpp
        src/plugin/PluginEditor.h
        src/plugin/PluginEditor.cpp
        src/ui/Sq80Fonts.h
        src/ui/BloomPass.h
        src/ui/BloomPass.cpp
        src/ui/Sq80VfdDisplay.h
        src/ui/Sq80VfdDisplay.cpp
        src/ui/Sq80Keybed.h
        src/ui/Sq80Keybed.cpp
        src/ui/Sq80EditorDeck.h
        src/ui/Sq80EditorDeck.cpp
        src/ui/Sq80Panel.h
        src/ui/Sq80Panel.cpp
    )

    set(SQ80_TM_DEF OPENAM_SQ80_TRADEMARK_FREE=$<BOOL:${OPENAM_SQ80_TRADEMARK_FREE}>)

    set(SQ80_FORMATS "" CACHE STRING "Plugin formats (default: VST3 Standalone; AU on macOS; LV2 on Linux)")
    if(SQ80_FORMATS)
        set(_formats ${SQ80_FORMATS})
    else()
        set(_formats VST3 Standalone)
        if(APPLE)
            list(APPEND _formats AU)
        elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            list(APPEND _formats LV2)
        endif()
    endif()

    if(OPENAM_SQ80_BUILD_PLUGIN)
        juce_add_plugin(OpenAM_SQ80
            PRODUCT_NAME "OpenAM-SQ80"
            COMPANY_NAME "Alan Marcero"
            COMPANY_WEBSITE "https://github.com/alanmarcero/OpenAM-SQ80"
            BUNDLE_ID "com.alanmarcero.openamsq80"
            PLUGIN_MANUFACTURER_CODE Amrc
            PLUGIN_CODE Sq80
            LV2URI "https://github.com/alanmarcero/OpenAM-SQ80"
            IS_SYNTH TRUE
            NEEDS_MIDI_INPUT TRUE
            NEEDS_MIDI_OUTPUT TRUE
            IS_MIDI_EFFECT FALSE
            EDITOR_WANTS_KEYBOARD_FOCUS TRUE
            COPY_PLUGIN_AFTER_BUILD FALSE
            MICROPHONE_PERMISSION_ENABLED FALSE
            AU_MAIN_TYPE kAudioUnitType_MusicDevice
            VST3_CATEGORIES Instrument Synth
            FORMATS ${_formats}
            ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        )
        target_sources(OpenAM_SQ80 PRIVATE ${SQ80_PLUGIN_SOURCES})
        target_include_directories(OpenAM_SQ80 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(OpenAM_SQ80 PUBLIC
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_VST3_CAN_REPLACE_VST2=0
            JUCE_REPORT_APP_USAGE=0
            ${SQ80_TM_DEF}
            ${SQ80_EMBED_DEFS}
        )
        openam_sq80_apply_flags(OpenAM_SQ80)
        target_link_libraries(OpenAM_SQ80
            PRIVATE
                sq80_core
                Sq80Assets
                ${SQ80_EMBED_TARGET}
                juce::juce_audio_utils
                juce::juce_audio_processors
                juce::juce_gui_extra
                $<$<PLATFORM_ID:Linux>:atomic>
            PUBLIC
                juce::juce_recommended_config_flags
        )
        openam_configure_audio_drivers(OpenAM_SQ80)
        openam_attach_low_latency_standalone(OpenAM_SQ80 "${CMAKE_CURRENT_SOURCE_DIR}/src/suite/LowLatencyStandaloneApp.cpp")
        openam_add_clap_target(OpenAM_SQ80 "com.alanmarcero.openamsq80" instrument synthesizer polyphonic stereo)
        openam_sign_macos_bundles(OpenAM_SQ80)
    endif()

    set(SQ80_APP_DEFS
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_REPORT_APP_USAGE=0
        JUCE_STANDALONE_APPLICATION=1
        JucePlugin_Build_Standalone=0
        JucePlugin_Name="OpenAM-SQ80"
        JucePlugin_VersionString="${OPENAM_SQ80_VERSION}"
        JucePlugin_IsSynth=1
        JucePlugin_WantsMidiInput=1
        JucePlugin_ProducesMidiOutput=1
        JucePlugin_IsMidiEffect=0
        JucePlugin_EditorRequiresKeyboardFocus=1
        ${SQ80_TM_DEF}
        ${SQ80_EMBED_DEFS}
    )

    if(OPENAM_SQ80_BUILD_SHOT)
        juce_add_console_app(OpenAMSQ80Shot PRODUCT_NAME "OpenAMSQ80Shot")
        target_sources(OpenAMSQ80Shot PRIVATE tools/render_screenshot.cpp ${SQ80_PLUGIN_SOURCES})
        target_include_directories(OpenAMSQ80Shot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(OpenAMSQ80Shot PRIVATE ${SQ80_APP_DEFS})
        openam_sq80_apply_flags(OpenAMSQ80Shot)
        target_link_libraries(OpenAMSQ80Shot PRIVATE
            sq80_core
            Sq80Assets
            ${SQ80_EMBED_TARGET}
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
            juce::juce_recommended_config_flags
        )
        if(MSVC)
            target_link_options(OpenAMSQ80Shot PRIVATE /STACK:16777216)
        endif()
    endif()

    if(OPENAM_SQ80_BUILD_TESTS AND OPENAM_SQ80_BUILD_PLUGIN)
        juce_add_console_app(test_sq80_ui PRODUCT_NAME "test_sq80_ui")
        target_sources(test_sq80_ui PRIVATE tests/test_sq80_ui.cpp ${SQ80_PLUGIN_SOURCES})
        target_include_directories(test_sq80_ui PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
        target_compile_definitions(test_sq80_ui PRIVATE ${SQ80_APP_DEFS})
        openam_sq80_apply_flags(test_sq80_ui)
        target_link_libraries(test_sq80_ui PRIVATE
            sq80_core
            Sq80Assets
            ${SQ80_EMBED_TARGET}
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_extra
            $<$<PLATFORM_ID:Linux>:atomic>
            juce::juce_recommended_config_flags
        )
        if(MSVC)
            target_link_options(test_sq80_ui PRIVATE /STACK:16777216)
        endif()
        add_test(NAME test_sq80_ui COMMAND test_sq80_ui --norom)
    endif()
endif()
