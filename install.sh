#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
set -euo pipefail

case "${1:-}" in
    ""|--with-deps|--portable) ;;
    *) echo "Usage: bash install.sh [--with-deps | --portable]" >&2; exit 2 ;;
esac
if (( EUID == 0 )); then
    echo "Run the installer as a regular user. Only system packages need sudo." >&2
    exit 1
fi

cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
jobs=${JOBS:-2}
[[ $jobs =~ ^[1-9][0-9]*$ ]] || { echo "JOBS must be a positive integer" >&2; exit 2; }
# Both the host and the temporary builder use the same build options.
source ./dist/space-panel-build.sh

apt_supports() {
    local version
    version=$(LC_ALL=C apt-cache policy "$1" | awk '/Candidate:/ {print $2}')
    [[ -n $version && $version != '(none)' ]] && dpkg --compare-versions "${version#*:}" ge "$2"
}

mode=native
if [[ -n ${1:-} ]]; then
    if [[ ! -r /etc/debian_version ]] || ! command -v apt-get >/dev/null; then
        echo "Automatic dependencies require Debian or a Debian-based distribution with APT." >&2
        exit 1
    fi
    sudo apt-get update
    if [[ $1 == --with-deps ]] && apt_supports qt6-base-dev 6.6.0 &&
        apt_supports libtorrent-rasterbar-dev 2.0.10 && apt_supports libboost-dev 1.76 &&
        apt_supports g++ 13 && apt_supports qt6-base-private-dev 6.6.0; then
        sudo apt-get install --no-install-recommends "${build_packages[@]}"
    else
        mode=portable
        echo "Using a temporary Debian 13 builder with rootless Podman."
        sudo apt-get install podman uidmap slirp4netns fuse-overlayfs ca-certificates
    fi
fi

app="$HOME/.local/opt/space-panel"
profile="$HOME/.local/share/space-panel"
config="$profile/qBittorrent/config/qBittorrent.conf"
mkdir -p "$app"
tmp=$(mktemp -d "$app/.install.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/runtime"
if [[ $mode == native ]]; then
    build_panel "$jobs"
    install -m 755 build/space-panel/qbittorrent-nox "$tmp/runtime/qbittorrent-nox"
else
    # No host profile, SSH keys, Git metadata or writable checkout inside the builder.
    mkdir "$tmp/source"
    git ls-files -z -- CMakeLists.txt cmake dist src COPYING AUTHORS | \
        tar --null -T - -cf - | tar -xf - -C "$tmp/source"
    podman run --rm --pull=always --network=slirp4netns \
        -v "$tmp/source:/input:ro" -v "$tmp/runtime:/output:rw" \
        docker.io/library/debian:13-slim bash -ec '
            export DEBIAN_FRONTEND=noninteractive
            mkdir /src
            cp -a /input/. /src/
            cd /src
            source dist/space-panel-build.sh
            apt-get update
            apt-get install -y --no-install-recommends "${build_packages[@]}"
            build_panel "$1"
            package_panel /output
        ' builder "$jobs"
fi

umask 077
mkdir -p "$(dirname "$config")"
if [[ ! -e $config ]]; then
    (set -C; printf '[WebUI]\nAddress=127.0.0.1\nPort=8081\nLocalHostAuth=true\n' > "$config")
fi

cat > "$tmp/runtime/space-panel" <<'LAUNCHER'
#!/usr/bin/env bash
set -eu
umask 077
base=$(dirname -- "$(readlink -f -- "$0")")
args=("--profile=$HOME/.local/share/space-panel" "$@")
if [[ -x "$base/loader" ]]; then
    export QT_PLUGIN_PATH="$base/plugins"
    exec "$base/loader" --library-path "$base/lib" "$base/qbittorrent-nox" "${args[@]}"
fi
exec "$base/qbittorrent-nox" "${args[@]}"
LAUNCHER
chmod 755 "$tmp/runtime/space-panel"
"$tmp/runtime/space-panel" --version
# Switch the launcher atomically. Keep the previous runtime for an active session.
release="runtime-${tmp##*.}"
mv -T "$tmp/runtime" "$app/$release"
ln -s "$release/space-panel" "$tmp/space-panel"
mv -fT "$tmp/space-panel" "$app/space-panel"
printf 'Installed. Run "%s/space-panel"\n' "$app"
