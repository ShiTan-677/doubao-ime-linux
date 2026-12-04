#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install fcitx5-doubao for the current user on Ubuntu 22.04 x86_64.
#
#   ./install.sh              install or update
#   ./install.sh --uninstall  remove the package and runtime, keep learned words
#   ./install.sh --purge      also remove the engine data (user dictionary)
#
# The original Doubao IME installer is downloaded from the official CDN, checked
# against a pinned SHA-256 and unpacked; it is never executed. Wine is unpacked
# from WineHQ packages into the runtime directory instead of being installed.
set -euo pipefail

REPO=$(dirname "$(realpath "$0")")
DATA=${XDG_DATA_HOME:-$HOME/.local/share}/doubao-ime-linux
RUNTIME=$DATA/runtime
CONFIG_DIR=${XDG_CONFIG_HOME:-$HOME/.config}/doubao-ime-linux
APPARMOR_PROFILE=/etc/apparmor.d/fcitx5-doubao-engine-host

# Official installer on the CDN that the site's download API
# (https://shurufa.doubao.com/api/v1/app/download_url?platform=windows) points to.
ENGINE_VERSION=v1.1.1.12
INSTALLER_URL=https://lf-wave.doubaocdn.com/obj/doubao-ime/app/windows/DoubaoIME_Installer_1.1.1.12_release.exe
INSTALLER_SHA256=296e5c334395cf230655d8835542dc7b8c4a1e6eb2a22d22213b5282b1c7b0db
# SHA-256 of `sha256sum` over every file of app/versions/$ENGINE_VERSION, by
# sorted relative path (see engine_files_sha256).
ENGINE_FILES_SHA256=4b913d476f2c1d16de56f1dcb9821cc693c1a86a96f8ee0f10040b08b3b4c8d9
WINE_DEBS=(
    "pool/main/w/wine/wine-stable_11.0.0.0~jammy-1_amd64.deb 2866ffa79a28cbe64128f18a9172f8ba6dd7c2ff0c9491a92a8e6816faff8f1f"
    "pool/main/w/wine/wine-stable-amd64_11.0.0.0~jammy-1_amd64.deb 39d85b8f51728e44b5186a43126498149a885d49008ec31ac41f4548be8773bf"
)
# dl.winehq.org can crawl at a few KB/s from mainland China; the checksums make
# any mirror safe to use. Override with DOUBAO_WINE_MIRROR.
WINE_MIRRORS=(${DOUBAO_WINE_MIRROR:-} https://mirrors.tuna.tsinghua.edu.cn/wine-builds/ubuntu https://dl.winehq.org/wine-builds/ubuntu)
# Inno Setup 6.7 needs innoextract 1.10-dev (pull request #210); Ubuntu ships 1.8.
INNOEXTRACT_REV=376a13e7c41cc5528b6088d0dd16ec1b323a8d37
INNOEXTRACT_URL=https://codeload.github.com/dscho/innoextract/tar.gz/$INNOEXTRACT_REV
INNOEXTRACT_SHA256=d780adf8d9111b61100adbe7f136f2eb94af889e3add0123a51560134516588d

APT_PACKAGES=(
    bubblewrap xvfb curl ca-certificates python3 python3-gi gir1.2-gtk-4.0 gir1.2-adw-1
    cmake g++ pkg-config extra-cmake-modules gcc-mingw-w64-x86-64-posix
    libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev fcitx5-modules-dev
    libboost-iostreams-dev libboost-filesystem-dev libboost-date-time-dev
    libboost-system-dev libboost-program-options-dev liblzma-dev zlib1g-dev libbz2-dev
)

ASSUME_YES=0
ACTIVATE=1
MODE=install
for arg in "$@"; do
    case "$arg" in
    --yes | -y) ASSUME_YES=1 ;;
    --no-activate) ACTIVATE=0 ;;
    --uninstall) MODE=uninstall ;;
    --purge) MODE=purge ;;
    -h | --help) sed -n '3,11p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
die() { printf '\033[31merror:\033[0m %s\n' "$*" >&2; exit 1; }

