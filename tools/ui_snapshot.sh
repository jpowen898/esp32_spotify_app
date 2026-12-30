#!/usr/bin/env bash
# Render the knob's screens on the host and write one PNG per screen state.
# Usage: tools/ui_snapshot.sh [output_dir]   (default: build/host/ui_snapshot/out)
# Needs cmake, ninja, python3 with Pillow, and a prior `idf.py build`, which provides
# managed_components/ and build/config/sdkconfig.h.
set -euo pipefail

root="$(cd "$(dirname "$0")/.." && pwd)"
build="$root/build/host/ui_snapshot"
out="${1:-$build/out}"

if [[ ! -f "$root/build/config/sdkconfig.h" ]]; then
    echo "build/config/sdkconfig.h is missing: run idf.py build first" >&2
    exit 1
fi

mkdir -p "$build"
cmake -S "$root/tools/ui_snapshot" -B "$build" -G Ninja > "$build.configure.log" 2>&1 ||
    { cat "$build.configure.log" >&2; exit 1; }
cmake --build "$build" > "$build/build.log" 2>&1 || { tail -40 "$build/build.log" >&2; exit 1; }

mkdir -p "$out"
status=0
"$build/ui_snapshot" "$out" || status=$?
python3 - "$out" <<'PY'
import pathlib, sys
from PIL import Image

for ppm in sorted(pathlib.Path(sys.argv[1]).glob("*.ppm")):
    png = ppm.with_suffix(".png")
    Image.open(ppm).save(png)
    ppm.unlink()
    print(png)
PY
exit "$status"
