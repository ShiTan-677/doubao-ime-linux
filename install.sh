#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install fcitx5-doubao for the current user on Ubuntu 22.04 x86_64.
#
#   ./install.sh                           install or update (with 语音输入)
#   ./install.sh --no-voice                install or update without 语音输入
#   ./install.sh --check                   only check GitHub for a newer release
#   ./install.sh --uninstall               remove the package and runtime, keep learned words
#   ./install.sh --purge                   also remove the engine data (user dictionary)
#   ./install.sh --desktop-setup           only point the desktop at Fcitx5
#   ./install.sh --desktop-setup --revert  undo those desktop changes
#
# The original Doubao IME installer is downloaded from the official CDN, checked
# against a pinned SHA-256 and unpacked; it is never executed. Wine is unpacked
# from WineHQ packages into the runtime directory instead of being installed.
set -euo pipefail

REPO=$(dirname "$(realpath "$0")")
DATA=${XDG_DATA_HOME:-$HOME/.local/share}/doubao-ime-linux
RUNTIME=$DATA/runtime
CONFIG_HOME=${XDG_CONFIG_HOME:-$HOME/.config}
CONFIG_DIR=$CONFIG_HOME/doubao-ime-linux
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

# fcitx5-vinput: the latest release (v2.4.2) predates the fix that makes digit
# selection work on Fcitx5 older than 5.0.20, and Ubuntu 22.04 ships 5.0.14. The
# Lite build (cloud ASR only, no local models) is therefore compiled from this
# commit of upstream main and packaged with the upstream debian-lite files.
VINPUT_REV=66a4ac2f631889a1700b5af03e42a71be6852fbe
VINPUT_URL=https://codeload.github.com/fcitx5-vinput/fcitx5-vinput/tar.gz/$VINPUT_REV
VINPUT_SHA256=0de434e212ddae191b4abbf7adcf812b792dee882559ffbe1d3d3575975dbda8
# Bump when the build options or packaging patches in install_voice change, so a
# cached package built with different options is never reused.
VOICE_BUILD=1
VOICE_PACKAGES=(
    build-essential ninja-build dpkg-dev debhelper fakeroot gettext
    libcurl4-openssl-dev libarchive-dev libpulse-dev libsystemd-dev
)

APT_PACKAGES=(
    bubblewrap xvfb curl ca-certificates python3 python3-gi gir1.2-gtk-4.0 gir1.2-adw-1
    cmake g++ pkg-config extra-cmake-modules gcc-mingw-w64-x86-64-posix
    libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev fcitx5-modules-dev
    libboost-iostreams-dev libboost-filesystem-dev libboost-date-time-dev
    libboost-system-dev libboost-program-options-dev liblzma-dev zlib1g-dev libbz2-dev
)

ASSUME_YES=0
ACTIVATE=1
DESKTOP_REVERT=0
VOICE=
MODE=install
for arg in "$@"; do
    case "$arg" in
    --yes | -y) ASSUME_YES=1 ;;
    --no-activate) ACTIVATE=0 ;;
    --with-voice) VOICE=1 ;;
    --no-voice) VOICE=0 ;;
    --uninstall) MODE=uninstall ;;
    --purge) MODE=purge ;;
    --desktop-setup) MODE=desktop ;;
    --check) MODE=check ;;
    --revert) DESKTOP_REVERT=1 ;;
    -h | --help) sed -n '3,14p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

voice_installed() {
    dpkg -s fcitx5-vinput >/dev/null 2>&1 || dpkg -s fcitx5-vinput-lite >/dev/null 2>&1
}

# Voice input is the reason most people want this IME, so it is installed unless
# the user opts out; building it from source is slow but never fatal.
if [ -z "$VOICE" ] && [ "$MODE" = install ]; then
    if voice_installed || [ "$ASSUME_YES" = 1 ] || [ ! -t 0 ]; then
        VOICE=1
    else
        answer=
        read -r -p "Also install 语音输入 and AI 整理 (recommended, a few hundred MB and 3-5 minutes more)? [Y/n] " answer || true
        if [[ -z "$answer" || "$answer" =~ ^[Yy] ]]; then VOICE=1; else VOICE=0; fi
    fi
