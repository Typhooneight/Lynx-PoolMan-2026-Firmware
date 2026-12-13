#!/usr/bin/env bash
# Build firmware + emit GitHub Release assets for OTA + USB Web Serial:
#   lynx-poolman-esp32s3-vX.Y.Z.bin          (app @ 0x10000 — OTA)
#   bootloader.bin / partitions.bin / boot_app0.bin
#   flash_parts.json                         (esptool-js multi-part map)
#   lynx-poolman-esp32s3-vX.Y.Z.factory.bin  (optional merged image @ 0x0)
#   manifest.json
#
# Usage:
#   ./scripts/package-release.sh 0.1.0
#   ./scripts/package-release.sh 0.1.0 --skip-build
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

VERSION="${1:-}"
if [[ -z "$VERSION" ]]; then
  echo "usage: $0 <version> [--skip-build]" >&2
  exit 2
fi
VERSION="${VERSION#v}"
SKIP_BUILD=0
if [[ "${2:-}" == "--skip-build" ]]; then
  SKIP_BUILD=1
fi

RELEASE_REPO="${RELEASE_REPO:-Typhooneight/Lynx-PoolMan-2026-Firmware}"
HW_REVISION="${HW_REVISION:-esp32s3-poolman-v1}"
OUT_DIR="${OUT_DIR:-$ROOT/dist}"
ENV_NAME="esp32-s3-poolman"
ASSET_NAME="lynx-poolman-esp32s3-v${VERSION}.bin"
FACTORY_NAME="lynx-poolman-esp32s3-v${VERSION}.factory.bin"
TAG="v${VERSION}"
BIN_URL="https://github.com/${RELEASE_REPO}/releases/download/${TAG}/${ASSET_NAME}"
BUILD_DIR="$ROOT/.pio/build/${ENV_NAME}"
FIRMWARE_BIN="$BUILD_DIR/firmware.bin"
BOOTLOADER_BIN="$BUILD_DIR/bootloader.bin"
PARTITIONS_BIN="$BUILD_DIR/partitions.bin"

mkdir -p "$OUT_DIR"

if [[ "$SKIP_BUILD" -eq 0 ]]; then
  if ! command -v pio >/dev/null 2>&1; then
    echo "PlatformIO (pio) not found on PATH" >&2
    exit 1
  fi
  export PLATFORMIO_BUILD_FLAGS="${PLATFORMIO_BUILD_FLAGS:-} -D LYNX_FIRMWARE_VERSION=\\\"${VERSION}\\\""
  pio run -e "$ENV_NAME"
fi

for f in "$FIRMWARE_BIN" "$BOOTLOADER_BIN" "$PARTITIONS_BIN"; do
  if [[ ! -f "$f" ]]; then
    echo "missing build product: $f" >&2
    exit 1
  fi
done

# Arduino boot_app0 (otadata) — same path PlatformIO upload uses.
BOOT_APP0_BIN=""
if [[ -n "${PLATFORMIO_CORE_DIR:-}" && -f "${PLATFORMIO_CORE_DIR}/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" ]]; then
  BOOT_APP0_BIN="${PLATFORMIO_CORE_DIR}/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
elif [[ -f "${HOME}/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin" ]]; then
  BOOT_APP0_BIN="${HOME}/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
else
  # Windows PlatformIO default
  WIN_BOOT="${USERPROFILE:-}/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
  if [[ -f "$WIN_BOOT" ]]; then
    BOOT_APP0_BIN="$WIN_BOOT"
  fi
fi
if [[ -z "$BOOT_APP0_BIN" || ! -f "$BOOT_APP0_BIN" ]]; then
  echo "missing boot_app0.bin (framework-arduinoespressif32 partitions)" >&2
  exit 1
fi

cp -f "$FIRMWARE_BIN" "$OUT_DIR/$ASSET_NAME"
cp -f "$BOOTLOADER_BIN" "$OUT_DIR/bootloader.bin"
cp -f "$PARTITIONS_BIN" "$OUT_DIR/partitions.bin"
cp -f "$BOOT_APP0_BIN" "$OUT_DIR/boot_app0.bin"

sha256_file() {
  local path="$1"
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$path" | awk '{print $1}'
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$path" | awk '{print $1}'
  else
    echo "need sha256sum or shasum" >&2
    exit 1
  fi
}

SHA256="$(sha256_file "$OUT_DIR/$ASSET_NAME")"

# Multi-part map for Ace Host Admin Web Serial (esptool-js fileArray).
# flash_mode/freq/size MUST be "keep": PlatformIO qio_opi builds still emit DIO in the
# ESP image header; esptool-js rewriting DIO→QIO leaves the TFT black/white after USB flash.
cat >"$OUT_DIR/flash_parts.json" <<EOF
{
  "chip": "ESP32-S3",
  "board": "esp32-s3-devkitc-1",
  "flash_mode": "keep",
  "flash_freq": "keep",
  "flash_size": "keep",
  "baudrate": 115200,
  "parts": [
    { "name": "bootloader.bin", "offset": "0x0" },
    { "name": "partitions.bin", "offset": "0x8000" },
    { "name": "boot_app0.bin", "offset": "0xe000" },
    { "name": "${ASSET_NAME}", "offset": "0x10000" }
  ]
}
EOF

# Optional merged factory image (single write @ 0x0) when esptool is available.
FACTORY_BUILT=0
ESPTTOOL_PY=""
if command -v pio >/dev/null 2>&1; then
  ESPTTOOL_PY="$(pio pkg exec -p tool-esptoolpy -- which esptool.py 2>/dev/null || true)"
fi
if [[ -z "$ESPTTOOL_PY" && -f "${HOME}/.platformio/packages/tool-esptoolpy/esptool.py" ]]; then
  ESPTTOOL_PY="${HOME}/.platformio/packages/tool-esptoolpy/esptool.py"
fi
if [[ -n "$ESPTTOOL_PY" && -f "$ESPTTOOL_PY" ]]; then
  # Use dio to match the built image headers (qio_opi → DIO in ESP image byte 2).
  python "$ESPTTOOL_PY" --chip esp32s3 merge_bin \
    -o "$OUT_DIR/$FACTORY_NAME" \
    --flash_mode dio \
    --flash_freq 80m \
    --flash_size 16MB \
    0x0 "$OUT_DIR/bootloader.bin" \
    0x8000 "$OUT_DIR/partitions.bin" \
    0xe000 "$OUT_DIR/boot_app0.bin" \
    0x10000 "$OUT_DIR/$ASSET_NAME"
  FACTORY_BUILT=1
fi

cat >"$OUT_DIR/manifest.json" <<EOF
{
  "version": "${VERSION}",
  "sha256": "${SHA256}",
  "url": "${BIN_URL}",
  "min_hw": "${HW_REVISION}",
  "flash_parts": "flash_parts.json",
  "usb_flash": "multipart"
}
EOF

echo "Wrote:"
echo "  $OUT_DIR/$ASSET_NAME"
echo "  $OUT_DIR/bootloader.bin"
echo "  $OUT_DIR/partitions.bin"
echo "  $OUT_DIR/boot_app0.bin"
echo "  $OUT_DIR/flash_parts.json"
if [[ "$FACTORY_BUILT" -eq 1 ]]; then
  echo "  $OUT_DIR/$FACTORY_NAME"
fi
echo "  $OUT_DIR/manifest.json"
echo "sha256(app)=${SHA256}"
echo "Attach assets to GitHub Release ${TAG}. USB flash uses flash_parts.json; OTA uses the app .bin."
