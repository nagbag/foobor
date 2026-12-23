cmake_minimum_required(VERSION 3.16)
project(musicplayer VERSION 0.1 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Widgets Sql OpenGL OpenGLWidgets Concurrent Network)
find_package(PkgConfig REQUIRED)

if(APPLE)
    # Official GStreamer.framework installer (gstreamer.freedesktop.org) puts
    # its .pc files here; Homebrew has no macOS 14 bottles for gstreamer.
    set(GST_FRAMEWORK_ROOT /Library/Frameworks/GStreamer.framework/Versions/Current)
    if(EXISTS ${GST_FRAMEWORK_ROOT}/lib/pkgconfig)
        set(ENV{PKG_CONFIG_PATH} "${GST_FRAMEWORK_ROOT}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    endif()
endif()

# Global shortcuts are implemented with X11 key grabs. Not available on macOS
# (and not useful on pure Wayland), so everything X11 is optional.
if(APPLE)
    option(FOOBOR_X11 "Build X11 global-shortcut support" OFF)
else()
    option(FOOBOR_X11 "Build X11 global-shortcut support" ON)
endif()

# IMPORTED_TARGET carries include *and* link directories (needed for Homebrew's
# /opt/homebrew prefix, which is not on the compiler's default search path).
pkg_check_modules(TAGLIB   REQUIRED IMPORTED_TARGET taglib)
pkg_check_modules(GST      REQUIRED IMPORTED_TARGET gstreamer-1.0)
pkg_check_modules(GST_APP  REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
pkg_check_modules(GST_AUD  REQUIRED IMPORTED_TARGET gstreamer-audio-1.0)

add_executable(musicplayer MACOSX_BUNDLE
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
    src/updater.cpp src/updater.h
)

target_include_directories(musicplayer PRIVATE
    src
    colorthief
)

# The code does #include <taglib/fileref.h>, but taglib.pc only exports
# -I<prefix>/include/taglib. On Linux <prefix> is /usr (implicit); on macOS it
# is /opt/homebrew or /usr/local and has to be added by hand.
pkg_get_variable(TAGLIB_INCDIR taglib includedir)
if(TAGLIB_INCDIR)
    target_include_directories(musicplayer PRIVATE ${TAGLIB_INCDIR})
endif()

target_link_libraries(musicplayer PRIVATE
    Qt6::Core
    Qt6::Widgets
    Qt6::Sql
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Concurrent
    Qt6::Network
    PkgConfig::TAGLIB
    PkgConfig::GST
    PkgConfig::GST_APP
    PkgConfig::GST_AUD
)

# Version shown by the updater and compared against GitHub release tags (v<version>).
target_compile_definitions(musicplayer PRIVATE FOOBOR_VERSION="${PROJECT_VERSION}")

if(FOOBOR_X11)
    target_compile_definitions(musicplayer PRIVATE HAVE_X11)
    target_link_libraries(musicplayer PRIVATE X11 xcb)
endif()

if(APPLE)
    # QOpenGLWidget pulls in <OpenGL/gl.h>, which Apple has deprecated.
    target_compile_definitions(musicplayer PRIVATE GL_SILENCE_DEPRECATION)
else()
    target_link_libraries(musicplayer PRIVATE GL)
endif()

if(APPLE)
    # App bundle: Retina rendering needs NSHighResolutionCapable from Info.plist,
    # and the menu bar / Dock use the bundle name.
    set(MACOSX_ICON ${CMAKE_SOURCE_DIR}/src/icons/foobor.icns)
    if(EXISTS ${MACOSX_ICON})
        set_source_files_properties(${MACOSX_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(musicplayer PRIVATE ${MACOSX_ICON})
    endif()
    set_target_properties(musicplayer PROPERTIES
        OUTPUT_NAME                           "Foobor"
        MACOSX_BUNDLE_BUNDLE_NAME             "Foobor"
        MACOSX_BUNDLE_GUI_IDENTIFIER          "io.github.foobor"
        MACOSX_BUNDLE_BUNDLE_VERSION          "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING    "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE               "foobor.icns"
        MACOSX_BUNDLE_INFO_STRING             "Foobor music player"
    )
    # Default Info.plist template already sets NSHighResolutionCapable = True.
endif()
