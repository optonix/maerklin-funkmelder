#!/usr/bin/env bash
# Collect the PlatformIO images for one release tag.
# Offsets match PlatformIO's ESP32 Arduino upload for the wt32-eth01 env
# (espressif32 builder: bootloader 0x1000, partitions 0x8000, boot_app0 0xe000,
# app 0x10000). --target-offset 0x0 pads the gap in front of the bootloader so
# the factory image is written at address 0.
set -euo pipefail

TAG="${1:-${FW_VERSION:-}}"
if [[ -z "${TAG}" ]]; then
  echo "usage: $0 <tag>" >&2
  exit 1
fi

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PACKAGES="${PLATFORMIO_CORE_DIR:-${HOME}/.platformio}/packages"
ESPTOOL="${PACKAGES}/tool-esptoolpy/esptool.py"
BOOT_APP0="${PACKAGES}/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
NODE_BIN="${ROOT}/.pio/build/node/firmware.bin"
GW_APP="${ROOT}/.pio/build/gateway/firmware.bin"
GW_BOOT="${ROOT}/.pio/build/gateway/bootloader.bin"
GW_PART="${ROOT}/.pio/build/gateway/partitions.bin"
OUT="${ROOT}/dist"

for need in "${ESPTOOL}" "${BOOT_APP0}" "${NODE_BIN}" "${GW_APP}" "${GW_BOOT}" "${GW_PART}"; do
  if [[ ! -f "${need}" ]]; then
    echo "missing ${need}" >&2
    echo "run: FW_VERSION=${TAG} pio run -e node -e gateway" >&2
    exit 1
  fi
done

mkdir -p "${OUT}"
NODE_OUT="${OUT}/funkmelder-node-${TAG}.bin"
OTA_OUT="${OUT}/funkmelder-gateway-${TAG}-ota.bin"
FULL_OUT="${OUT}/funkmelder-gateway-${TAG}-full.bin"

cp "${NODE_BIN}" "${NODE_OUT}"
cp "${GW_APP}" "${OTA_OUT}"

python3 "${ESPTOOL}" --chip esp32 merge_bin \
  --flash_mode dio \
  --flash_freq 80m \
  --flash_size 4MB \
  --target-offset 0x0 \
  --output "${FULL_OUT}" \
  0x1000 "${GW_BOOT}" \
  0x8000 "${GW_PART}" \
  0xe000 "${BOOT_APP0}" \
  0x10000 "${GW_APP}"

(
  cd "${OUT}"
  sha256sum \
    "funkmelder-node-${TAG}.bin" \
    "funkmelder-gateway-${TAG}-ota.bin" \
    "funkmelder-gateway-${TAG}-full.bin" \
    > SHA256SUMS.txt
)

python3 - "${GW_BOOT}" "${GW_PART}" "${BOOT_APP0}" "${GW_APP}" "${FULL_OUT}" <<'PY'
import sys
from pathlib import Path

boot, part, app0, app, full = [Path(p).read_bytes() for p in sys.argv[1:]]
checks = (
    (0x0, b"\xff" * 16, "leading pad"),
    (0x1000, boot[:8], "bootloader"),
    (0x8000, part[:8], "partition table"),
    (0xE000, app0[:8], "boot_app0"),
    (0x10000, app[:8], "application"),
)
for offset, expect, name in checks:
    got = full[offset : offset + len(expect)]
    if got != expect:
        raise SystemExit(f"{name} mismatch at {offset:#x}: {got.hex()} != {expect.hex()}")
    print(f"ok {name} at {offset:#x}")
if full[0x1000] != 0xE9 or full[0x10000] != 0xE9:
    raise SystemExit("ESP image magic missing")
print(f"factory image {len(full)} bytes, flash at 0x0")
PY

echo "wrote ${OUT}"
