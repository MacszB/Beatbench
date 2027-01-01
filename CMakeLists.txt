cmake_minimum_required(VERSION 3.25)

# The C++ runtime is linked into the program and the LAME DLL (/MT), so a clean Windows PC needs no
# Visual C++ redistributable (plan Phase 8 gate: a clean install on a second PC). No runtime objects
# cross between the exe and LAME (plain buffers only), so each having its own copy is safe.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Release builds keep their symbols (Beatbench.pdb beside the exe, not shipped) to read crash dumps
add_compile_options("$<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/Zi;/FS>")
add_link_options("$<$<CONFIG:Release>:/DEBUG;/OPT:REF;/OPT:ICF>")

project(BeatbenchNative VERSION 0.1.12 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

include(CTest)
include(FetchContent)

# ---------------------------------------------------------------------------
# Options
# ---------------------------------------------------------------------------
option(BB_BUILD_TESTS "Build bb-tests" ON)
option(BB_ASAN "Build with AddressSanitizer (win-asan preset)" OFF)

# ASIO (plan: Windows environment setup, step 6). BB_ASIO picks where the
# Steinberg ASIO headers come from:
#   AUTO     - EXTERNAL when external/asiosdk/common/asio.h exists, else BUNDLED
#   EXTERNAL - the SDK the user unpacked into external/asiosdk (not in git)
#   BUNDLED  - the copy JUCE 8.0.18 ships in juce_audio_devices/native/asio
#              (Steinberg ASIO License or GPLv3; see docs/DECISIONS.md)
#   OFF      - WASAPI only
set(BB_ASIO "AUTO" CACHE STRING "ASIO header source: AUTO, EXTERNAL, BUNDLED or OFF")
set_property(CACHE BB_ASIO PROPERTY STRINGS AUTO EXTERNAL BUNDLED OFF)
set(BB_ASIO_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/asiosdk" CACHE PATH "Steinberg ASIO SDK folder")

set(BB_ASIO_MODE "${BB_ASIO}")
if(BB_ASIO_MODE STREQUAL "AUTO")
    if(EXISTS "${BB_ASIO_SDK_DIR}/common/asio.h")
        set(BB_ASIO_MODE "EXTERNAL")
    else()
        set(BB_ASIO_MODE "BUNDLED")
    endif()
endif()
if(BB_ASIO_MODE STREQUAL "EXTERNAL" AND NOT EXISTS "${BB_ASIO_SDK_DIR}/common/asio.h")
    message(FATAL_ERROR "BB_ASIO=EXTERNAL but ${BB_ASIO_SDK_DIR}/common/asio.h does not exist")
endif()
if(BB_ASIO_MODE STREQUAL "OFF")
    set(BB_HAVE_ASIO OFF)
else()
    set(BB_HAVE_ASIO ON)
endif()
message(STATUS "Beatbench: ASIO ${BB_ASIO_MODE} (JUCE_ASIO=${BB_HAVE_ASIO})")

if(BB_ASAN AND MSVC)
    add_compile_options(/fsanitize=address /Zi)
    add_link_options(/INCREMENTAL:NO /DEBUG)
endif()

# ---------------------------------------------------------------------------
# JUCE (git submodule, pinned tag: see README)
# ---------------------------------------------------------------------------
add_subdirectory(external/JUCE EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# Compiler settings for our own code: warnings as errors, third-party headers
# (included with angle brackets) treated as external and not warned about.
# ---------------------------------------------------------------------------
add_library(bb_warnings INTERFACE)
if(MSVC)
    target_compile_options(bb_warnings INTERFACE
        /W4 /WX /permissive- /utf-8 /Zc:__cplusplus /Zc:preprocessor
        /external:anglebrackets /external:W0)
else()
    target_compile_options(bb_warnings INTERFACE -Wall -Wextra -Wpedantic -Werror)
endif()

# ---------------------------------------------------------------------------
# bb_juce: the JUCE modules, compiled once and shared by the app, bb-cli and
# the tests. Usage requirements are re-exported so dependants see the same
# include paths and JUCE_* definitions.
# ---------------------------------------------------------------------------
add_library(bb_juce STATIC)
target_link_libraries(bb_juce
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
        juce::juce_gui_extra
        juce::juce_opengl
        juce::juce_cryptography
    PUBLIC
        juce::juce_recommended_config_flags)

target_compile_definitions(bb_juce
    PUBLIC
        JUCE_ASIO=$<IF:$<BOOL:${BB_HAVE_ASIO}>,1,0>
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=0
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LV2=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        JUCE_MODAL_LOOPS_PERMITTED=0
        BB_VERSION_STRING="${PROJECT_VERSION}"
        BB_ASIO_SOURCE="${BB_ASIO_MODE}"
    INTERFACE
        $<TARGET_PROPERTY:bb_juce,COMPILE_DEFINITIONS>)

option(BB_ASIO_DEBUG "Log every ASIO driver call (JUCE_ASIO_DEBUGGING); bb-cli prints the log" OFF)
if(BB_ASIO_DEBUG)
    target_compile_definitions(bb_juce PUBLIC JUCE_ASIO_DEBUGGING=1)
endif()

if(BB_ASIO_MODE STREQUAL "EXTERNAL")
    target_compile_definitions(bb_juce PUBLIC JUCE_ASIO_USE_EXTERNAL_SDK=1)
    target_include_directories(bb_juce SYSTEM PUBLIC "${BB_ASIO_SDK_DIR}/common")
endif()

target_include_directories(bb_juce INTERFACE $<TARGET_PROPERTY:bb_juce,INCLUDE_DIRECTORIES>)
set_target_properties(bb_juce PROPERTIES FOLDER "third-party")

# ---------------------------------------------------------------------------
# Our shared static libraries (plan: Repository layout and build).
# More libraries (bb_model, bb_dsp, bb_io, bb_assistant, bb_ui) are added
# as their first sources arrive.
# ---------------------------------------------------------------------------
add_library(bb_engine STATIC
    src/engine/TestTone.cpp
    src/engine/TestTone.h
    src/engine/AudioEngine.cpp
    src/engine/AudioEngine.h
    src/engine/Mixer.cpp
    src/engine/Mixer.h
    src/engine/Scheduler.cpp
    src/engine/Scheduler.h
    src/engine/VoiceGraph.cpp
    src/engine/VoiceGraph.h
    src/engine/Voices.cpp
    src/engine/Voices.h
    src/engine/Engines.cpp
    src/engine/Engines.h
    src/engine/Instruments.cpp
    src/engine/Instruments.h
    src/platform/Resource.h
    src/platform/windows/Resource.cpp
    src/engine/RenderOne.cpp
    src/engine/RenderOne.h
    src/engine/SongRender.cpp
    src/engine/SongRender.h
    src/engine/LivePlayer.cpp
    src/engine/AscPreview.cpp
    src/engine/PartPreview.cpp
    src/engine/DemoVocal.cpp
    src/engine/PluginVoice.cpp
    src/engine/PluginFx.cpp
    src/engine/LinkedPlugins.cpp
    src/engine/LivePlayer.h
    src/engine/VocalChain.cpp
    src/engine/VocalChain.h
    src/sampler/SampleStore.cpp
    src/sampler/SampleStore.h
    src/sampler/SamplerVoice.cpp
    src/sampler/SamplerVoice.h
    src/sampler/SamplerTools.cpp
    src/sampler/SamplerTools.h
    src/sampler/Stretch.cpp
    src/sampler/Stretch.h
    src/midi/LiveMidiInput.cpp
    src/midi/LiveMidiInput.h
    src/mix/Finish.cpp
    src/mix/Finish.h
    src/sidechain/Autopilot.cpp
    src/sidechain/Autopilot.h
    src/vocals/Feedback.cpp
    src/vocals/Feedback.h
    src/vocals/TakeStore.cpp
    src/vocals/TakeStore.h
    src/vocals/VocalProcessor.cpp
    src/vocals/VocalProcessor.h
    src/dsp/VocalDsp.cpp
    src/dsp/VocalDsp.h)
target_include_directories(bb_engine PUBLIC src)
target_link_libraries(bb_engine PUBLIC bb_juce bb_dsp bb_model PRIVATE bb_warnings)

# The recorded instruments (tools/make-instruments.py) go into each program as a resource, 1:1
set_source_files_properties(assets/instruments.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/assets/instruments.zip;${CMAKE_CURRENT_SOURCE_DIR}/assets/vocals.zip;${CMAKE_CURRENT_SOURCE_DIR}/assets/speech.zip")
function(bb_embed_instruments target)
    target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/assets/instruments.rc")
endfunction()

# The assistant: prompt, actions, the built-in helper and the providers (Phase 7)
add_library(bb_assistant STATIC
    src/assistant/Prompt.cpp
    src/assistant/Prompt.h
    src/assistant/Actions.cpp
    src/assistant/Actions.h
    src/assistant/Helper.cpp
    src/assistant/Helper.h
    src/assistant/Lesson.cpp
    src/assistant/Lesson.h
    src/assistant/HelperCommands.cpp
    src/assistant/HelperCommands.h
    src/assistant/HelperEdits.cpp
    src/assistant/HelperSeveral.cpp
    src/assistant/MusicMap.cpp
    src/assistant/HelperSeveral.h
    src/assistant/HelperGraph.cpp
    src/assistant/HelperGraph.h
    src/assistant/HelperVocals.cpp
    src/assistant/HelperVocals.h
    src/assistant/HelperStyles.cpp
    src/assistant/HelperMeaning.cpp
    src/assistant/HelperMeaning.h
    src/assistant/SongFeel.cpp
    src/assistant/SongFeel.h
    src/assistant/HelperEdits.h
    src/assistant/HelperWords.cpp
    src/assistant/HelperWords.h
    src/assistant/Providers.cpp
    src/assistant/Providers.h
    src/assistant/OfflineAi.cpp
    src/assistant/OfflineAi.h
    src/platform/HiddenProcess.h
    src/platform/windows/HiddenProcess.cpp
    src/platform/KeyStore.h
    src/platform/windows/KeyStoreWindows.cpp)
target_include_directories(bb_assistant PUBLIC src)
target_link_libraries(bb_assistant PUBLIC bb_engine bb_model bb_io bb_graph PRIVATE bb_data bb_voice bb_warnings)

add_library(bb_io STATIC
    src/io/WavWriter.cpp
    src/io/WavWriter.h
    src/io/Mp3Writer.cpp
    src/io/Mp3Writer.h
    src/io/AudioImport.cpp
    src/io/AudioImport.h
    src/io/KitImport.cpp
    src/io/KitImport.h
    src/platform/windows/Downloads.cpp
    src/platform/Loopback.h
    src/platform/windows/Loopback.cpp
    src/io/UpdateCheck.cpp
    src/io/Download.cpp
    src/io/PluginInstall.cpp
    src/io/PluginInstall.h
    src/io/Download.h
    src/io/UpdateCheck.h
    src/platform/CrashDump.h
    src/platform/windows/CrashDump.cpp
    src/platform/windows/ThreadTime.cpp
    src/platform/windows/DrawNow.cpp
    src/platform/windows/MediaFoundationDecoder.cpp
    src/platform/windows/MediaFoundationDecoder.h
    src/io/Analysis.cpp
    src/io/Analysis.h
    src/platform/AppPaths.cpp
    src/platform/SaveLater.cpp
    src/platform/AppPaths.h)
target_include_directories(bb_io PUBLIC src)
target_link_libraries(bb_io PUBLIC bb_juce PRIVATE bb_warnings)

# Project model: the web app's project JSON (B.S), migrate() and the factories in core.js
# DSP primitives with Web Audio behaviour (no JUCE needed)
add_library(bb_dsp STATIC
    src/dsp/AutomatedParam.cpp
    src/dsp/AutomatedParam.h
    src/dsp/Biquad.cpp
    src/dsp/Biquad.h
    src/dsp/Primitives.cpp
    src/dsp/Primitives.h
    src/dsp/Oscillator.cpp
    src/dsp/Oscillator.h
    src/dsp/Compressor.cpp
    src/dsp/Compressor.h
    src/dsp/Convolver.cpp
    src/dsp/Loudness.cpp
    src/dsp/Loudness.h
    src/dsp/MasterStage.cpp
    src/dsp/MasterStage.h
    src/dsp/Convolver.h
    src/dsp/BufferSource.cpp
    src/dsp/BufferSource.h
    src/dsp/PitchTrack.cpp
    src/dsp/PitchTrack.h)
target_include_directories(bb_dsp PUBLIC src)
target_link_libraries(bb_dsp PRIVATE bb_warnings)

# The window manager's logic (no drawing; tested)
add_library(bb_ui_logic STATIC
    src/ui/WindowLayout.cpp
    src/ui/WindowLayout.h)
target_include_directories(bb_ui_logic PUBLIC src)
target_link_libraries(bb_ui_logic PUBLIC bb_juce PRIVATE bb_warnings)

# The web app's fonts (assets/fonts, SIL OFL), for the app's look-and-feel
juce_add_binary_data(bb_fonts
    NAMESPACE FontData
    HEADER_NAME FontData.h
    SOURCES assets/fonts/Inter-Regular.ttf assets/fonts/Inter-Medium.ttf assets/fonts/Inter-SemiBold.ttf
            assets/fonts/SpaceGrotesk-Medium.ttf assets/fonts/SpaceGrotesk-Bold.ttf)

# THIRD_PARTY_NOTICES.txt from the manifest and the licence texts (shipped with the app and shown in
# its Licences window); configure again when either changes
include(cmake/MakeNotices.cmake)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY.json")
file(GLOB BB_LICENSE_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/licenses/*")
bb_make_notices("${CMAKE_CURRENT_SOURCE_DIR}/THIRD_PARTY.json" "${CMAKE_CURRENT_SOURCE_DIR}/licenses" "${CMAKE_CURRENT_BINARY_DIR}/THIRD_PARTY_NOTICES.txt")
juce_add_binary_data(bb_notices
    NAMESPACE NoticesData
    HEADER_NAME NoticesData.h
    SOURCES "${CMAKE_CURRENT_BINARY_DIR}/THIRD_PARTY_NOTICES.txt")

juce_add_binary_data(bb_data
    NAMESPACE BinaryData
    HEADER_NAME BinaryData.h
    SOURCES data/sounds.json data/instruments.json data/grooves.json data/settings.json data/assistant-rules.txt data/assistant-nav.json data/vocals.json data/offline-ai.txt data/offline-ai-grammar.txt data/plugins.json data/music.txt)

add_library(bb_model STATIC
    src/model/EffectPlaces.cpp
    src/model/PatternMix.cpp
    src/model/JsValue.cpp
    src/model/JsValue.h
    src/model/Project.cpp
    src/model/Project.h
    src/model/SoundCatalog.cpp
    src/model/SoundCatalog.h
    src/model/Portamento.h
    src/model/Settings.cpp
    src/model/Settings.h
    src/model/ProjectState.cpp
    src/model/ProjectStore.cpp
    src/model/ProjectStore.h
    src/model/SoundLibrary.cpp
    src/model/SoundLibrary.h
    src/model/FreePlugins.cpp
    src/model/FreePlugins.h
    src/model/Battle.cpp
    src/model/Battle.h
    src/model/Lookup.cpp
    src/model/Lookup.h
    src/model/VocalPresets.cpp
    src/model/VocalPresets.h
    src/model/Sidechain.cpp
    src/model/Sidechain.h
    src/midi/MidiFile.cpp
    src/midi/MidiFile.h
    src/midi/MidiLearn.cpp
    src/midi/MidiLearn.h
    src/midi/MidiRoutes.cpp
    src/midi/MidiRoutes.h
    src/model/ProjectState.h)
target_include_directories(bb_model PUBLIC src)
target_link_libraries(bb_model PUBLIC bb_juce PRIVATE bb_data bb_warnings)

# ---------------------------------------------------------------------------
# The app
# ---------------------------------------------------------------------------
# Debug static libraries sometimes come out corrupt (LNK1235), also with Defender excluded; building
# again fixes it. Writing each archive fresh (not updating the old one in place) is a first measure;
# it did not cure it (see docs/PORTING_LOG.md).
foreach(lib bb_juce bb_engine bb_assistant bb_io bb_dsp bb_ui_logic bb_model)
    add_custom_command(TARGET ${lib} PRE_LINK COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE:${lib}> VERBATIM)
endforeach()

# ---------------------------------------------------------------------------
# bb_plugins: VST3 hosting (Phase 9); bb-plugin-scan: the helper that loads each plug-in on its own
# ---------------------------------------------------------------------------
add_library(bb_plugins STATIC
    src/plugins/PluginScan.cpp)
target_include_directories(bb_plugins PUBLIC src)
target_link_libraries(bb_plugins PUBLIC bb_juce PRIVATE bb_warnings)

juce_add_console_app(bb-plugin-scan
    PRODUCT_NAME "bb-plugin-scan"
    COMPANY_NAME "Beatbench")
target_sources(bb-plugin-scan PRIVATE tools/bb-plugin-scan/main.cpp)
target_link_libraries(bb-plugin-scan PRIVATE bb_plugins bb_warnings)

juce_add_gui_app(BeatbenchNative
    PRODUCT_NAME "Beatbench"
    COMPANY_NAME "Beatbench"
    VERSION "${PROJECT_VERSION}"
    NEEDS_WEB_BROWSER FALSE
    NEEDS_CURL FALSE)

target_sources(BeatbenchNative PRIVATE
    src/app/Main.cpp
    src/app/MainWindow.cpp
    src/app/MainWindow.h
    src/app/MainComponent.cpp
    src/app/SoundAbPanel.cpp
    src/app/SoundAbPanel.h
    src/ui/Theme.cpp
    src/ui/Theme.h
    src/ui/Widgets.cpp
    src/ui/Widgets.h
    src/ui/Toolbar.cpp
    src/ui/Toolbar.h
    src/ui/Workspace.cpp
    src/ui/Workspace.h
    src/ui/Browser.cpp
    src/ui/Browser.h
    src/ui/SoundMenu.h
    src/ui/AssistantDock.cpp
    src/ui/AssistantDock.h
    src/ui/SettingsPanel.cpp
    src/ui/PluginsPanel.cpp
    src/ui/FreePluginsWindow.cpp
    src/ui/FreePluginsWindow.h
    src/ui/FinishWindow.cpp
    src/ui/FinishWindow.h
    src/ui/AiVocalWindow.cpp
    src/ui/AiVocalWindow.h
    src/ui/EffectPlacesPanel.cpp
    src/ui/EffectPlacesPanel.h
    src/ui/PluginWindow.h
    src/ui/GraphView.cpp
    src/ui/GraphView.h
    src/ui/PluginsPanel.h
    src/ui/SettingsPanel.h
    src/ui/SoundPicker.cpp
    src/ui/SoundPicker.h
    src/ui/ChannelRack.cpp
    src/ui/ChannelRack.h
    src/ui/PianoRoll.cpp
    src/ui/PianoRoll.h
    src/ui/Playlist.cpp
    src/ui/Playlist.h
    src/ui/MixerView.cpp
    src/ui/MixerView.h
    src/ui/SidechainView.cpp
    src/ui/SidechainView.h
    src/ui/AboutWindows.cpp
    src/ui/AboutWindows.h
    src/ui/AssistantSettings.cpp
    src/ui/AssistantSettings.h
    src/ui/Guide.cpp
    src/ui/LessonPanel.cpp
    src/ui/LessonPanel.h
    src/ui/Guide.h
    src/ui/PlaylistWindow.cpp
    src/ui/PlaylistWindow.h
    src/ui/PitchGraph.cpp
    src/ui/PitchGraph.h
    src/ui/VocalView.cpp
    src/ui/VocalView.h
    src/ui/SamplerView.cpp
    src/ui/SamplerView.h
    src/ui/MidiImportDialog.cpp
    src/ui/MidiImportDialog.h
    src/ui/MidiPanel.cpp
    src/ui/MidiPanel.h
    src/ui/Icons.h
    src/app/MainComponent.h)
add_custom_command(TARGET BeatbenchNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_BINARY_DIR}/THIRD_PARTY_NOTICES.txt" "$<TARGET_FILE_DIR:BeatbenchNative>/THIRD_PARTY_NOTICES.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/licenses" "$<TARGET_FILE_DIR:BeatbenchNative>/licenses"
    VERBATIM)
bb_embed_instruments(BeatbenchNative)
if(MSVC)
    set_source_files_properties(src/app/MainComponent.cpp PROPERTIES COMPILE_OPTIONS "/bigobj") # (the self-tests live in it)
endif()
target_link_libraries(BeatbenchNative PRIVATE bb_notices bb_assistant bb_engine bb_io bb_fonts bb_ui_logic bb_plugins bb_warnings)
# the plug-in scanner sits next to Beatbench.exe
add_dependencies(BeatbenchNative bb-plugin-scan)
add_custom_command(TARGET BeatbenchNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:bb-plugin-scan> $<TARGET_FILE_DIR:BeatbenchNative>
    VERBATIM)

# ---------------------------------------------------------------------------
# bb-cli: headless command-line tool
# ---------------------------------------------------------------------------
juce_add_console_app(bb-cli
    PRODUCT_NAME "bb-cli"
    VERSION "${PROJECT_VERSION}")
target_sources(bb-cli PRIVATE tools/bb-cli/main.cpp)
bb_embed_instruments(bb-cli)
target_link_libraries(bb-cli PRIVATE bb_engine bb_io bb_warnings)

# ---------------------------------------------------------------------------
# Signalsmith Stretch (the sampler's fit to tempo: time-stretch that keeps the pitch), header-only, MIT,
# with Signalsmith Linear (its FFT), MIT. Pinned to the versions that go together.
# ---------------------------------------------------------------------------
FetchContent_Declare(signalsmith-linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG 0.6.4
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_Declare(signalsmith-stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE
    SYSTEM)
FetchContent_MakeAvailable(signalsmith-linear signalsmith-stretch)
target_link_libraries(bb_engine PRIVATE signalsmith-stretch)
set_source_files_properties(src/sampler/Stretch.cpp PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:MSVC>:/bigobj>")

# ---------------------------------------------------------------------------
# LAME (MP3 export): built from the unmodified 3.100 source as its own DLL, which
# the app loads at run time, so users can swap it (LGPL; plan: Licence compliance).
# ---------------------------------------------------------------------------
FetchContent_Declare(lame
    URL https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz
    URL_HASH SHA256=ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
    SOURCE_SUBDIR no-cmake-here
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lame)
file(GLOB BB_LAME_SOURCES "${lame_SOURCE_DIR}/libmp3lame/*.c" "${lame_SOURCE_DIR}/libmp3lame/vector/*.c")
file(WRITE "${CMAKE_BINARY_DIR}/lame-config/config.h" "#include \"configMS.h\"\n")
add_library(mp3lame SHARED ${BB_LAME_SOURCES})
set_target_properties(mp3lame PROPERTIES OUTPUT_NAME libmp3lame WINDOWS_EXPORT_ALL_SYMBOLS ON)
target_include_directories(mp3lame PRIVATE "${CMAKE_BINARY_DIR}/lame-config" "${lame_SOURCE_DIR}" "${lame_SOURCE_DIR}/include" "${lame_SOURCE_DIR}/libmp3lame")
target_compile_definitions(mp3lame PRIVATE HAVE_CONFIG_H HAVE_XMMINTRIN_H _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_DEPRECATE)
if(MSVC)
    target_compile_options(mp3lame PRIVATE /W0)
endif()
add_dependencies(BeatbenchNative mp3lame)
add_custom_command(TARGET BeatbenchNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:mp3lame> $<TARGET_FILE_DIR:BeatbenchNative>)
target_include_directories(bb_io PRIVATE "${lame_SOURCE_DIR}/include")

# ---------------------------------------------------------------------------
# AI vocals: ONNX Runtime runs the voice model (MIT; its /MT build, which needs nothing installed, as a DLL loaded at run
# time), and the WORLD vocoder sings (modified BSD). Stay on 1.30: the 1.32 build holds code that sends usage data
# to Microsoft (look for winhttp and events.data.microsoft.com in the DLL before taking a newer one).
# ---------------------------------------------------------------------------
FetchContent_Declare(onnxruntime
    URL https://github.com/csukuangfj/onnxruntime-libs/releases/download/v1.30.0/onnxruntime-win-x64-MT-Release-1.30.0.tar.bz2
    URL_HASH SHA256=8b7b1609eea5f539e2bf1c9ef1d526c6ff9ed1de031258c36c4d835839c9af30
    SOURCE_SUBDIR no-cmake-here
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_Declare(world
    GIT_REPOSITORY https://github.com/mmorise/World.git
    GIT_TAG c794856b537758a3d300757db2e5e31685a822c2
    SOURCE_SUBDIR no-cmake-here)
FetchContent_MakeAvailable(onnxruntime world)
file(GLOB BB_WORLD_SOURCES "${world_SOURCE_DIR}/src/*.cpp")
add_library(bb_world STATIC ${BB_WORLD_SOURCES})
target_include_directories(bb_world SYSTEM PUBLIC "${world_SOURCE_DIR}/src")
if(MSVC)
    target_compile_options(bb_world PRIVATE /W0)
endif()
add_library(bb_voice STATIC
    src/vocals/Pronounce.cpp
    src/vocals/Pronounce.h
    src/vocals/OtherLanguages.cpp
    src/vocals/OtherLanguages.h
    src/vocals/Perform.cpp
    src/vocals/Perform.h
    src/vocals/AiVocal.cpp
    src/vocals/AiVocal.h)
target_include_directories(bb_voice PUBLIC src)
target_include_directories(bb_voice SYSTEM PRIVATE "${onnxruntime_SOURCE_DIR}/include")
target_link_libraries(bb_voice PUBLIC bb_juce PRIVATE bb_engine bb_io bb_world bb_warnings)
target_link_libraries(BeatbenchNative PRIVATE bb_voice)
# the musical graph: equations as sounds
add_library(bb_graph STATIC
    src/graph/Formula.cpp
    src/graph/Formula.h
    src/graph/Graph.cpp
    src/graph/Graph.h
    src/graph/Voices.cpp
    src/graph/Beats.cpp
    src/graph/Beats.h
    src/graph/Compose.cpp
    src/graph/Compose.h
    src/graph/Voices.h)
target_include_directories(bb_graph PUBLIC src)
target_link_libraries(bb_graph PUBLIC bb_juce PRIVATE bb_model bb_warnings)
target_link_libraries(BeatbenchNative PRIVATE bb_graph)
add_custom_command(TARGET BeatbenchNative POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${onnxruntime_SOURCE_DIR}/lib/onnxruntime.dll" $<TARGET_FILE_DIR:BeatbenchNative>)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(BB_BUILD_TESTS AND BUILD_TESTING)
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.16.1
        GIT_SHALLOW TRUE
        SYSTEM)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    include(Catch)

    add_executable(bb-tests
        tests/unit/TestToneTests.cpp
        tests/unit/WavWriterTests.cpp
        tests/unit/JsonTests.cpp
        tests/unit/ModelTests.cpp
        tests/unit/ProjectStoreTests.cpp
        tests/unit/SampleStoreTests.cpp
        tests/unit/SamplerTests.cpp
        tests/unit/SoundLibraryTests.cpp
        tests/unit/BattleTests.cpp
        tests/unit/HelperBench.cpp
        tests/unit/OfflineAiTests.cpp
        tests/unit/FreePluginsTests.cpp
        tests/unit/FinishTests.cpp
        tests/unit/SongFeelTests.cpp
        tests/unit/SamplerToolsTests.cpp
        tests/unit/MidiTests.cpp
        tests/unit/MidiRoutesTests.cpp
        tests/unit/SidechainTests.cpp
        tests/unit/TakeStoreTests.cpp
        tests/unit/VocalDspTests.cpp
        tests/unit/VocalPresetsTests.cpp
        tests/unit/LookupTests.cpp
        tests/unit/AssistantTests.cpp
        tests/unit/ProviderTests.cpp
        tests/unit/MetronomeTests.cpp
        tests/unit/MidiLearnTests.cpp
        tests/unit/PerfTests.cpp
        tests/unit/InputPickTests.cpp
        tests/unit/LiveBendTests.cpp
        tests/unit/AscPreviewTests.cpp
        tests/unit/MidiPreviewTests.cpp
        tests/unit/VocalPresetTests.cpp
        tests/unit/DemoVocalTests.cpp
        tests/unit/PluginScanTests.cpp
        tests/unit/PluginVoiceTests.cpp
        tests/unit/PluginFxTests.cpp
        tests/unit/PluginExportTests.cpp
        tests/unit/AutomatedParamTests.cpp
        tests/unit/BiquadTests.cpp
        tests/unit/PrimitivesTests.cpp
        tests/unit/OscillatorTests.cpp
        tests/unit/CompressorTests.cpp
        tests/unit/ConvolverTests.cpp
        tests/unit/BufferSourceTests.cpp
        tests/unit/InstrumentsTests.cpp
        tests/unit/GlideTests.cpp
        tests/unit/SaveLaterTests.cpp
        tests/unit/MixerTests.cpp
        tests/unit/SchedulerTests.cpp
        tests/unit/GoldenSoundsTests.cpp
        tests/unit/CompressorGoldenTests.cpp
        tests/unit/AllocationTests.cpp
        tests/unit/AiVocalTests.cpp
        tests/unit/EffectPlacesTests.cpp
        tests/unit/PluginTimeTests.cpp
        tests/unit/PatternMixTests.cpp
        tests/unit/GraphTests.cpp
    tests/unit/HelperVocalTests.cpp
        tests/unit/WindowLayoutTests.cpp)
    bb_embed_instruments(bb-tests)
    target_link_libraries(bb-tests PRIVATE bb_assistant bb_engine bb_io bb_model bb_dsp bb_ui_logic bb_plugins bb_voice bb_graph bb_warnings Catch2::Catch2WithMain)
    add_custom_command(TARGET bb-tests POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${onnxruntime_SOURCE_DIR}/lib/onnxruntime.dll" $<TARGET_FILE_DIR:bb-tests>)
    add_dependencies(bb-tests bb-plugin-scan)
    target_compile_definitions(bb-tests PRIVATE BB_PLUGIN_SCAN_EXE="$<TARGET_FILE:bb-plugin-scan>")
    target_compile_definitions(bb-tests PRIVATE BB_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
    # The golden checks render hundreds of sounds: Release runs them, Debug skips the [slow] ones
    # (run them there with: bb-tests "[slow]").
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        catch_discover_tests(bb-tests DISCOVERY_MODE PRE_TEST TEST_SPEC "~[slow]")
    else()
        catch_discover_tests(bb-tests DISCOVERY_MODE PRE_TEST)
    endif()

    # Test plug-ins for VST3 hosting (Phase 9): never installed or shipped. The crash plug-in has no
    # moduleinfo.json, so a scan has to load it (and it crashes when it is created).
    foreach(kind 1 2 3)
        if(kind EQUAL 1)
            set(bb_pname "BB Test Synth")
            set(bb_ptarget bb-test-synth)
            set(bb_pcode Bts1)
            set(bb_psynth TRUE)
            set(bb_pmanifest TRUE)
        elseif(kind EQUAL 2)
            set(bb_pname "BB Test Gain")
            set(bb_ptarget bb-test-gain)
            set(bb_pcode Btg1)
            set(bb_psynth FALSE)
            set(bb_pmanifest TRUE)
        else()
            set(bb_pname "BB Test Crash")
            set(bb_ptarget bb-test-crash)
            set(bb_pcode Btc1)
            set(bb_psynth FALSE)
            set(bb_pmanifest FALSE)
        endif()
        juce_add_plugin(${bb_ptarget}
            PRODUCT_NAME "${bb_pname}"
            COMPANY_NAME "Beatbench Tests"
            BUNDLE_ID com.beatbench.tests.${bb_ptarget}
            PLUGIN_MANUFACTURER_CODE Bbts
            PLUGIN_CODE ${bb_pcode}
            IS_SYNTH ${bb_psynth}
            NEEDS_MIDI_INPUT ${bb_psynth}
            FORMATS VST3
            VST3_AUTO_MANIFEST ${bb_pmanifest}
            COPY_PLUGIN_AFTER_BUILD FALSE)
        target_sources(${bb_ptarget} PRIVATE tests/plugins/TestPlugin.cpp)
        target_compile_definitions(${bb_ptarget} PUBLIC BB_TEST_KIND=${kind} JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
        target_link_libraries(${bb_ptarget} PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
        set_target_properties(${bb_ptarget} PROPERTIES FOLDER "tests")
        add_dependencies(bb-tests ${bb_ptarget}_VST3)
    endforeach()
    target_compile_definitions(bb-tests PRIVATE BB_TEST_PLUGINS_DIR="${CMAKE_CURRENT_BINARY_DIR}")

    # Licence manifest check (plan: Licence compliance > Repository and build)
    find_program(BB_PWSH NAMES pwsh powershell)
    if(BB_PWSH)
        add_test(NAME check-licenses
            COMMAND "${BB_PWSH}" -NoProfile -ExecutionPolicy Bypass
                    -File "${CMAKE_CURRENT_SOURCE_DIR}/tools/check-licenses.ps1"
                    -RepoRoot "${CMAKE_CURRENT_SOURCE_DIR}"
                    -BuildDir "${CMAKE_BINARY_DIR}")
    endif()
endif()