fi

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
    restore_desktop
    if dpkg -s fcitx5-doubao >/dev/null 2>&1; then
        sudo apt-get remove -y fcitx5-doubao
    fi
    if [ -f "$APPARMOR_PROFILE" ]; then
        sudo apparmor_parser -R "$APPARMOR_PROFILE" 2>/dev/null || true
        sudo rm -f "$APPARMOR_PROFILE"
    fi
    rm -rf "$RUNTIME" "$CONFIG_DIR/engine.env"
    if dpkg -s fcitx5-vinput >/dev/null 2>&1 || dpkg -s fcitx5-vinput-lite >/dev/null 2>&1; then
        echo "语音输入 (fcitx5-vinput) stays installed: it works on its own."
        echo "Remove it with: sudo apt-get remove fcitx5-vinput-lite"
    fi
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

missing_packages() {
    local pkg status
    for pkg in "${APT_PACKAGES[@]}"; do
        status=$(dpkg-query -W -f='${Status}' "$pkg" 2>/dev/null || true)
        [ "$status" = "install ok installed" ] || printf '%s\n' "$pkg"
    done
}

wine_marker_sha256() {
    printf '%s\n' "${WINE_DEBS[@]}" | sha256sum | cut -d' ' -f1
}

wine_ready() {
    [ -x "$RUNTIME/wine/opt/wine-stable/bin/wine" ] &&
        [ "$(cat "$RUNTIME/wine/.doubao-wine-packages" 2>/dev/null)" = "$(wine_marker_sha256)" ]
}

engine_files_sha256() {
    (cd "$1" && find . -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum | sha256sum | cut -d' ' -f1)
}

ENGINE_READY_CACHE=
engine_ready() {
    if [ -z "$ENGINE_READY_CACHE" ]; then
        local engine=app/versions/$ENGINE_VERSION
        if [ -d "$RUNTIME/payload/$engine" ] &&
            [ "$(engine_files_sha256 "$RUNTIME/payload/$engine")" = "$ENGINE_FILES_SHA256" ]; then
            ENGINE_READY_CACHE=1
        else
            ENGINE_READY_CACHE=0
        fi
    fi
    [ "$ENGINE_READY_CACHE" = 1 ]
}

