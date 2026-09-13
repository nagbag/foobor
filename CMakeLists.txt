cmake_minimum_required(VERSION 3.16)
project(musicplayer VERSION 0.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt5 REQUIRED COMPONENTS Core Widgets Sql OpenGL Concurrent Network)
find_package(PkgConfig REQUIRED)
find_package(Qt5 COMPONENTS X11Extras REQUIRED)
pkg_check_modules(TAGLIB   REQUIRED taglib)
pkg_check_modules(GST      REQUIRED gstreamer-1.0)
pkg_check_modules(GST_APP  REQUIRED gstreamer-app-1.0)
pkg_check_modules(GST_AUD  REQUIRED gstreamer-audio-1.0)

add_executable(musicplayer
    src/main.cpp
    src/mainwindow.cpp      src/mainwindow.h
    src/database.cpp        src/database.h
    src/scanner.cpp         src/scanner.h
    src/artwidget.cpp       src/artwidget.h
    src/palettegenerator.cpp src/palettegenerator.h
    src/colorthief.cpp
    src/cmap.hpp src/constants.hpp src/VBox.hpp
    src/FastColorThief.cpp  src/FastColorThief.h
    src/balatrowidget.cpp   src/balatrowidget.h
    src/spectrumwidget.cpp  src/spectrumwidget.h
    src/spectrumanalyzer.cpp src/spectrumanalyzer.h
    src/GStPlayer.cpp       src/GStPlayer.h
    src/doubleClick.h src/doubleClick.cpp
    src/settingsWindow.cpp src/settingsWindow.h
    src/playlistWidget.cpp src/playlistWidget.h
    src/tagLoader.cpp src/tagLoader.h
    src/titleformat.h src/titleformat.cpp
    src/coverloader.h
    src/lyricswidget.h src/lyricswidget.cpp src/lyricsloader.h src/lyricsloader.cpp
    src/browserwidget.h  src/browserwidget.cpp
    src/browserwidget.cpp src/browserwidget.h
    src/artistinfowidget.cpp src/artistinfowidget.h
    src/globalshortcutmanager.h src/globalshortcutmanager.cpp
    src/albumlistmodel.cpp src/albumlistmodel.h
    src/albumtiledelegate.cpp src/albumtiledelegate.h
    src/albumgridview.cpp src/albumgridview.h
    src/icons.qrc
    src/tagEditorDialog.cpp src/tagEditorDialog.h
    src/tagValueEditDialog.cpp src/tagValueEditDialog.h
    src/lastfmscrobbler.cpp src/lastfmscrobbler.h
    src/lastfmscrobbler.cpp src/lastfmscrobbler.h
)

target_include_directories(musicplayer PRIVATE
    src
    colorthief
    ${TAGLIB_INCLUDE_DIRS}
    ${GST_INCLUDE_DIRS}
    ${GST_APP_INCLUDE_DIRS}
    ${GST_AUD_INCLUDE_DIRS}
)

target_link_libraries(musicplayer PRIVATE
    Qt5::Core
    Qt5::Widgets
    Qt5::Sql
    Qt5::OpenGL
    Qt5::Concurrent
    Qt5::X11Extras
    Qt5::Network
    ${TAGLIB_LIBRARIES}
    ${GST_LIBRARIES}
    ${GST_APP_LIBRARIES}
    ${GST_AUD_LIBRARIES}
    GL
    X11
    xcb
)