# Download to $1, verified against SHA-256 $2, trying each remaining URL in turn.
# A source that stays below 50 KB/s for 30 s is abandoned for the next one; the
# last source is used without that limit so a slow but working link still ends.
fetch() {
    local dest=$1 sum=$2 url limit
    shift 2
    if [ -f "$dest" ] && echo "$sum  $dest" | sha256sum -c --status; then
        echo "already downloaded: $(basename "$dest")"
        return
    fi
    while [ $# -gt 0 ]; do
        url=$1
        shift
        limit=(--speed-limit 51200 --speed-time 30)
        [ $# -eq 0 ] && limit=()
        echo "downloading $url"
        rm -f "$dest.partial"
        if curl -fL --retry 2 "${limit[@]}" -o "$dest.partial" "$url" &&
            echo "$sum  $dest.partial" | sha256sum -c --status; then
            mv "$dest.partial" "$dest"
            return
        fi
        echo "failed or too slow, trying the next source" >&2
    done
    rm -f "$dest.partial"
    die "could not download $(basename "$dest")"
}

uninstall() {
    # Learned words cannot be recovered, so --purge asks first and defaults to no.
    if [ "$MODE" = purge ] && [ "$ASSUME_YES" != 1 ] && [ -d "$DATA/engine" ]; then
        echo "--purge also deletes $DATA/engine, including the words the engine has learned."
        echo "This cannot be undone. Use --uninstall instead to keep them."
        read -r -p "Delete the learned words? [y/N] " answer
        [[ "$answer" =~ ^[Yy] ]] || { echo "Nothing was removed."; exit 1; }
    fi
    step "Removing fcitx5-doubao"
    if dpkg -s fcitx5-doubao >/dev/null 2>&1; then
        sudo apt-get remove -y fcitx5-doubao
    fi
    if [ -f "$APPARMOR_PROFILE" ]; then
        sudo apparmor_parser -R "$APPARMOR_PROFILE" 2>/dev/null || true
        sudo rm -f "$APPARMOR_PROFILE"
    fi
    rm -rf "$RUNTIME" "$CONFIG_DIR/engine.env"
    if [ "$MODE" = purge ]; then
        rm -rf "$DATA"
        echo "Removed all data, including the learned user dictionary."
    else
        echo "Kept the engine data (learned words) in $DATA/engine; use --purge to remove it."
    fi
}

check_system() {
    [ "$(uname -m)" = x86_64 ] || die "only x86_64 is supported"
    # shellcheck source=/dev/null
    . /etc/os-release
    if [ "${ID:-}" != ubuntu ] || { [ "${VERSION_ID:-}" != 22.04 ] && [ "${VERSION_ID:-}" != 24.04 ]; }; then
        echo "warning: tested only on Ubuntu 22.04 and 24.04; this is ${PRETTY_NAME:-unknown}." >&2
    fi
    command -v fcitx5 >/dev/null || die "Fcitx5 is not installed (sudo apt install fcitx5 fcitx5-chinese-addons)"
    [ -f "$REPO/fcitx5/CMakeLists.txt" ] || die "run this script from a checkout of the repository"
}

confirm() {
    [ "$ASSUME_YES" = 1 ] && return
    cat <<EOF
This will:
  - install build dependencies with apt (sudo): ${APT_PACKAGES[*]}
  - download Wine 11 (WineHQ) and the official Doubao IME $ENGINE_VERSION installer (about 450 MB),
    verify them and unpack them into $RUNTIME
  - build innoextract and fcitx5-doubao, and install the fcitx5-doubao package (sudo)
  - write $CONFIG_DIR/engine.env
EOF
    read -r -p "Continue? [Y/n] " answer
    [[ -z "$answer" || "$answer" =~ ^[Yy] ]] || exit 1
}

install_packages() {
    step "Installing build dependencies"
    sudo apt-get update -qq
    sudo apt-get install -y --no-install-recommends "${APT_PACKAGES[@]}"
}

install_wine() {
    step "Unpacking Wine 11"
    mkdir -p "$RUNTIME/downloads"
    local entry path sum mirror urls
    for entry in "${WINE_DEBS[@]}"; do
        read -r path sum <<<"$entry"
        urls=()
        for mirror in "${WINE_MIRRORS[@]}"; do urls+=("$mirror/$path"); done
        fetch "$RUNTIME/downloads/$(basename "$path")" "$sum" "${urls[@]}"
    done
    rm -rf "$RUNTIME/wine.new"
    for entry in "${WINE_DEBS[@]}"; do
        read -r path sum <<<"$entry"
        dpkg-deb -x "$RUNTIME/downloads/$(basename "$path")" "$RUNTIME/wine.new"
    done
    [ -x "$RUNTIME/wine.new/opt/wine-stable/bin/wine" ] || die "unexpected Wine package layout"
    rm -rf "$RUNTIME/wine" && mv "$RUNTIME/wine.new" "$RUNTIME/wine"
}

build_innoextract() {
    if [ -x "$RUNTIME/bin/innoextract" ]; then
        return
    fi
    step "Building innoextract 1.10-dev"
    local src=$RUNTIME/build/innoextract
    fetch "$RUNTIME/downloads/innoextract-$INNOEXTRACT_REV.tar.gz" "$INNOEXTRACT_SHA256" "$INNOEXTRACT_URL"
    rm -rf "$src" && mkdir -p "$src"
    tar -xzf "$RUNTIME/downloads/innoextract-$INNOEXTRACT_REV.tar.gz" -C "$src" --strip-components=1
    cmake -S "$src" -B "$src/build" -DCMAKE_BUILD_TYPE=Release -DBUILD_DECRYPTION=OFF -DUSE_LTO=OFF >/dev/null
    cmake --build "$src/build" -j"$(nproc)" >/dev/null
    mkdir -p "$RUNTIME/bin" && cp "$src/build/innoextract" "$RUNTIME/bin/"
    rm -rf "$RUNTIME/build"
}

engine_files_sha256() {
    (cd "$1" && find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -d' ' -f1)
}

unpack_engine() {
    step "Unpacking the original Doubao IME $ENGINE_VERSION"
    local installer=$RUNTIME/downloads/$(basename "$INSTALLER_URL")
    local engine=app/versions/$ENGINE_VERSION
    local log=$RUNTIME/innoextract.log
    fetch "$installer" "$INSTALLER_SHA256" "$INSTALLER_URL"
    rm -rf "$RUNTIME/payload.new"
    # Only the engine's directory is needed. innoextract cannot check files of
    # this installer format itself and warns once per file, so those warnings
    # are dropped and the files are checked against a pinned checksum instead.
    if ! "$RUNTIME/bin/innoextract" -q -I "$engine" -d "$RUNTIME/payload.new" "$installer" >"$log" 2>&1; then
        cat "$log" >&2
        die "could not unpack the installer"
    fi
    grep -v -e 'to calculate output checksum for multi-part file' -e '^ - "' \
        -e '^Done with [0-9]* warnings' "$log" >&2 || true
    [ "$(engine_files_sha256 "$RUNTIME/payload.new/$engine")" = "$ENGINE_FILES_SHA256" ] ||
        die "the unpacked engine files do not match the expected checksum"
    echo "unpacked $(find "$RUNTIME/payload.new/$engine" -type f | wc -l) engine files, checksum verified"
    rm -rf "$RUNTIME/payload" && mv "$RUNTIME/payload.new" "$RUNTIME/payload"
    rm -f "$log"
    # Installers of earlier pinned versions are no longer needed.
    find "$RUNTIME/downloads" -maxdepth 1 -name 'DoubaoIME_Installer_*' ! -name "$(basename "$installer")" -delete
}

build_plugin() {
    step "Building and installing fcitx5-doubao"
    local build=$RUNTIME/build/fcitx5-doubao
    rm -rf "$build"
    cmake -S "$REPO/fcitx5" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr \
        -DDOUBAO_MINGW_CC=x86_64-w64-mingw32-gcc-posix >/dev/null
    cmake --build "$build" -j"$(nproc)" >/dev/null
    (cd "$build" && cpack >/dev/null)
    sudo apt-get install -y --reinstall "$(ls "$build"/fcitx5-doubao_*.deb)"
    rm -rf "$RUNTIME/build"
}

# Ubuntu 24.04 and later let unprivileged programs create user namespaces,
# which bubblewrap needs for the engine's sandbox, only under an AppArmor
# profile that allows it. Allow exactly the engine host, otherwise unconfined.
# Older AppArmor (Ubuntu 22.04) neither restricts this nor parses the profile.
allow_sandbox() {
    [ -f /etc/apparmor.d/abi/4.0 ] && command -v apparmor_parser >/dev/null || return 0
    step "Allowing the engine sandbox under AppArmor"
    sudo tee "$APPARMOR_PROFILE" >/dev/null <<'EOF'
# Written by doubao-ime-linux install.sh: lets the engine host create the user
# namespaces its bubblewrap sandbox needs, and changes nothing else.
abi <abi/4.0>,
include <tunables/global>

profile fcitx5-doubao-engine-host /usr/libexec/fcitx5-doubao/doubao-engine-host flags=(unconfined) {
  userns,

  include if exists <local/fcitx5-doubao-engine-host>
}
EOF
    sudo apparmor_parser -r "$APPARMOR_PROFILE"
}

write_config() {
    step "Writing $CONFIG_DIR/engine.env"
    mkdir -p "$CONFIG_DIR"
    if [ -f "$CONFIG_DIR/engine.env" ]; then
        cp "$CONFIG_DIR/engine.env" "$CONFIG_DIR/engine.env.bak"
        echo "previous file saved as engine.env.bak"
    fi
    cat >"$CONFIG_DIR/engine.env" <<EOF
# Written by install.sh; read by /usr/libexec/fcitx5-doubao/doubao-engine-host.
DOUBAO_WINE_TOOLS=$RUNTIME/wine
DOUBAO_PAYLOAD=$RUNTIME/payload
DOUBAO_ENGINE_VERSION=$ENGINE_VERSION
EOF
}

activate() {
    step "Enabling 豆包拼音 in Fcitx5"
    if [ "$ACTIVATE" = 0 ] || ! pgrep -x fcitx5 >/dev/null; then
        echo "Restart Fcitx5 (fcitx5 -r -d) and add 豆包拼音 in fcitx5-configtool."
        return
    fi
    fcitx5 -r -d >/dev/null 2>&1
    sleep 3
    # Append doubao to the current group, keeping whatever is already there.
    python3 - <<'EOF' || echo "Could not update the input method list; add 豆包拼音 in fcitx5-configtool."
from gi.repository import Gio, GLib
bus = Gio.bus_get_sync(Gio.BusType.SESSION)
def call(method, args=None, reply="()"):
    return bus.call_sync("org.fcitx.Fcitx5", "/controller", "org.fcitx.Fcitx.Controller1", method,
                         args, GLib.VariantType(reply), Gio.DBusCallFlags.NONE, 5000, None).unpack()
group = call("CurrentInputMethodGroup", reply="(s)")[0]
layout, items = call("InputMethodGroupInfo", GLib.Variant("(s)", (group,)), "(sa(ss))")
if all(name != "doubao" for name, _ in items):
    items.append(("doubao", ""))
    call("SetInputMethodGroupInfo", GLib.Variant("(ssa(ss))", (group, layout, items)))
print("豆包拼音 is in the input method list; switch to it with Ctrl+Space.")
EOF
}

check_framework() {
    if [ "${XMODIFIERS:-}" != "@im=fcitx" ] && ! grep -qs "run_im fcitx5" "$HOME/.xinputrc"; then
        cat <<EOF

Note: the desktop does not seem to use Fcitx5 yet. Select it with
  im-config -n fcitx5
then log out and back in. On GNOME Wayland also see docs/engine.md (桌面环境).
EOF
    fi
}

case "$MODE" in
uninstall | purge) uninstall; exit 0 ;;
esac

check_system
confirm
install_packages
install_wine
build_innoextract
unpack_engine
build_plugin
allow_sandbox
write_config
activate
check_framework
step "Done. The engine starts in the background the first time 豆包拼音 is used (about 15 s on first run)."
