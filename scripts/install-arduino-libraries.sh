#!/usr/bin/env bash
# Copy vendored + PoolMan libraries into the Arduino sketchbook libraries folder.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${ARDUINO_LIBRARIES:-$HOME/Arduino/libraries}"
mkdir -p "$DEST"
for lib in "$ROOT/libraries"/*; do
  name="$(basename "$lib")"
  if [[ "$name" == "VERSIONS.md" ]]; then
    continue
  fi
  rm -rf "$DEST/$name"
  cp -a "$lib" "$DEST/$name"
  echo "installed $name"
done
echo "Libraries installed to $DEST"
echo "Open $ROOT/PoolMan/PoolMan.ino in Arduino IDE."
