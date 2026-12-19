# SPDX-License-Identifier: GPL-3.0-or-later
# TommyRompler - plays sample sets by bank and program (a rompler), VST3 for Windows 11. Build: pwsh -File ..\..\common\build.ps1 sampler\TommyRompler
# engine/ is a library of its own under the MIT licence (engine/LICENSE): other programs take it in as it is.
cmake_minimum_required(VERSION 3.25)
project(TommyRompler VERSION 0.1.0 LANGUAGES C CXX RC)
include(../../common/cmake/TommyInstrument.cmake) # JUCE, the compiler's options

# the engine: its own code and JUCE's sound file reading, nothing of the plug-in's
add_library(SamplerEngine STATIC engine/Sfz.cpp engine/Samples.cpp engine/Player.cpp engine/Library.cpp engine/Channel.cpp engine/Multi.cpp engine/Sf2.cpp
  engine/JuceReader.cpp)
target_include_directories(SamplerEngine PUBLIC engine)
target_compile_options(SamplerEngine PRIVATE /utf-8 /W4 /arch:AVX2 /fp:precise)
target_compile_definitions(SamplerEngine PRIVATE _USE_MATH_DEFINES NOMINMAX JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(SamplerEngine PRIVATE juce::juce_audio_formats juce::juce_recommended_config_flags)

juce_add_plugin(TommyRompler PRODUCT_NAME "TommyRompler" COMPANY_NAME "Aweussom" BUNDLE_ID "com.aweussom.TommyRompler"
  PLUGIN_MANUFACTURER_CODE Awsm PLUGIN_CODE TmSm FORMATS VST3 Standalone VST3_CATEGORIES Instrument Sampler
  IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE IS_MIDI_EFFECT FALSE EDITOR_WANTS_KEYBOARD_FOCUS FALSE COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(TommyAssets SOURCES "${TOMMY_COMMON}/assets/fonts/Inter-Regular.ttf"
  "${TOMMY_COMMON}/assets/fonts/Inter-Medium.ttf" "${TOMMY_COMMON}/assets/fonts/Inter-SemiBold.ttf")
add_library(Plugin INTERFACE)
target_sources(Plugin INTERFACE source/PluginProcessor.cpp source/PluginEditor.cpp source/Browser.cpp "${TOMMY_COMMON}/source/LookAndFeel.cpp")
target_include_directories(Plugin INTERFACE source "${TOMMY_COMMON}/source")
target_compile_options(Plugin INTERFACE /utf-8 /Zc:__cplusplus /Zc:preprocessor /bigobj /arch:AVX2)
target_compile_definitions(Plugin INTERFACE _USE_MATH_DEFINES NOMINMAX JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Plugin INTERFACE SamplerEngine TommyAssets juce::juce_audio_utils juce::juce_audio_processors juce::juce_recommended_config_flags)
target_link_libraries(TommyRompler PRIVATE Plugin)

# rompler: the engine on the command line, offline (tools/Render.cpp)
juce_add_console_app(rompler PRODUCT_NAME "rompler")
target_sources(rompler PRIVATE tools/Render.cpp)
target_include_directories(rompler PRIVATE source)
target_compile_options(rompler PRIVATE /utf-8 /Zc:__cplusplus /arch:AVX2)
target_compile_definitions(rompler PRIVATE _USE_MATH_DEFINES NOMINMAX JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
target_link_libraries(rompler PRIVATE SamplerEngine juce::juce_audio_formats juce::juce_recommended_config_flags)

# the library that ships inside the plug-in (Contents/Resources/library): the maps in library/ with every instrument they name, from the
# Discord SFZ GM Bank and VSCO 2 CE beside the instruments' folder (fetched by the release workflow; ffmpeg makes FLAC; ~440 MB, a minute)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(gm_library "${CMAKE_CURRENT_BINARY_DIR}/library")
file(GLOB gm_maps CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/library/*.tsv")
add_custom_command(OUTPUT "${gm_library}/made"
  COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_gm_pack.py" "${gm_library}"
  COMMAND ${CMAKE_COMMAND} -E touch "${gm_library}/made"
  DEPENDS tools/make_gm_pack.py ${gm_maps} docs/kit-keys.tsv COMMENT "Making the GM library" VERBATIM)
add_custom_target(gm_library DEPENDS "${gm_library}/made")
add_dependencies(TommyRompler_VST3 gm_library)
# the copies below run after a link only: a new library or kit table must relink the plug-in, or the bundle keeps the old ones (it did, 2026-12-19)
set_property(TARGET TommyRompler_VST3 APPEND PROPERTY LINK_DEPENDS "${gm_library}/made" "${CMAKE_CURRENT_SOURCE_DIR}/docs/kit-keys.tsv")
add_custom_command(TARGET TommyRompler_VST3 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_FILE_DIR:TommyRompler_VST3>/../Resources/library"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${gm_library}" "$<TARGET_FILE_DIR:TommyRompler_VST3>/../Resources/library"
  COMMAND ${CMAKE_COMMAND} -E rm -f "$<TARGET_FILE_DIR:TommyRompler_VST3>/../Resources/library/made"
  # the kit table for hosts that split a drum part (JJazzLab: kit pieces to a GM-mapped drum plug-in, the rest here); read at run time
  COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/docs/kit-keys.tsv"
    "$<TARGET_FILE_DIR:TommyRompler_VST3>/../Resources/TommyRompler-kit-keys.tsv" VERBATIM)

include(FetchContent)
FetchContent_Declare(Catch2 GIT_REPOSITORY https://github.com/catchorg/Catch2.git GIT_TAG v3.8.1 GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)
add_executable(Tests tests/EngineTests.cpp "${TOMMY_COMMON}/tests/Main.cpp")
target_link_libraries(Tests PRIVATE Plugin Catch2::Catch2)
target_compile_definitions(Tests PRIVATE JucePlugin_Name="TommyRompler" JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1
  TOMMYROMPLER_SHIPPED="${gm_library}")
add_dependencies(Tests gm_library)
add_dependencies(TommyRompler_VST3 rompler) # built with the plug-in
