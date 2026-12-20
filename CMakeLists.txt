cmake_minimum_required(VERSION 3.21)
project(ReelCut VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Multimedia MultimediaWidgets)

# Everything that does not need a window: probing, the cut list, export planning, running ffmpeg.
add_library(reelcore STATIC
    src/Segments.h src/Segments.cpp
    src/MediaInfo.h src/MediaInfo.cpp
    src/ExportPlan.h src/ExportPlan.cpp
    src/Exporter.h src/Exporter.cpp)
target_include_directories(reelcore PUBLIC src)
target_link_libraries(reelcore PUBLIC Qt6::Core)

qt_add_executable(reelcut WIN32
    src/main.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/TimelineWidget.h src/TimelineWidget.cpp
    icons/icons.qrc
    src/reelcut.rc)
target_link_libraries(reelcut PRIVATE reelcore Qt6::Widgets Qt6::Multimedia Qt6::MultimediaWidgets)

# Renders icons/reelcut.svg to the PNGs and .ico in icons/ (run by hand after editing the SVG:
# build\Release\make_icon.exe icons). Only built when Qt Svg is installed.
find_package(Qt6 QUIET COMPONENTS Svg)
if(Qt6Svg_FOUND)
    qt_add_executable(make_icon tools/make_icon.cpp)
    target_link_libraries(make_icon PRIVATE Qt6::Gui Qt6::Svg)
endif()

# Command-line front end to the same export code, used for testing.
qt_add_executable(reelcut_cli src/cli.cpp)
target_link_libraries(reelcut_cli PRIVATE reelcore)

include(GNUInstallDirs)
install(TARGETS reelcut reelcut_cli RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
qt_generate_deploy_app_script(TARGET reelcut OUTPUT_SCRIPT deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
install(SCRIPT ${deploy_script})
