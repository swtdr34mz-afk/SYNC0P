cmake_minimum_required (VERSION 3.22)

# Oldest macOS the app runs on. Must be set before project().
set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project (SYNC0P VERSION 1.1.2 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Core: plain C++, no JUCE. Test plans, onset detection, statistics, offsets.
# ---------------------------------------------------------------------------
add_library (sync0p_core STATIC core/Measure.cpp)
target_include_directories (sync0p_core PUBLIC core)
target_compile_features (sync0p_core PUBLIC cxx_std_20)

option (SYNC0P_BUILD_TESTS "Build core tests" ON)
if (SYNC0P_BUILD_TESTS)
    enable_testing()
    add_executable (CoreTests tests/CoreTests.cpp)
    target_link_libraries (CoreTests PRIVATE sync0p_core)
    add_test (NAME CoreTests COMMAND CoreTests)
endif()

option (SYNC0P_BUILD_APP "Build the JUCE application" ON)
if (NOT SYNC0P_BUILD_APP)
    return()
endif()

# ---------------------------------------------------------------------------
# JUCE: use ./JUCE if present, else download the pinned version.
# ---------------------------------------------------------------------------
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory (JUCE)
elseif (DEFINED SWTD_JUCE_PATH)
    add_subdirectory ("${SWTD_JUCE_PATH}" JUCE)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable (JUCE)
endif()

juce_add_gui_app (SYNC0P
    PRODUCT_NAME "SYNC0P"
    COMPANY_NAME "SWTD AUDIO"
    BUNDLE_ID "com.swtdaudio.sync0p"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SYNC0P listens to your audio interface input to hear when each device plays."
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLIST_TO_MERGE "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>The phone remote lets your phone start the measurements over your Wi-Fi.</string></dict></plist>")

target_sources (SYNC0P PRIVATE
    app/Main.cpp
    app/MainComponent.cpp
    app/Engine.cpp
    app/Tester.cpp
    swtd-remote/SwtdRemote.cpp)

target_include_directories (SYNC0P PRIVATE app swtd-core swtd-remote)

target_compile_definitions (SYNC0P PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:SYNC0P,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:SYNC0P,JUCE_VERSION>")

option (SYNC0P_SELFTEST "Test builds only: simulated devices for checks and screenshots" OFF)
if (SYNC0P_SELFTEST)
    target_compile_definitions (SYNC0P PRIVATE SYNC0P_SELFTEST=1)
endif()

target_link_libraries (SYNC0P
    PRIVATE
        sync0p_core
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_utils
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
