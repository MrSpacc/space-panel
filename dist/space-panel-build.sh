#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Sourced by install.sh and by its Debian builder.
build_packages=(
    build-essential cmake ninja-build pkg-config libboost-dev libssl-dev
    libtorrent-rasterbar-dev qt6-base-dev qt6-base-private-dev qt6-tools-dev
    qt6-tools-dev-tools qt6-l10n-tools libqt6sql6-sqlite zlib1g-dev ca-certificates
)

build_panel() {
    cmake -S . -B build/space-panel -G Ninja -DCMAKE_BUILD_TYPE=Release -DGUI=OFF -DWEBUI=ON -DPLUGINS=OFF
    cmake --build build/space-panel --target qbt_app --parallel "$1"
}

package_panel() {
    local out=$1 binary=build/space-panel/qbittorrent-nox plugins loader lib
    plugins=$(qtpaths6 --plugin-dir)
    loader=$(LC_ALL=C readelf -l "$binary" | sed -n 's/.*Requesting program interpreter: \([^]]*\)].*/\1/p')
    install -m 755 "$binary" "$out/qbittorrent-nox"
    install -m 755 "$loader" "$out/loader"
    mkdir -p "$out/lib" "$out/plugins/sqldrivers" "$out/plugins/tls"
    cp -L "$plugins/sqldrivers/libqsqlite.so" "$out/plugins/sqldrivers/"
    cp -L "$plugins/tls/libqopensslbackend.so" "$out/plugins/tls/"
    # Qt loads OpenSSL and SQLite dynamically. Include the OpenSSL libraries
    # even if they are absent from the main executable's dependency list.
    local multiarch
    multiarch=$(gcc -print-multiarch)
    cp -L /usr/lib/"$multiarch"/lib{ssl,crypto}.so.3 "$out/lib/"
    LC_ALL=C ldd "$binary" "$out"/plugins/*/*.so | awk '$2 == "=>" && $3 ~ /^\// {print $3}' |
        sort -u | while read -r lib; do cp -L "$lib" "$out/lib/"; done
    printf '[Paths]\nPlugins = plugins\n' > "$out/qt.conf"
}
