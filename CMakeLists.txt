cmake_minimum_required(VERSION 3.22)
project(NamChain VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.12)
FetchContent_MakeAvailable(JUCE)

# NeuralAmpModelerCore (needs its Eigen submodule; GIT_SUBMODULES_RECURSE pulls it).
# Pin to a tag/commit that supports the NAM architecture versions you want (v1 and v2).
FetchContent_Declare(NeuralAmpModelerCore
    GIT_REPOSITORY https://github.com/sdatkinson/NeuralAmpModelerCore.git
    GIT_TAG main
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_GetProperties(NeuralAmpModelerCore)
if(NOT neuralampmodelercore_POPULATED)
    FetchContent_Populate(NeuralAmpModelerCore)
endif()

file(GLOB_RECURSE NAM_CORE_SRC ${neuralampmodelercore_SOURCE_DIR}/NAM/*.cpp)
add_library(nam_core OBJECT ${NAM_CORE_SRC})
target_include_directories(nam_core PUBLIC
    ${neuralampmodelercore_SOURCE_DIR}
    ${neuralampmodelercore_SOURCE_DIR}/Dependencies/eigen
    ${neuralampmodelercore_SOURCE_DIR}/Dependencies/nlohmann)
target_compile_definitions(nam_core PUBLIC NAM_SAMPLE_FLOAT)
set_target_properties(nam_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Optional app icon: put a square PNG named icon.png next to this file.
set(NC_ICON_ARGS "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/icon.png")
    set(NC_ICON_ARGS ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/icon.png")
endif()

juce_add_plugin(NamChain
    PRODUCT_NAME "NamChain"
    COMPANY_NAME "NamChain"
    PLUGIN_MANUFACTURER_CODE Nmch
    PLUGIN_CODE Nmc1
    FORMATS Standalone VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Distortion
    COPY_PLUGIN_AFTER_BUILD FALSE
    ${NC_ICON_ARGS})

target_sources(NamChain PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    ChainEngine.cpp
    Nodes.cpp
    Preset.cpp
    Tone3000Client.cpp)

target_compile_definitions(NamChain PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_PLUGINHOST_VST3=1          # lets us host VST3 plugins in the chain
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

target_link_libraries(NamChain PRIVATE
    nam_core
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)

# Helper program that scans ONE plugin file at a time, so a plugin that crashes or hangs while being scanned
# cannot take NamChain down with it.
juce_add_gui_app(NamChainScanner PRODUCT_NAME "NamChainScanner" COMPANY_NAME "NamChain")
target_sources(NamChainScanner PRIVATE Scanner.cpp)
target_compile_definitions(NamChainScanner PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_APPLICATION_NAME_STRING="NamChainScanner"
    JUCE_APPLICATION_VERSION_STRING="1.0")
target_link_libraries(NamChainScanner PRIVATE
    juce::juce_audio_processors
    PUBLIC juce::juce_recommended_config_flags)

# Optional ASIO driver support (Windows). Steinberg's ASIO SDK is not bundled: download it from Steinberg,
# and put its "common" folder where one of these patterns finds it (e.g. asiosdk/common). If it is
# not found the app still builds and uses the normal Windows audio drivers. Check the SDK's licence
# terms (GPLv3 or Steinberg proprietary) before sharing a build with ASIO inside.
if(WIN32)
    # Low-latency option that needs no extra SDK or driver: shows up in Settings as
    # "Windows Audio (Exclusive Mode)".
    target_compile_definitions(NamChain PUBLIC JUCE_WASAPI_EXCLUSIVE=1)

    # Find iasiodrv.h anywhere in the repo (any SDK folder layout), ignoring build output.
    file(GLOB_RECURSE NC_ASIO_HDR "${CMAKE_CURRENT_SOURCE_DIR}/*iasiodrv.h")
    list(FILTER NC_ASIO_HDR EXCLUDE REGEX "/build/")
    if(NC_ASIO_HDR)
        list(GET NC_ASIO_HDR 0 NC_ASIO_FIRST)
        get_filename_component(NC_ASIO_DIR "${NC_ASIO_FIRST}" DIRECTORY)
        message(STATUS "ASIO enabled, SDK headers in ${NC_ASIO_DIR}")

        # JUCE's ASIO code was written for the old SDK, where ASIOInt32 was 'long'. The new open-source SDK
        # declares it as int32_t. Both are 32 bits on Windows (same layout), but C++ treats the pointer types
        # as different. We patch a COPY of the SDK headers in the build folder (the repo is not modified).
        set(NC_ASIO_PATCHED "${CMAKE_BINARY_DIR}/asio_patched")
        file(REMOVE_RECURSE "${NC_ASIO_PATCHED}")
        file(MAKE_DIRECTORY "${NC_ASIO_PATCHED}")
        # Copy ONLY the SDK's header files (never the whole folder: it may be the repo root).
        file(GLOB NC_ASIO_COPY
            "${NC_ASIO_DIR}/asio*.h"
            "${NC_ASIO_DIR}/iasiodrv.h"
            "${NC_ASIO_DIR}/combase.h"
            "${NC_ASIO_DIR}/wxdebug.h")
        file(COPY ${NC_ASIO_COPY} DESTINATION "${NC_ASIO_PATCHED}")
        if(EXISTS "${NC_ASIO_PATCHED}/asio.h")
            file(READ "${NC_ASIO_PATCHED}/asio.h" NC_ASIO_TEXT)
            string(REPLACE "typedef int32_t ASIOInt32;"   "typedef long ASIOInt32;"           NC_ASIO_TEXT "${NC_ASIO_TEXT}")
            string(REPLACE "typedef uint32_t ASIOUInt32;" "typedef unsigned long ASIOUInt32;" NC_ASIO_TEXT "${NC_ASIO_TEXT}")
            file(WRITE "${NC_ASIO_PATCHED}/asio.h" "${NC_ASIO_TEXT}")
            message(STATUS "ASIO headers patched for JUCE (long-based types)")
        endif()

        target_compile_definitions(NamChain PUBLIC JUCE_ASIO=1 IEEE754_64FLOAT=1 NATIVE_INT64=0)
        target_include_directories(NamChain PUBLIC "${NC_ASIO_PATCHED}")
    else()
        message(STATUS "ASIO SDK not found - building without ASIO")
    endif()
endif()
