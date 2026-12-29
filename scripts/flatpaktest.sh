#!/usr/bin/env bash
# Installs a Flatpak for this user, checks that it starts and that its shell is that of the host, and removes it.
#
#   scripts/flatpaktest.sh [file]    # by default, the one that scripts/flatpak.sh leaves
#
# If there is no session, run it with dbus-run-session.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ID=io.github.merl_os.Terminal
FILE="${1:-$(ls "${ROOT}"/build/flatpak/*.flatpak)}"
if flatpak info "${ID}" >/dev/null 2>&1; then
  echo "${ID} is already installed: this would remove it" >&2
  exit 1
fi
work="$(mktemp -d)"
clean() {
  flatpak uninstall --user -y --noninteractive "${ID}" >/dev/null 2>&1 || true
  rm -rf "${work}"
}
trap clean EXIT
failed=0
check() { # check <what> <expected> <actual>
  if [[ "$2" == "$3" ]]; then echo "ok     $1"; else printf 'FAIL   %s: expected "%s", got:\n%s\n' "$1" "$2" "$3" && failed=1; fi
}

flatpak install --user -y --noninteractive "${FILE}"
files="$(flatpak info --user --show-location "${ID}")"
check "desktop file, icon and details" "3" "$(find "${files}/export/share" -type f \( -name "${ID}.desktop" -o -name "${ID}.svg" -o -name "${ID}.metainfo.xml" \) | wc -l)"
check "it does not take Ctrl+Alt+T" "" "$(grep X-KDE-Shortcuts "${files}/export/share/applications/${ID}.desktop" || true)"
check "translated" "1" "$(find "${files}/files/share" -path '*/es/*' -name merlonterminal.mo | wc -l)"

run() { timeout 60 flatpak run --user --env=QT_QPA_PLATFORM=offscreen --env=QT_FORCE_STDERR_LOGGING=1 "${ID}" "$@" >>"${work}/log" 2>&1; }
# A program without its path, in a folder that the sandbox does not have.
mkdir "${work}/folder"
run --workdir "${work}/folder" -e sh -c 'pwd > here; ls -d /.flatpak-info > sandbox 2>/dev/null; ps -o comm= -p $$ > name' || true
check "runs a program of the host in its folder" "${work}/folder" "$(cat "${work}/folder/here" 2>&1)"
check "outside the sandbox" "" "$(cat "${work}/folder/sandbox" 2>&1)"
# And the shell, which is another way of starting it.
(cd / && run --workdir "${work}/folder") &
sleep 8
inside="$(find /proc -maxdepth 2 -name cwd -lname "${work}/folder" 2>/dev/null || true)"
check "opens the shell in a folder" "yes" "${inside:+yes}"
flatpak kill "${ID}"
wait
run --screenshot "${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/app/${ID}/shot.png" || true
shot="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/app/${ID}/shot.png"
check "it draws itself" "PNG" "$(head -c 4 "${shot}" 2>&1 | tail -c 3)"
[[ -z "${SHOT:-}" ]] || cp "${shot}" "${SHOT}"
rm -f "${shot}"
check "it knows its shell" "" "$(grep 'shell process id' "${work}/log" || true)"
((failed == 0)) || cat "${work}/log"
exit "${failed}"
