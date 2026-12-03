cmake_minimum_required(VERSION 3.24)

# Read single-source VERSION file and strictly validate major.minor.patch
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DROIDLENS_VERSION_RAW)
string(STRIP "${DROIDLENS_VERSION_RAW}" DROIDLENS_VERSION)
if(NOT DROIDLENS_VERSION MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)\\.(0|[1-9][0-9]*)$")
    message(FATAL_ERROR "Invalid VERSION '${DROIDLENS_VERSION}'. Expected strict semver major.minor.patch.")
endif()

project(DroidLens VERSION ${DROIDLENS_VERSION} LANGUAGES CXX OBJCXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_OBJCXX_STANDARD 20)
set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
set(CMAKE_OBJCXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment version")
    list(APPEND CMAKE_PREFIX_PATH
        "/opt/homebrew/opt/qtbase"
        "/opt/homebrew/opt/qt@6"
        "/opt/homebrew/opt/qt"
        "/usr/local/opt/qtbase"
        "/usr/local/opt/qt@6"
        "/usr/local/opt/qt"
    )
endif()

set(DROIDLENS_UPDATE_FEED_URL "" CACHE STRING "Optional HTTPS update feed URL baked into BuildConfig.h")
if(NOT "${DROIDLENS_UPDATE_FEED_URL}" STREQUAL "")
    if(NOT DROIDLENS_UPDATE_FEED_URL MATCHES "^https://[A-Za-z0-9._~:/?&=%+-]+$")
        message(FATAL_ERROR "DROIDLENS_UPDATE_FEED_URL must be a valid https:// URL without spaces or fragments.")
    endif()
endif()

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/core")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/BuildConfig.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/core/BuildConfig.h"
    @ONLY
)

# Deliberately exclude OpenGL / OpenGLWidgets to avoid AppleMetalOpenGLRenderer ~430MB bloat
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavutil)

set(DROIDLENS_WARNING_FLAGS -Wall -Wextra -Wpedantic -Wno-deprecated-declarations)

# ==============================================================================
# Target 1: droidlens_core (UI-free static library)
# ==============================================================================
set(DROIDLENS_CORE_SOURCES
    # Core
    src/core/PlatformTypes.h
    src/core/DeviceInfo.h
    src/core/AppConfig.h
    src/core/AppConfig.cpp
    src/core/CoordinateMapper.h
    src/core/CoordinateMapper.cpp
    src/core/EnvironmentChecker.h
    src/core/EnvironmentChecker.cpp

    # Android ADB
    src/adb/AdbClient.h
    src/adb/AdbClient.cpp
    src/adb/AdbCommandRunner.h
    src/adb/AdbCommandRunner.cpp
    src/adb/AdbManager.h
    src/adb/AdbManager.cpp
    src/adb/LogcatStreamer.h
    src/adb/LogcatStreamer.cpp

    # Android scrcpy & VideoToolbox
    src/scrcpy/FrameBuffer.h
    src/scrcpy/ScrcpyProtocol.h
    src/scrcpy/ScrcpyProtocol.cpp
    src/scrcpy/VideoDecoder.h
    src/scrcpy/VideoDecoder.cpp
    src/scrcpy/ScrcpySession.h
    src/scrcpy/ScrcpySession.cpp

    # Unified Inspector & Android Parsers
    src/inspector/UiNode.h
    src/inspector/ViewTreeArena.h
    src/inspector/ViewTreeArena.cpp
    src/inspector/UiAutomatorParser.h
    src/inspector/UiAutomatorParser.cpp
    src/inspector/CodeLocatorParser.h
    src/inspector/CodeLocatorParser.cpp
    src/inspector/DumpsysViewParser.h
    src/inspector/DumpsysViewParser.cpp
    src/inspector/ActivityStackParser.h
    src/inspector/ActivityStackParser.cpp
    src/inspector/InspectorCoordinator.h
    src/inspector/InspectorCoordinator.cpp

    # HarmonyOS NEXT (HDC)
    src/hdc/HdcCommandRunner.h
    src/hdc/HdcCommandRunner.cpp
    src/hdc/HdcManager.h
    src/hdc/HdcManager.cpp
    src/hdc/HilogStreamer.h
    src/hdc/HilogStreamer.cpp
    src/hdc/HarmonyUitestParser.h
    src/hdc/HarmonyUitestParser.cpp
    src/hdc/HarmonyStackParser.h
    src/hdc/HarmonyStackParser.cpp
    src/hdc/HarmonyInspector.h
    src/hdc/HarmonyInspector.cpp
    src/hdc/HdcMirrorSession.h
    src/hdc/HdcMirrorSession.cpp

    # iOS Physical Device & Simulator
    src/ios/UsbmuxClient.h
    src/ios/UsbmuxClient.mm
    src/ios/IosDeviceManager.h
    src/ios/IosDeviceManager.cpp
    src/ios/IosSimulatorBridge.h
    src/ios/IosSimulatorBridge.mm
    src/ios/IosMirrorSession.h
    src/ios/IosMirrorSession.mm
    src/ios/IosTouchController.h
    src/ios/IosTouchController.cpp
    src/ios/IosSyslogStreamer.h
    src/ios/IosSyslogStreamer.cpp
    src/ios/LookinProtocol.h
    src/ios/LookinProtocol.mm
    src/ios/IosInspector.h
    src/ios/IosInspector.cpp
)

