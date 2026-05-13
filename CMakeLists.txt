cmake_minimum_required(VERSION 3.16)
project(musicplayer VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Widgets Sql Multimedia OpenGLWidgets OpenGL)
find_package(PkgConfig REQUIRED)
pkg_check_modules(TAGLIB REQUIRED taglib)

add_executable(musicplayer
    src/main.cpp
    src/mainwindow.cpp
    src/mainwindow.h
    src/database.cpp
    src/database.h
    src/scanner.cpp
    src/scanner.h
    src/artwidget.cpp
    src/artwidget.h
    src/palettegenerator.cpp
    src/palettegenerator.h
    src/colorthief.cpp
    src/cmap.hpp src/constants.hpp
    src/VBox.hpp
    src/FastColorThief.cpp
    src/FastColorThief.h
    src/balatrowidget.cpp
    src/balatrowidget.cpp   # added directly here
)

target_include_directories(musicplayer PRIVATE
    src
    colorthief
    ${TAGLIB_INCLUDE_DIRS}
)

target_link_libraries(musicplayer PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Sql
    Qt6::Multimedia
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    ${TAGLIB_LIBRARIES}
)

