#!/usr/bin/env bash
# Builds the Flatpak, with Konsole inside, and leaves it in build/flatpak as a single file that anybody can install.
# Needs the network, flatpak and flatpak-builder; the runtime of KDE is installed for this user only.
#
#   scripts/flatpak.sh
#   flatpak install --user build/flatpak/*.flatpak
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ID=io.github.merl_os.Terminal
FLATHUB=https://dl.flathub.org/repo/flathub.flatpakrepo
OUT="${ROOT}/build/flatpak"
version="$(sed -n 's/^project(merlonterminal VERSION \([0-9.]*\).*/\1/p' "${ROOT}/CMakeLists.txt")"

mkdir -p "${OUT}"
flatpak remote-add --user --if-not-exists flathub "${FLATHUB}"
# The repository starts empty: the file is made of what is built now.
rm -rf "${OUT:?}/repo" "${OUT}"/*.flatpak
flatpak-builder --user --install-deps-from=flathub --disable-rofiles-fuse --force-clean \
  --state-dir="${OUT}/state" --repo="${OUT}/repo" "${OUT}/app" "${ROOT}/flatpak/${ID}.yml"
# Whoever does not have Flathub gets the runtime from there too.
flatpak build-bundle --runtime-repo="${FLATHUB}" "${OUT}/repo" "${OUT}/merlon-terminal-${version}-$(flatpak --default-arch).flatpak" "${ID}"
ls -lh "${OUT}"/*.flatpak
