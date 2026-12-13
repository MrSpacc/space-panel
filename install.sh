#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

case "${1:-}" in
    ""|--with-deps) ;;
    *) echo "Usage: bash install.sh [--with-deps]" >&2; exit 2 ;;
esac
if (( EUID == 0 )); then
    echo "Run the installer as a regular user. Only system packages need sudo." >&2
    exit 1
fi

if [[ ${1:-} == --with-deps ]]; then
    . /etc/os-release
    case "$ID" in
        arch)
            sudo pacman -S --needed gcc cmake ninja pkgconf boost libtorrent-rasterbar openssl qt6-base qt6-tools zlib
            ;;
        debian)
            if [[ ${VERSION_ID:-} != 13 ]]; then
                echo "For other Debian releases install the dependencies manually and run bash install.sh." >&2
                exit 1
            fi
            sudo apt-get update
            sudo apt-get install build-essential cmake ninja-build pkg-config libboost-dev libssl-dev \
                libtorrent-rasterbar-dev qt6-base-dev qt6-tools-dev qt6-tools-dev-tools qt6-l10n-tools \
                libqt6sql6-sqlite zlib1g-dev
            ;;
        *)
            echo "Install the dependencies listed in INSTALL and run bash install.sh." >&2
            exit 1
            ;;
    esac
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
jobs=${JOBS:-2}
[[ $jobs =~ ^[1-9][0-9]*$ ]] || { echo "JOBS must be a positive integer" >&2; exit 2; }
build=build/space-panel
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DGUI=OFF -DWEBUI=ON -DPLUGINS=OFF
cmake --build "$build" --target qbt_app --parallel "$jobs"
"$build/qbittorrent-nox" --version

umask 077
app="$HOME/.local/opt/space-panel"
profile="$HOME/.local/share/space-panel"
config="$profile/qBittorrent/config/qBittorrent.conf"
mkdir -p "$app" "$(dirname "$config")"
if [[ ! -e $config ]]; then
    (set -C; printf '[WebUI]\nAddress=127.0.0.1\nPort=8081\nLocalHostAuth=true\n' > "$config")
fi

tmp=$(mktemp -d "$app/.install.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
install -m 755 "$build/qbittorrent-nox" "$tmp/qbittorrent-nox"
cat > "$tmp/space-panel" <<'LAUNCHER'
#!/usr/bin/env bash
set -eu
umask 077
exec "$HOME/.local/opt/space-panel/qbittorrent-nox" --profile="$HOME/.local/share/space-panel" "$@"
LAUNCHER
chmod 755 "$tmp/space-panel"
mv -fT "$tmp/qbittorrent-nox" "$app/qbittorrent-nox"
mv -fT "$tmp/space-panel" "$app/space-panel"
printf 'Installed. Run "%s/space-panel"\n' "$app"
