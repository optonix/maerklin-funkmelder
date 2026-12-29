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
# Arduino-ESP32 3 / PlatformIO 8 ships esptool v5 as a binary named esptool.
if [[ -x "${PACKAGES}/tool-esptool/esptool" ]]; then
  ESPTOOL="${PACKAGES}/tool-esptool/esptool"
  ESPTOOL_MERGE=(merge-bin)
elif [[ -f "${PACKAGES}/tool-esptoolpy/esptool.py" ]]; then
  ESPTOOL="${PACKAGES}/tool-esptoolpy/esptool.py"
  ESPTOOL_MERGE=(merge_bin)
else
  ESPTOOL=""
  ESPTOOL_MERGE=()
fi
BOOT_APP0="${PACKAGES}/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
NODE_BIN="${ROOT}/.pio/build/node/firmware.bin"
OUT="${ROOT}/dist"
mkdir -p "${OUT}"

package_gateway() {
  local env="$1" mode="$2" freq="$3" prefix="$4"
  local app="${ROOT}/.pio/build/${env}/firmware.bin"
  local boot="${ROOT}/.pio/build/${env}/bootloader.bin"
  local part="${ROOT}/.pio/build/${env}/partitions.bin"
  local ota="${OUT}/${prefix}-ota.bin"
  local full="${OUT}/${prefix}-full.bin"
  for need in "${app}" "${boot}" "${part}"; do
    if [[ ! -f "${need}" ]]; then
      echo "missing ${need}" >&2
      exit 1
    fi
  done
  cp "${app}" "${ota}"
  local esptool_cmd=("${ESPTOOL}")
  if [[ "${ESPTOOL}" == *.py ]]; then
    esptool_cmd=(python3 "${ESPTOOL}")
  fi
  "${esptool_cmd[@]}" --chip esp32 "${ESPTOOL_MERGE[@]}" \
    --flash-mode "${mode}" \
    --flash-freq "${freq}" \
    --flash-size 4MB \
    --target-offset 0x0 \
    --output "${full}" \
    0x1000 "${boot}" \
    0x8000 "${part}" \
    0xe000 "${BOOT_APP0}" \
    0x10000 "${app}"
  python3 - "${boot}" "${part}" "${BOOT_APP0}" "${app}" "${full}" "${prefix}" <<'PY'
import sys
from pathlib import Path
boot, part, app0, app, full = [Path(p).read_bytes() for p in sys.argv[1:6]]
name = sys.argv[6]
checks = (
    (0x0, b"\xff" * 16, "leading pad"),
    (0x1000, boot[:8], "bootloader"),
    (0x8000, part[:8], "partition table"),
    (0xE000, app0[:8], "boot_app0"),
    (0x10000, app[:8], "application"),
)
for offset, expect, label in checks:
    got = full[offset : offset + len(expect)]
    if got != expect:
        raise SystemExit(f"{name} {label} mismatch at {offset:#x}")
if full[0x1000] != 0xE9 or full[0x10000] != 0xE9:
    raise SystemExit(f"{name} image magic missing")
print(f"ok {name} factory {len(full)} bytes at 0x0 ({sys.argv[2] and ''})")
PY
}

if [[ -z "${ESPTOOL}" || ! -e "${ESPTOOL}" || ! -f "${BOOT_APP0}" || ! -f "${NODE_BIN}" ]]; then
  echo "missing esptool, boot_app0, or node firmware" >&2
  echo "run: FW_VERSION=${TAG} pio run -e node -e gateway_esp32dev -e gateway" >&2
  exit 1
fi

cp "${NODE_BIN}" "${OUT}/funkmelder-node-${TAG}.bin"
# WT32-ETH01: PlatformIO writes the image header as DIO / 80 MHz.
package_gateway gateway dio 80m "funkmelder-gateway-${TAG}"
# ESP32-DevKitC: DIO / 40 MHz, same flash map.
package_gateway gateway_esp32dev dio 40m "funkmelder-gateway-esp32dev-${TAG}"

(
  cd "${OUT}"
  sha256sum \
    "funkmelder-node-${TAG}.bin" \
    "funkmelder-gateway-${TAG}-ota.bin" \
    "funkmelder-gateway-${TAG}-full.bin" \
    "funkmelder-gateway-esp32dev-${TAG}-ota.bin" \
    "funkmelder-gateway-esp32dev-${TAG}-full.bin" \
    > SHA256SUMS.txt
)

echo "wrote ${OUT}"
