#!/usr/bin/env bash
# Compile the PoolMan Arduino sketch for ESP32-S3.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FQBN='esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,UploadSpeed=921600'
arduino-cli compile \
  --fqbn "$FQBN" \
  --libraries "$ROOT/libraries" \
  --warnings default \
  "$ROOT/PoolMan"
