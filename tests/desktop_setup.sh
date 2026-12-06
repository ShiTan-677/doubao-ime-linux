#!/bin/bash
# Exercises install.sh --desktop-setup in a throwaway HOME: a fresh GNOME
# session is configured, a second run changes nothing, the revert undoes exactly
# what was written, existing files are backed up and restored, and a non-GNOME
# desktop is left alone.
set -uo pipefail

REPO=$(dirname "$(dirname "$(realpath "$0")")")
INSTALL=$REPO/install.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
fail=0
check() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; fail=1; fi; }

apply() {
    HOME=$tmp XDG_CONFIG_HOME=$tmp/.config XDG_CURRENT_DESKTOP="ubuntu:GNOME" \
        XDG_SESSION_TYPE=wayland bash "$INSTALL" --desktop-setup "$@"
}

echo "== fresh home"
out=$(apply 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "environment.d written" 'grep -qx "QT_IM_MODULE=fcitx" "$tmp/.config/environment.d/90-input-method.conf"'
check "XMODIFIERS written" 'grep -qx "XMODIFIERS=@im=fcitx" "$tmp/.config/environment.d/90-input-method.conf"'
check "profile exports for Wayland" 'grep -q "export GTK_IM_MODULE=fcitx" "$tmp/.profile"'
check "autostart entry copied" '[ -f "$tmp/.config/autostart/org.fcitx.Fcitx5.desktop" ]'
check "changes recorded" '[ -s "$tmp/.config/doubao-ime-linux/desktop-changes" ]'

echo "== second run changes nothing"
out=$(apply 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "already configured" 'grep -q "nothing to change" <<<"$out"'

echo "== revert"
out=$(apply --revert 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "environment.d removed" '[ ! -e "$tmp/.config/environment.d/90-input-method.conf" ]'
check "profile removed" '[ ! -e "$tmp/.profile" ]'
check "autostart removed" '[ ! -e "$tmp/.config/autostart/org.fcitx.Fcitx5.desktop" ]'
check "record removed" '[ ! -e "$tmp/.config/doubao-ime-linux/desktop-changes" ]'

echo "== existing files are kept and restored"
mkdir -p "$tmp/.config/environment.d"
printf 'GTK_IM_MODULE=ibus\nXMODIFIERS=@im=ibus\n' >"$tmp/.config/environment.d/50-mine.conf"
printf 'export PATH="$HOME/bin:$PATH"\n' >"$tmp/.profile"
out=$(apply 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "conflicting value reported" 'grep -q "GTK_IM_MODULE=ibus is already configured" <<<"$out"'
check "user environment.d untouched" 'grep -qx "GTK_IM_MODULE=ibus" "$tmp/.config/environment.d/50-mine.conf"'
check "missing keys added" 'grep -qx "QT_IM_MODULE=fcitx" "$tmp/.config/environment.d/90-input-method.conf"'
check "profile content kept" 'grep -q "export PATH" "$tmp/.profile"'
check "profile backed up" 'ls "$tmp"/.profile.bak.* >/dev/null 2>&1'
out=$(apply --revert 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "profile restored" 'cmp -s "$tmp/.profile" <(printf "export PATH=\"\$HOME/bin:\$PATH\"\n")'
check "own environment.d removed" '[ ! -e "$tmp/.config/environment.d/90-input-method.conf" ]'
check "user environment.d untouched after revert" 'cmp -s "$tmp/.config/environment.d/50-mine.conf" <(printf "GTK_IM_MODULE=ibus\nXMODIFIERS=@im=ibus\n")'

echo "== a file edited after install is left alone"
out=$(apply 2>&1) || fail=1
printf 'export PATH="$HOME/bin:$PATH"\n# edited by hand\n' >>"$tmp/.profile"
out=$(apply --revert 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "edited file kept" 'grep -q "edited by hand" "$tmp/.profile"'
check "backup named" 'grep -q "backup is" <<<"$out"'

echo "== not a GNOME session"
out=$(HOME=$tmp XDG_CONFIG_HOME=$tmp/.config XDG_CURRENT_DESKTOP=KDE \
    XDG_SESSION_TYPE=x11 bash "$INSTALL" --desktop-setup 2>&1) || fail=1
echo "$out" | sed 's/^/   /'
check "left alone" 'grep -q "not a GNOME session" <<<"$out"'

echo
[ "$fail" = 0 ] && echo "desktop setup: all checks passed" || echo "desktop setup: FAILED"
exit "$fail"
