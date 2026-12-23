# The play test host (Main.cpp), on its own: it tests finished plugins, so nothing of a plugin's build is in it.
# scripts/test-plugin.sh builds it in Builds/play-test.
cmake_minimum_required(VERSION 3.25)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "The oldest macOS supported")
project(PlayTest VERSION 1.0.0 LANGUAGES C CXX)

add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../JUCE" JUCE)

juce_add_console_app(PlayTest PRODUCT_NAME "PlayTest" PLUGINHOST_AU TRUE)
target_sources(PlayTest PRIVATE Main.cpp)
target_compile_features(PlayTest PRIVATE cxx_std_20)
target_compile_definitions(PlayTest PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(PlayTest PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