confirm() {
    [ "$ASSUME_YES" = 1 ] && return
    local missing=() reused=()
    mapfile -t missing < <(missing_packages)
    echo "This will:"
    if [ ${#missing[@]} -gt 0 ]; then
        echo "  - install missing build dependencies with apt (sudo): ${missing[*]}"
    else
        reused+=("build dependencies")
    fi
    if ! wine_ready && ! engine_ready; then
        echo "  - download Wine 11 (WineHQ) and the official Doubao IME $ENGINE_VERSION installer (about 450 MB),"
        echo "    verify them and unpack them into $RUNTIME"
    else
        if ! wine_ready; then
            echo "  - download and unpack Wine 11 (WineHQ) into $RUNTIME"
        else
            reused+=("Wine 11")
        fi
        if ! engine_ready; then
            echo "  - download and unpack the official Doubao IME $ENGINE_VERSION installer into $RUNTIME"
        else
            reused+=("Doubao IME $ENGINE_VERSION")
        fi
    fi
    if ! engine_ready && [ ! -x "$RUNTIME/bin/innoextract" ]; then
        echo "  - build innoextract and fcitx5-doubao, and install the fcitx5-doubao package (sudo)"
    else
        echo "  - build and install the fcitx5-doubao package (sudo)"
    fi
    if [ "$VOICE" = 1 ]; then
        if voice_installed; then
            reused+=("语音输入")
        else
            echo "  - build and install 语音输入 (fcitx5-vinput-lite from upstream main, a few minutes)"
        fi
    fi
    if [ ${#reused[@]} -gt 0 ]; then
        local joined
        joined=$(printf ', %s' "${reused[@]}"); joined=${joined#, }
        echo "  - reuse already installed/verified: $joined"
    fi
    echo "  - ensure a GNOME session uses Fcitx5 (backups kept) and update $CONFIG_DIR/engine.env if needed"
    read -r -p "Continue? [Y/n] " answer
    [[ -z "$answer" || "$answer" =~ ^[Yy] ]] || exit 1
}

install_packages() {
    local missing=()
    mapfile -t missing < <(missing_packages)
    if [ ${#missing[@]} -eq 0 ]; then
        echo "already installed: build dependencies"
        return 0
    fi
    step "Installing build dependencies"
    sudo apt-get update -qq
    sudo apt-get install -y --no-install-recommends "${missing[@]}"
}

install_wine() {
    # The unpacked tree is ~400 MB and never changes for a pinned package set,
    # so a marker keeps a re-run (or a warm CI cache) from unpacking it again.
    local want
    want=$(wine_marker_sha256)
    if wine_ready; then
        echo "already unpacked: Wine 11"
        return 0
    fi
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
    printf '%s\n' "$want" >"$RUNTIME/wine.new/.doubao-wine-packages"
    rm -rf "$RUNTIME/wine" && mv "$RUNTIME/wine.new" "$RUNTIME/wine"
}

build_innoextract() {
    if engine_ready || [ -x "$RUNTIME/bin/innoextract" ]; then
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

unpack_engine() {
    local engine=app/versions/$ENGINE_VERSION
    # A warm copy (from an earlier run or the CI cache) is used only when its
    # files still match the pinned checksum, so a stale tree cannot hide a
    # broken download.
    if engine_ready; then
        echo "already unpacked: the engine files match the pinned checksum"
        return 0
    fi
    step "Unpacking the original Doubao IME $ENGINE_VERSION"
    local installer=$RUNTIME/downloads/$(basename "$INSTALLER_URL")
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

install_voice() {
    if voice_installed; then
        echo "fcitx5-vinput is already installed; leaving it as it is."
        return 0
    fi
    local tarball=$RUNTIME/downloads/fcitx5-vinput-$VINPUT_REV.tar.gz
    local build=$RUNTIME/build/fcitx5-vinput
    local cached=$RUNTIME/cache/fcitx5-vinput-lite_${VINPUT_REV}_b$VOICE_BUILD-$(dpkg --print-architecture).deb
    step "Installing 语音输入 (fcitx5-vinput-lite)"
    if [ -f "$cached" ] && dpkg-deb --info "$cached" >/dev/null 2>&1; then
        echo "using the package built earlier for $VINPUT_REV"
        sudo apt-get install -y "$cached" || die "could not install the cached fcitx5-vinput-lite"
        return 0
    fi
    sudo apt-get install -y --no-install-recommends "${VOICE_PACKAGES[@]}"
    fetch "$tarball" "$VINPUT_SHA256" "$VINPUT_URL"
    rm -rf "$build" && mkdir -p "$build"
    tar -xzf "$tarball" -C "$build" --strip-components=1
    # Build with the packaging files upstream ships, adding the changelog that
    # their release pipeline generates. The standalone Qt window is left out: it
    # is the only part that needs Qt, and 豆包输入法设置 already covers the
    # settings people change, so its build dependencies go too. The rules use
    # the distribution's compiler instead of upstream's clang + mold, which
    # needs three extra toolchains and fails on 22.04's clang.
    cp -r "$build/packaging/debian-lite" "$build/debian"
    sed -i -e '/^ *qt6-base-dev,$/d' -e '/^ *qt6-tools-dev,$/d' -e '/^ *qt6-tools-dev-tools$/d' \
        -e '/^ *clang,$/d' -e '/^ *mold,$/d' \
        -e 's/^\( *fcitx5-modules-dev\),$/\1/' "$build/debian/control"
    cat >"$build/debian/rules" <<'EOF'
#!/usr/bin/make -f

DEB_BUILD_OPTIONS := $(strip $(DEB_BUILD_OPTIONS) nocheck)
export DEB_BUILD_OPTIONS

%:
	dh $@

override_dh_auto_configure:
	dh_auto_configure -- -G Ninja \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_INSTALL_PREFIX=/usr \
		-DVINPUT_ENABLE_LOCAL_ASR=OFF \
		-DVINPUT_BUILD_GUI=OFF \
		-DBUILD_TESTING=OFF

override_dh_auto_test:
	:

override_dh_dwz:
	:

override_dh_strip:
	:
EOF
    chmod +x "$build/debian/rules"
    cat >"$build/debian/changelog" <<EOF
fcitx5-vinput-lite ($(cat "$build/VERSION")-1) unstable; urgency=medium

  * Built from upstream commit $VINPUT_REV by doubao-ime-linux install.sh.

 -- doubao-ime-linux <noreply@localhost>  $(date -R)
EOF
    local log=$RUNTIME/build/fcitx5-vinput.log
    if ! (cd "$build" && dpkg-buildpackage -b -uc -us >"$log" 2>&1); then
        tail -n 40 "$log" >&2
        die "could not build fcitx5-vinput-lite"
    fi
    local deb
    deb=$(ls "$RUNTIME"/build/fcitx5-vinput-lite_*.deb 2>/dev/null) ||
        die "fcitx5-vinput-lite was not packaged"
    sudo apt-get install -y "$deb" || die "could not install fcitx5-vinput-lite"
    mkdir -p "$RUNTIME/cache" && cp "$deb" "$cached"
    rm -rf "$build"
    find "$RUNTIME/build" -maxdepth 1 -name 'fcitx5-vinput-lite_*' -delete
}


# which bubblewrap needs for the engine's sandbox, only under an AppArmor
# profile that allows it. Allow exactly the engine host, otherwise unconfined.
# Older AppArmor (Ubuntu 22.04) neither restricts this nor parses the profile.
allow_sandbox() {
    [ -f /etc/apparmor.d/abi/4.0 ] && command -v apparmor_parser >/dev/null || return 0
    local profile
    profile=$(cat <<'EOF'
# Written by doubao-ime-linux install.sh: lets the engine host create the user
# namespaces its bubblewrap sandbox needs, and changes nothing else.
abi <abi/4.0>,
include <tunables/global>

profile fcitx5-doubao-engine-host /usr/libexec/fcitx5-doubao/doubao-engine-host flags=(unconfined) {
  userns,

  include if exists <local/fcitx5-doubao-engine-host>
}
EOF
)
    if [ -r "$APPARMOR_PROFILE" ] && [ "$(cat "$APPARMOR_PROFILE")" = "$profile" ]; then
        return 0
    fi
    step "Allowing the engine sandbox under AppArmor"
    printf '%s\n' "$profile" | sudo tee "$APPARMOR_PROFILE" >/dev/null
    sudo apparmor_parser -r "$APPARMOR_PROFILE"
}

write_config() {
    local content
    content=$(cat <<EOF
# Written by install.sh; read by /usr/libexec/fcitx5-doubao/doubao-engine-host.
DOUBAO_WINE_TOOLS=$RUNTIME/wine
DOUBAO_PAYLOAD=$RUNTIME/payload
DOUBAO_ENGINE_VERSION=$ENGINE_VERSION
# The checkout this install came from; 豆包输入法设置 updates from here.
DOUBAO_SOURCE=$(printf '%q' "$REPO")
EOF
)
    if [ -f "$CONFIG_DIR/engine.env" ] && [ "$(cat "$CONFIG_DIR/engine.env")" = "$content" ]; then
        echo "already up to date: $CONFIG_DIR/engine.env"
        return 0
    fi
    step "Writing $CONFIG_DIR/engine.env"
    mkdir -p "$CONFIG_DIR"
    if [ -f "$CONFIG_DIR/engine.env" ]; then
        cp "$CONFIG_DIR/engine.env" "$CONFIG_DIR/engine.env.bak"
        echo "previous file saved as engine.env.bak"
    fi
    printf '%s\n' "$content" >"$CONFIG_DIR/engine.env"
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

# --- desktop environment -----------------------------------------------------
# GNOME starts a session with GTK_IM_MODULE, QT_IM_MODULE and XMODIFIERS unset
# and hands the empty ones to IBus, so im-config alone can leave the session on
# IBus. environment.d gives every app the variables, ~/.profile repeats them for
# Wayland logins, and an autostart entry starts Fcitx5 with the session.
ENV_D=$CONFIG_HOME/environment.d/90-input-method.conf
AUTOSTART=$CONFIG_HOME/autostart/org.fcitx.Fcitx5.desktop
AUTOSTART_SRC=/usr/share/applications/org.fcitx.Fcitx5.desktop
MANIFEST=$CONFIG_DIR/desktop-changes
IM_VARS=(
    GTK_IM_MODULE=fcitx
    QT_IM_MODULE=fcitx
    XMODIFIERS=@im=fcitx
    SDL_IM_MODULE=fcitx
    GLFW_IM_MODULE=ibus # GLFW only knows IBus; games keep it in any case.
)

# Value the session would see for $1, from environment.d or /etc/environment.
session_value() {
    { grep -hs "^$1=" "$CONFIG_HOME"/environment.d/*.conf /etc/environment 2>/dev/null || true; } |
        tail -n1 | cut -d= -f2-
}

using_fcitx5() {
    [ -f "$AUTOSTART" ] || return 1
    grep -qs "run_im fcitx5" "$HOME/.xinputrc" || return 1
    local var
    for var in "${IM_VARS[@]}"; do
        [ "$(session_value "${var%%=*}")" = "${var#*=}" ] || return 1
    done
}

# Record a file this script changed, with its content after the change, so that
# --revert can tell whether the user has edited it since. Fields are separated by
# tabs and the backup comes last because it is often empty.
record_change() { # action path [backup]
    mkdir -p "$CONFIG_DIR"
    printf '%s\t%s\t%s\t%s\n' "$1" "$2" \
        "$(sha256sum "$2" 2>/dev/null | cut -d' ' -f1)" "${3:-}" >>"$MANIFEST"
}

setup_im_config() {
    grep -qs "run_im fcitx5" "$HOME/.xinputrc" && return 0
    command -v im-config >/dev/null 2>&1 || return 0
    local backup=
    if [ -f "$HOME/.xinputrc" ]; then
        backup=$HOME/.xinputrc.bak.$(date +%Y%m%d-%H%M%S)
        cp -a "$HOME/.xinputrc" "$backup"
    fi
    if ! im-config -n fcitx5 >/dev/null 2>&1; then
        [ -n "$backup" ] && rm -f "$backup"
        echo "warning: im-config could not select Fcitx5; choose it in 'im-config' yourself." >&2
        return 0
    fi
    if [ -n "$backup" ]; then
        record_change modified "$HOME/.xinputrc" "$backup"
    else
        record_change created "$HOME/.xinputrc"
    fi
    DESKTOP_CHANGES+=("$HOME/.xinputrc: Fcitx5 selected with im-config")
}

setup_env_d() {
    local var key value current missing=()
    for var in "${IM_VARS[@]}"; do
        key=${var%%=*}
        value=${var#*=}
        current=$(session_value "$key")
        if [ -z "$current" ]; then
            missing+=("$var")
        elif [ "$current" != "$value" ]; then
            echo "warning: $key=$current is already configured for the session; left as it is." >&2
        fi
    done
    [ ${#missing[@]} -gt 0 ] || return 0
    local backup= created=0
    if [ -f "$ENV_D" ]; then
        backup=$ENV_D.bak.$(date +%Y%m%d-%H%M%S)
        cp -a "$ENV_D" "$backup"
    else
        mkdir -p "$(dirname "$ENV_D")"
        created=1
    fi
    if [ ! -s "$ENV_D" ]; then
        cat >>"$ENV_D" <<'EOF'
# Input method: Fcitx5, written by doubao-ime-linux install.sh.
# Without these, GNOME starts with an empty input-method environment and fills
# it with IBus. Undo with: ./install.sh --desktop-setup --revert
EOF
    fi
    printf '%s\n' "${missing[@]}" >>"$ENV_D"
    if [ "$created" = 1 ]; then
        record_change created "$ENV_D"
        DESKTOP_CHANGES+=("$ENV_D: created")
    else
        record_change modified "$ENV_D" "$backup"
        DESKTOP_CHANGES+=("$ENV_D: added ${#missing[@]} line(s), backup: $backup")
    fi
}

setup_profile() {
    local profile=$HOME/.profile block
    grep -qs "export GTK_IM_MODULE=fcitx" "$profile" && return 0
    block='# Input method: Fcitx5. GNOME on Wayland fills empty input-method
# variables with IBus before the session starts, so export Fcitx5 again.
if [ "${XDG_SESSION_TYPE:-}" = wayland ]; then
    export GTK_IM_MODULE=fcitx QT_IM_MODULE=fcitx XMODIFIERS=@im=fcitx
fi'
    local backup= created=0
    if [ -f "$profile" ]; then
        backup=$profile.bak.$(date +%Y%m%d-%H%M%S)
        cp -a "$profile" "$backup"
        [ -s "$profile" ] && printf '\n' >>"$profile"
    else
        created=1
    fi
    printf '%s\n' "$block" >>"$profile"
    if [ "$created" = 1 ]; then
        record_change created "$profile"
        DESKTOP_CHANGES+=("$profile: created for Wayland logins")
    else
        record_change modified "$profile" "$backup"
        DESKTOP_CHANGES+=("$profile: added a Wayland block, backup: $backup")
    fi
}

setup_autostart() {
    [ -f "$AUTOSTART" ] && return 0
    if [ ! -f "$AUTOSTART_SRC" ]; then
        echo "warning: $AUTOSTART_SRC is missing; Fcitx5 will not start with the session." >&2
        return 0
    fi
    mkdir -p "$(dirname "$AUTOSTART")"
    cp "$AUTOSTART_SRC" "$AUTOSTART"
    record_change created "$AUTOSTART"
    DESKTOP_CHANGES+=("$AUTOSTART: created")
}

DESKTOP_CHANGES=()

setup_desktop() {
    case "${XDG_CURRENT_DESKTOP:-}" in
    *GNOME*) ;;
    *)
        echo
        echo "Note: this is not a GNOME session, so its input method settings were left alone."
        echo "If 豆包拼音 does not appear, run 'im-config -n fcitx5' and log in again."
        return 0
        ;;
    esac
    step "Setting Fcitx5 as the desktop input method"
    if using_fcitx5; then
        echo "Fcitx5 is already the desktop input method; nothing to change."
        return 0
    fi
    DESKTOP_CHANGES=()
    setup_im_config
    setup_env_d
    setup_profile
    setup_autostart
    if [ ${#DESKTOP_CHANGES[@]} -eq 0 ]; then
        echo "Nothing could be changed automatically; see 'im-config' and docs/engine.md."
        return 0
    fi
    printf '  %s\n' "${DESKTOP_CHANGES[@]}"
    echo
    echo "Log out and log in again so the whole session uses the new settings."
    echo "Undo with: ./install.sh --desktop-setup --revert"
}

restore_desktop() {
    [ -f "$MANIFEST" ] || return 0
    step "Undoing the desktop input method changes"
    local action path sum backup
    while IFS=$'\t' read -r action path sum backup; do
        [ -n "$path" ] || continue
        case "$action" in
        created)
            if [ "$(sha256sum "$path" 2>/dev/null | cut -d' ' -f1)" = "$sum" ]; then
                rm -f "$path"
                echo "removed $path"
            elif [ -e "$path" ]; then
                echo "kept $path: it changed after install; remove it yourself if unwanted." >&2
            fi
            ;;
        modified)
            if [ "$(sha256sum "$path" 2>/dev/null | cut -d' ' -f1)" = "$sum" ] && [ -f "$backup" ]; then
                mv -f "$backup" "$path"
                echo "restored $path, the previous version is gone"
            else
                echo "kept $path: it changed after install; the backup is $backup" >&2
            fi
            ;;
        esac
    done <"$MANIFEST"
    rm -f "$MANIFEST"
    echo "Log out and log in again for the old settings to come back."
}

case "$MODE" in
uninstall | purge) uninstall; exit 0 ;;
check) exec python3 "$REPO/settings/doubao-ime-settings" --check-update ;;
desktop)
    if [ "$DESKTOP_REVERT" = 1 ]; then
        restore_desktop
    else
        setup_desktop
    fi
    exit 0
    ;;
esac

check_system
confirm
install_packages
install_wine
build_innoextract
unpack_engine
build_plugin

VOICE_OK=0
if [ "$VOICE" = 1 ]; then
    if ( install_voice ); then
        VOICE_OK=1
    else
        echo "warning: 语音输入 could not be built; run ./install.sh --with-voice later to retry." >&2
    fi
fi

allow_sandbox
write_config
activate
setup_desktop
if [ "$VOICE_OK" = 1 ] || voice_installed; then
    step "Done. 语音输入 is ready: right Alt starts and stops it, right Shift opens its menu. The engine starts in the background the first time 豆包拼音 is used (about 15 s on first run)."
else
    step "Done. The engine starts in the background the first time 豆包拼音 is used (about 15 s on first run). 语音输入 was not installed; ./install.sh --with-voice adds it."
fi
