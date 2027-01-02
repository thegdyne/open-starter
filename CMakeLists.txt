cmake_minimum_required(VERSION 3.25)

# This tells cmake we have goodies in the /cmake folder
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include (PamplejuceVersion)

# Modern concise way to add dependencies to your project
include (CPM)

# Configures universal binaries and decides which version of macOS to support
include(PamplejuceMacOS)
# The oldest macOS supported. Pamplejuce says 10.14, which Apple's current tools no longer build for.
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "The oldest macOS supported" FORCE)

# Couple tweaks that IMO should be JUCE defaults
include(JUCEDefaults)

# The plugin's identity: the only place it is set. Scripts read these lines
# (scripts/identity.sh), so keep each as set(NAME "value") on one line. Change PRODUCT_NAME,
# BUNDLE_ID and PLUGIN_CODE for each new plugin (README.md); never change them once released.
#
# PROJECT_NAME is the internal CMake target name (no spaces). It appears only in build
# output (Pamplejuce_artefacts, Pamplejuce_VST3), never in a host, so it stays.
set(PROJECT_NAME "Pamplejuce")
# What DAWs display, and the bundle file names (Plugin Starter.vst3).
set(PRODUCT_NAME "SamplePLYR")
set(COMPANY_NAME "Rumination Lab")
# Also the CLAP id.
set(BUNDLE_ID "com.ruminationlab.sampleplyr")
# Four characters each. The manufacturer code is the company's, the same for every plugin.
# The plugin code must differ from every other plugin of the company's (Time Looper is TmLp).
set(PLUGIN_MANUFACTURER_CODE "Rmlb")
set(PLUGIN_CODE "SmPl")

# The capsule this plugin builds: its folder, with the fixed file names Parameters.h, Capsule.h,
# midi-map.json, ui/ and tests/ (source/capsules/example/Capsule.h). The only line to
# change for another capsule.
set(CAPSULE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/source/capsules/sampleplyr")

# Change me! Set the plugin formats you want built
# Valid choices: AAX Unity VST VST3 AU AUv3 Standalone
set(FORMATS Standalone AU VST3 AUv3)

# Force JUCE to work with sccache
# instruct MSVC to embed debug info (/Z7) instead of emitting a .pdb
set(CMAKE_POLICY_DEFAULT_CMP0141        NEW      CACHE STRING "" FORCE)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded CACHE STRING "" FORCE)

# For simplicity, the name of the CMake project is also the name of the target
project(${PROJECT_NAME} VERSION ${CURRENT_VERSION})

# Log build environment info (after project() so compiler info is available)
include(PamplejuceLog)

# Defines the pamplejuce_* functions we call below (also fetches Catch2 at include time)
include(PamplejuceFunctions)

# JUCE is setup as a submodule in the /JUCE folder
# Locally, you must run `git submodule update --init --recursive` once
# and later `git submodule update --remote --merge` to keep it up to date
# On Github Actions, this is done as a part of actions/checkout
add_subdirectory(JUCE)

# Add CLAP format
add_subdirectory(modules/clap-juce-extensions EXCLUDE_FROM_ALL)

# Add any other modules you want modules here, before the juce_add_plugin call
# juce_add_module(modules/my_module)

# This adds the melatonin inspector module
add_subdirectory (modules/melatonin_inspector)

# See `docs/CMake API.md` in the JUCE repo for all config options
juce_add_plugin("${PROJECT_NAME}"
    # Icons for the standalone app
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.png"

    # Change me!
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE   # Windows only
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COMPANY_NAME "${COMPANY_NAME}"
    BUNDLE_ID "${BUNDLE_ID}"

    # On MacOS, plugin is copied to /Users/yourname/Library/Audio/Plug-Ins/
    COPY_PLUGIN_AFTER_BUILD TRUE

    PLUGIN_MANUFACTURER_CODE "${PLUGIN_MANUFACTURER_CODE}"
    PLUGIN_CODE "${PLUGIN_CODE}"
    # MIDI in for MIDI learn: an AU "MIDI-controlled effect" (aumf); an aufx effect gets no
    # MIDI (docs/SPEC.md, MIDI control). Still an audio effect slot in Logic.
    NEEDS_MIDI_INPUT TRUE
    # A plugin that plays MIDI (a capsule with sendMidi, source/engine/MidiPorts.h) also needs NEEDS_MIDI_OUTPUT TRUE here.
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    FORMATS "${FORMATS}"

    # The name of your final executable
    # This is how it's listed in the DAW
    # This can be different from PROJECT_NAME and can have spaces!
    # You might want to use v${MAJOR_VERSION} here once you go to v2...
    PRODUCT_NAME "${PRODUCT_NAME}")

# This lets us use our code in both the JUCE targets and our Test target
# Without running into ODR violations
add_library(SharedCode INTERFACE)

clap_juce_extensions_plugin(TARGET "${PROJECT_NAME}"
    CLAP_ID "${BUNDLE_ID}"
    CLAP_FEATURES instrument sampler stereo)

# Enable fast math, C++23 and a few other target defaults
pamplejuce_shared_code_defaults()


