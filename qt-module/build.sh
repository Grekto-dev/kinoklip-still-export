#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds libkkstillexport.so without root. The Qt headers are those of the distribution (Qt 6.4),
# older than the Flatpak runtime's on purpose: Qt loads a plugin built with an older 6.x, so the
# module keeps loading when the runtime moves on within Qt 6.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
work=$here/../build
qt=$work/qt
if [ ! -x "$qt/usr/lib/qt6/libexec/moc" ]; then
    mkdir -p "$work/debs" "$qt"
    (cd "$work/debs" && apt-get download qt6-base-dev qt6-base-dev-tools libqt6core6t64 \
        libqt6gui6t64 libqt6widgets6t64 libgl-dev)
    for deb in "$work"/debs/*.deb; do dpkg -x "$deb" "$qt"; done
fi
inc=$qt/usr/include/x86_64-linux-gnu/qt6
lib=$qt/usr/lib/x86_64-linux-gnu
flags="-I$inc -I$inc/QtCore -I$inc/QtGui -I$inc/QtWidgets"
"$qt/usr/lib/qt6/libexec/moc" $flags "$here/stillexport.cpp" -o "$work/stillexport.moc"
g++ -std=c++20 -O2 -fPIC -shared -fvisibility=hidden -Wall -Wextra -DQT_NO_DEBUG \
    $flags -I"$work" "$here/stillexport.cpp" -o "$work/libkkstillexport.so" \
    -Wl,--no-undefined -Wl,--allow-shlib-undefined \
    "$lib/libQt6Widgets.so.6" "$lib/libQt6Gui.so.6" "$lib/libQt6Core.so.6"
strip "$work/libkkstillexport.so"
echo "$work/libkkstillexport.so"