set_source_files_properties(
    src/ios/UsbmuxClient.mm
    src/ios/IosSimulatorBridge.mm
    src/ios/IosMirrorSession.mm
    src/ios/LookinProtocol.mm
    PROPERTIES COMPILE_FLAGS "-fobjc-arc"
)

add_library(droidlens_core STATIC ${DROIDLENS_CORE_SOURCES})
target_include_directories(droidlens_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_link_libraries(droidlens_core
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        PkgConfig::FFMPEG
        z
)
if(APPLE)
    target_link_libraries(droidlens_core
        PUBLIC
            "-framework Accelerate"
            "-framework Foundation"
            "-framework AVFoundation"
            "-framework CoreMedia"
            "-framework CoreMediaIO"
            "-framework CoreVideo"
            "-framework IOSurface"
    )
endif()
target_compile_options(droidlens_core PRIVATE ${DROIDLENS_WARNING_FLAGS})

# ==============================================================================
# Target 2: droidlens_update (UI-free standalone update static library)
# ==============================================================================
add_library(droidlens_update STATIC
    src/update/UpdateService.h
    src/update/UpdateService.cpp
)
target_include_directories(droidlens_update
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
target_link_libraries(droidlens_update
    PUBLIC
        Qt6::Core
        Qt6::Network
)
target_compile_options(droidlens_update PRIVATE ${DROIDLENS_WARNING_FLAGS})

# ==============================================================================
# Target 3: DroidLens.app (macOS Bundle GUI)
# ==============================================================================
set(DROIDLENS_UI_SOURCES
    src/main.cpp
    src/ui/ActionFeedback.h
    src/ui/ActionFeedback.cpp
    src/ui/IconFactory.h
    src/ui/IconFactory.cpp
    src/ui/MacWindowChrome.h
    src/ui/MacWindowChrome.mm
    src/ui/ThemeManager.h
    src/ui/ThemeManager.cpp
    src/ui/DeviceSidebar.h
    src/ui/DeviceSidebar.cpp
    src/ui/BoxModelWidget.h
    src/ui/BoxModelWidget.cpp
    src/ui/ScreenCanvasWidget.h
    src/ui/ScreenCanvasWidget.cpp
    src/ui/ViewTreeModel.h
    src/ui/ViewTreeModel.cpp
    src/ui/ViewTreePanel.h
    src/ui/ViewTreePanel.cpp
    src/ui/RuntimeEditPanel.h
    src/ui/RuntimeEditPanel.cpp
    src/ui/PropertyPanel.h
    src/ui/PropertyPanel.cpp
    src/ui/ViewContextMenu.h
    src/ui/ViewContextMenu.cpp
    src/ui/LogcatPanel.h
    src/ui/LogcatPanel.cpp
    src/ui/PageStackPanel.h
    src/ui/PageStackPanel.cpp
    src/ui/QuickToolsDrawer.h
    src/ui/QuickToolsDrawer.cpp
    src/ui/EnvironmentCheckDialog.h
    src/ui/EnvironmentCheckDialog.cpp
    src/ui/UpdateDialog.h
    src/ui/UpdateDialog.cpp
    src/ui/UpdateController.h
    src/ui/UpdateController.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
)

set_source_files_properties(
    src/ui/MacWindowChrome.mm
    PROPERTIES COMPILE_FLAGS "-fobjc-arc"
)

add_executable(DroidLens MACOSX_BUNDLE ${DROIDLENS_UI_SOURCES})
target_link_libraries(DroidLens
    PRIVATE
        droidlens_core
        droidlens_update
        Qt6::Widgets
        "-framework Cocoa"
)
target_compile_options(DroidLens PRIVATE ${DROIDLENS_WARNING_FLAGS})
set_target_properties(DroidLens PROPERTIES
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.droidlens.mac"
    MACOSX_BUNDLE_BUNDLE_NAME "DroidLens"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
)

enable_testing()

# ==============================================================================
# Target 4: test_droidlens_core (24 Qt Test unit & protocol checks)
# ==============================================================================
add_executable(test_droidlens_core
    tests/test_core_and_inspector.cpp
)
target_link_libraries(test_droidlens_core
    PRIVATE
        droidlens_core
        Qt6::Test
)
target_compile_options(test_droidlens_core PRIVATE ${DROIDLENS_WARNING_FLAGS})
add_test(NAME CoreAndInspectorTests COMMAND test_droidlens_core)
