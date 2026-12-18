#!/bin/sh
# Converts every window of a skin and renders each with qtui-player, then
# lists the windows that failed to convert, failed to load, or logged QML
# errors or warnings.
#   check_all.sh [skin dir] [out dir] [fixture dir]
# Defaults: Estuary from this tree, ~/Projects/xbmc-qt-dev/out/skin.estuary,
# ~/Projects/xbmc-qt-dev/fixtures. PNGs and logs go to <out dir>/png.
set -u

HERE=$(cd "$(dirname "$0")" && pwd -P)
ROOT=$(cd "$HERE/../.." && pwd -P)
SKIN=${1:-$ROOT/addons/skin.estuary}
OUT=${2:-$HOME/Projects/xbmc-qt-dev/out/$(basename "$SKIN")}
FIX=${3:-$HOME/Projects/xbmc-qt-dev/fixtures}
[ -d "$FIX" ] || FIX=-

python3 "$HERE/skin2qml.py" --skin "$SKIN" --kodi-root "$ROOT" --out "$OUT"
convert_status=$?

mkdir -p "$OUT/png"
windows=$(cd "$OUT" && ls *.qml | sed 's/\.qml$//')
# shellcheck disable=SC2086
"$HERE/render.sh" "$OUT" "$OUT/png" "$FIX" $windows > "$OUT/png/status.txt"

total=0; failed=0; warned=0
while read -r w status; do
  total=$((total + 1))
  log="$OUT/png/$w.log"
  if [ "$status" != 0 ]; then
    failed=$((failed + 1))
    echo "FAIL  $w (exit $status): $(grep -v '^Home:' "$log" | head -1)"
  elif grep -q 'qml:[0-9]*\|\.js:[0-9]*' "$log"; then
    warned=$((warned + 1))
    echo "WARN  $w: $(grep -c 'qml:[0-9]*\|\.js:[0-9]*' "$log") QML messages, first: $(grep 'qml:[0-9]*\|\.js:[0-9]*' "$log" | head -1 | sed 's#.*/##')"
  fi
done < "$OUT/png/status.txt"
echo "$total windows rendered: $((total - failed - warned)) clean, $warned with QML messages, $failed failed"
[ "$convert_status" = 0 ] && [ "$failed" = 0 ]
