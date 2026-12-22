#!/bin/sh
# Copyright (C) 2026 Team Kodi
# This file is part of Kodi - https://kodi.tv
#
# SPDX-License-Identifier: GPL-2.0-or-later
# See LICENSES/README.md for more information.

# Renders windows of a converted skin with qtui-player, in docker with the GPU.
#   render.sh <converted skin dir> <out dir> <fixture dir|-> Window [Window...]
# Each window uses <fixture dir>/<Window>.json if it exists, else an empty
# fixture. Writes <out dir>/<Window>.png and <out dir>/<Window>.log, and prints
# "<Window> <exit status>" per window.
set -eu

SKIN=$(cd "$1" && pwd -P)
OUT=$(mkdir -p "$2" && cd "$2" && pwd -P)
FIX=$3
shift 3
BUILD=${QTUI_PLAYER_BUILD:-$HOME/.cache/xbmc-qt-spike/player-build}
IMAGE=${QTUI_PLAYER_IMAGE:-xbmc-qt-rig:player}
[ -x "$BUILD/qtui-player" ] || { echo "no player at $BUILD (build it with qtui-player-build)" >&2; exit 2; }
[ "$FIX" = - ] || FIX=$(cd "$FIX" && pwd -P)
echo '{}' > "$OUT/.empty.json"

# shellcheck disable=SC2016
exec docker run --rm --name "xbmc-qt-conv-render-$$" \
  --cpu-shares 256 --memory 2g --memory-swap 2g --user "$(id -u):$(id -g)" \
  --device /dev/dri/renderD128 --group-add "$(getent group render | cut -d: -f3)" \
  -v "$HOME:$HOME:ro" -v "$BUILD:$BUILD:ro" -v "$OUT:$OUT" \
  -e LC_ALL=C.UTF-8 -e QML_DISABLE_DISK_CACHE=1 -e HOME=/tmp \
  "$IMAGE" sh -c '
    player=$1; skin=$2; out=$3; fix=$4; shift 4
    for w in "$@"; do
      f="$out/.empty.json"
      [ "$fix" != - ] && [ -f "$fix/$w.json" ] && f="$fix/$w.json"
      timeout 300 "$player" --skin "$skin" --window "$w" --fixture "$f" \
        --out "$out/$w.png" > "$out/$w.log" 2>&1
      echo "$w $?"
    done' sh "$BUILD/qtui-player" "$SKIN" "$OUT" "$FIX" "$@"
