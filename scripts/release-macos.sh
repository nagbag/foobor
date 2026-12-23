#!/bin/bash
# Build, package and publish a macOS release.
#   scripts/release-macos.sh            build + package only (dist/)
#   scripts/release-macos.sh --publish  ...and create/update the GitHub release vX.Y
# The version comes from  project(musicplayer VERSION X.Y ...)  in CMakeLists.txt.
set -euo pipefail
cd "$(dirname "$0")/.."

QT="${QT_DIR:-$HOME/Qt/6.8.3/macos}"
VERSION="$(sed -n 's/^project(musicplayer VERSION \([0-9][0-9.]*\).*/\1/p' CMakeLists.txt)"
[ -n "$VERSION" ] || { echo "Cannot read version from CMakeLists.txt"; exit 1; }
TAG="v$VERSION"
echo "== Foobor $VERSION =="

export PKG_CONFIG_PATH="$(brew --prefix taglib)/lib/pkgconfig:${PKG_CONFIG_PATH:-}"
cmake -S . -B build-mac -DCMAKE_PREFIX_PATH="$QT" -DCMAKE_BUILD_TYPE=Release
cmake --build build-mac -j"$(sysctl -n hw.ncpu)"

rm -rf dist dmg-stage && mkdir dist
cp -R build-mac/Foobor.app dist/
"$QT/bin/macdeployqt" dist/Foobor.app -libpath="$(brew --prefix taglib)/lib" >/dev/null 2>&1 || true
rm -rf dist/Foobor.app/Contents/PlugIns/sqldrivers/libqsql{odbc,psql,mimer}.dylib
codesign --force --deep -s - dist/Foobor.app

ZIP="dist/Foobor-$VERSION-macOS.zip"      # name must end in -macOS.zip: the in-app updater looks for it
DMG="dist/Foobor-$VERSION-macOS.dmg"
ditto -c -k --sequesterRsrc --keepParent dist/Foobor.app "$ZIP"
mkdir dmg-stage && cp -R dist/Foobor.app dmg-stage/ && ln -s /Applications dmg-stage/Applications
hdiutil create -volname "Foobor $VERSION" -srcfolder dmg-stage -ov -format UDZO "$DMG" >/dev/null
rm -rf dmg-stage
echo "Built: $ZIP  $DMG"

if [ "${1:-}" = "--publish" ]; then
    if gh release view "$TAG" >/dev/null 2>&1; then
        gh release upload "$TAG" "$ZIP" "$DMG" --clobber
    else
        gh release create "$TAG" "$ZIP" "$DMG" --target "$(git rev-parse --abbrev-ref HEAD)" \
            --title "Foobor $VERSION" --generate-notes \
            --notes "Needs the GStreamer runtime (https://gstreamer.freedesktop.org/download/). First launch: right-click > Open."
    fi
    echo "Published $TAG"
fi