# Manually list all .h and .cpp files for the plugin
# If you are like me, you'll use globs for your sanity.
# Just ensure you employ CONFIGURE_DEPENDS so the build system picks up changes
# If you want to appease the CMake gods and avoid globs, manually add files like so:
# set(SourceFiles Source/PluginEditor.h Source/PluginProcessor.h Source/PluginEditor.cpp Source/PluginProcessor.cpp)
# The framework's sources, then the one capsule's (CAPSULE_DIR, without its tests). Other
# capsule folders are not built. The framework includes the capsule's files by name
# (#include <Capsule.h>), from CAPSULE_DIR on the include path.
file(GLOB_RECURSE SourceFiles CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/source/*.h")
list(FILTER SourceFiles EXCLUDE REGEX "/source/(capsules|standalone)/")
file(GLOB_RECURSE CapsuleFiles CONFIGURE_DEPENDS "${CAPSULE_DIR}/*.cpp" "${CAPSULE_DIR}/*.h")
list(FILTER CapsuleFiles EXCLUDE REGEX "^${CAPSULE_DIR}/tests/")
target_sources(SharedCode INTERFACE ${SourceFiles} ${CapsuleFiles})
target_include_directories(SharedCode INTERFACE "${CAPSULE_DIR}")
# CLAP's own headers, for the events a plugin sends itself (source/engine/MidiPorts.h). Headers only: the CLAP is built as before.
set(CLAP_EXTENSIONS "${CMAKE_CURRENT_SOURCE_DIR}/modules/clap-juce-extensions")
target_include_directories(SharedCode SYSTEM INTERFACE "${CLAP_EXTENSIONS}/include"
    "${CLAP_EXTENSIONS}/clap-libs/clap/include" "${CLAP_EXTENSIONS}/clap-libs/clap-helpers/include")

# The standalone app on Linux starts at 48000 Hz and 512 samples: JUCE's own starts at 8000 and 16 there.
if (UNIX AND NOT APPLE AND TARGET "${PROJECT_NAME}_Standalone")
    target_sources("${PROJECT_NAME}_Standalone" PRIVATE source/standalone/StandaloneApp.cpp)
    target_compile_definitions("${PROJECT_NAME}_Standalone" PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
endif ()

# The default MIDI CC map, generated from the capsule's midi-map.json (validated at configure time).
include("${CMAKE_CURRENT_SOURCE_DIR}/midi/MidiMap.cmake")
plugin_midi_map(SharedCode "${CAPSULE_DIR}/midi-map.json" "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The build number: the date and time (UTC) of the commit, for the nameplate's hover text. In a header that only the
# editor includes, so a new commit doesn't compile everything again. Empty when there is no git.
execute_process(COMMAND "${CMAKE_COMMAND}" -E env TZ=UTC0 git log -1 --date=format-local:%y%m%d.%H%M --format=%cd
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE BUILD_NUMBER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/BuildNumber.h"
    CONTENT "#pragma once\ninline constexpr const char* buildNumber = \"${BUILD_NUMBER}\";\n")
target_include_directories(SharedCode INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")

# The page in the plugin's window: the framework's files, and the capsule's whole ui/ folder with
# the page/ folder of each library it uses (source/library/<name>/page/).
include("${CMAKE_CURRENT_SOURCE_DIR}/source/ui/PageFiles.cmake")
plugin_page_files(PluginUI PluginUI "${CMAKE_CURRENT_SOURCE_DIR}/source/ui"
    JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js)
plugin_check_own_page("${CAPSULE_DIR}/ui")
plugin_page_libraries(CAPSULE_LIBRARIES "${CAPSULE_DIR}/ui")
plugin_page_files(CapsulePage CapsulePage "${CAPSULE_DIR}/ui" LIBRARIES ${CAPSULE_LIBRARIES})

# MacOS only: Cleans up folder and target organization on Xcode.
pamplejuce_xcode_prettify()

# This is where you can set preprocessor definitions for JUCE and your plugin
target_compile_definitions(SharedCode
    INTERFACE

    JUCE_WEB_BROWSER=1
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1   # Windows only
    JUCE_USE_CURL=0     # If you set this to 1, add `NEEDS_CURL TRUE` to the `juce_add_plugin` call
    JUCE_VST3_CAN_REPLACE_VST2=0

    # Uncomment if you are paying for a an Indie/Pro license or releasing under GPLv3
    # JUCE_DISPLAY_SPLASH_SCREEN=0

    # lets the app known if we're Debug or Release
    CMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    # The capsule's MIDI map, for the test that compares it with the built table
    CAPSULE_MIDI_MAP="${CAPSULE_DIR}/midi-map.json"
    VERSION="${CURRENT_VERSION}"

)

# The debug session log (source/engine/DebugLog.h), only for scripts/build-local.sh --debug. Nothing that ships has it:
# off, none of it is compiled, and CI (which makes the macOS and Windows releases) can't turn it on.
option(PLUGIN_DEBUG_LOG "Write a log of play tests, for scripts/debug-session.sh" OFF)
if (PLUGIN_DEBUG_LOG)
    if (DEFINED ENV{CI})
        message(FATAL_ERROR "PLUGIN_DEBUG_LOG is on: CI builds are for release, and no release has the debug log")
    endif ()
    target_compile_definitions(SharedCode INTERFACE PLUGIN_DEBUG_LOG=1)
endif ()

# In time with other apps, for an instrument that runs without a DAW (source/library/rumination-lab/sound/LinkedSong.h).
# Off, nothing is fetched and nothing uses the network. Ableton Link 4.1.1, GPL version 2 or later.
option(PLUGIN_LINK "Fetch Ableton Link, for LinkedSong.h" OFF)
if (PLUGIN_LINK)
    include(FetchContent)
    FetchContent_Declare(AbletonLink GIT_REPOSITORY https://github.com/Ableton/link
        GIT_TAG 5ba907ae027a8c2ec8824463e37296dcefc5e9be SOURCE_SUBDIR none)
    FetchContent_MakeAvailable(AbletonLink)
    # Not its AbletonLinkConfig.cmake: that sets C++17 for everything after it.
    include("${abletonlink_SOURCE_DIR}/cmake_include/ConfigureAbletonLink.cmake")
    ConfigureAbletonLink("${abletonlink_SOURCE_DIR}")
    target_compile_definitions(SharedCode INTERFACE PLUGIN_LINK=1)
    target_link_libraries(SharedCode INTERFACE Ableton::Link)
endif ()

# Link to any other modules you added (with juce_add_module) here!
# Usually JUCE modules must have PRIVATE visibility
# See https://github.com/juce-framework/JUCE/blob/master/docs/CMake%20API.md#juce_add_module
# However, with Pamplejuce, you'll link modules to SharedCode with INTERFACE visibility
# This allows the JUCE plugin targets and the Tests target to link against it
target_link_libraries(SharedCode
    INTERFACE
    PluginUI
    CapsulePage
    melatonin_inspector
    juce_audio_utils
    juce_audio_processors
    juce_dsp
    juce_gui_basics
    juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Link-time optimisation for release builds. The Linux dev folder (build-linux) turns it off:
# an LTO link took about 2 minutes on every change (docs/LINUX.md).
option(PLUGIN_LTO "Link-time optimisation in Release builds" ON)
if (PLUGIN_LTO)
    target_link_libraries(SharedCode INTERFACE juce::juce_recommended_lto_flags)
endif ()

# Link the JUCE plugin targets our SharedCode target
target_link_libraries("${PROJECT_NAME}" PRIVATE SharedCode)

# IPP support, comment out to disable
include(PamplejuceIPP)

# Everything related to the tests target
pamplejuce_add_tests()
# The capsule's own tests (CAPSULE_DIR/tests/*.cpp), in the same Tests executable.
file(GLOB_RECURSE CapsuleTests CONFIGURE_DEPENDS "${CAPSULE_DIR}/tests/*.cpp")
target_sources(Tests PRIVATE ${CapsuleTests})
# A page with folders, images and fonts, for tests/PageFiles.cpp.
plugin_page_files(TestPage TestPage "${CMAKE_CURRENT_SOURCE_DIR}/tests/page")
target_link_libraries(Tests PRIVATE TestPage)

# On Linux, juce_add_plugin gives the plugin its WebKit/GTK headers and the embedded
# subprocess helper (NEEDS_WEB_BROWSER); the test executable compiles the same
# juce_gui_extra, so it needs them too. Here rather than in cmake/Tests.cmake, which is the
# upstream cmake-includes submodule.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(Tests PRIVATE juce::pkgconfig_JUCE_BROWSER_LINUX_DEPS)
    juce_link_with_embedded_linux_subprocess(Tests)
endif ()

# A small VST3 host that checks which threads the built plug-in uses to tell the host about
# parameter changes (tools/vst3-thread-probe). Off by default; see docs/LINUX.md.
option(PLUGIN_VST3_PROBE "Build the VST3 thread probe" OFF)
if (PLUGIN_VST3_PROBE)
    juce_add_console_app(Vst3ThreadProbe PRODUCT_NAME "Vst3ThreadProbe")
    target_sources(Vst3ThreadProbe PRIVATE tools/vst3-thread-probe/Main.cpp)
    # Its default CC: the first default CC in the capsule's midi-map.json.
    file(READ "${CAPSULE_DIR}/midi-map.json" probeMap)
    string(JSON probeCc GET "${probeMap}" parameters 0 cc)
    target_compile_definitions(Vst3ThreadProbe PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        PROBE_DEFAULT_CC=${probeCc})
    target_link_libraries(Vst3ThreadProbe PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif ()

# The page's JavaScript tests run under ctest when Node is available (it is on CI).
find_program(NODE_EXECUTABLE node)
if (NODE_EXECUTABLE)
    add_test(NAME RotaryControlJS COMMAND "${NODE_EXECUTABLE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/tests/RotaryControl.test.mjs")
    add_test(NAME PageLinkJS COMMAND "${NODE_EXECUTABLE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/tests/PageLink.test.mjs")
endif()

# Output some config for CI (like our PRODUCT_NAME)
include(GitHubENV)
