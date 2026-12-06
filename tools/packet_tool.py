#!/usr/bin/env python3
"""Encode or decode a Funkmelder ESP-NOW frame (protocol version 1).

The CRC is CRC-16/CCITT-FALSE, the same polynomial as lib/funkmelder.
Example:
  python3 tools/packet_tool.py encode --mac 18:fe:34:00:00:01 --seq 1 --mask 1
"""

from __future__ import annotations

import argparse
import binascii
import struct


def crc16_ccitt_false(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def parse_mac(text: str) -> bytes:
    parts = text.replace("-", ":").split(":")
    if len(parts) != 6:
        raise SystemExit("MAC must have 6 bytes")
    return bytes(int(part, 16) for part in parts)


def encode(args: argparse.Namespace) -> bytes:
    body = struct.pack(
        "<BBBB6sHBBBBHI",
        0xA5,
        0x5A,
        1,
        args.type,
        parse_mac(args.mac),
        args.seq,
        args.channels,
        0,
        args.mask,
        args.channel,
        args.vcc,
        args.uptime,
    )
    return body + struct.pack("<H", crc16_ccitt_false(body))


def decode(blob: bytes) -> None:
    if len(blob) != 24:
        raise SystemExit(f"expected 24 bytes, got {len(blob)}")
    if crc16_ccitt_false(blob[:22]) != struct.unpack_from("<H", blob, 22)[0]:
        raise SystemExit("CRC mismatch")
    magic0, magic1, version, ptype, mac, seq, channels, flags, mask, channel, vcc, uptime = struct.unpack(
        "<BBBB6sHBBBBHI", blob[:22]
    )
    if (magic0, magic1, version) != (0xA5, 0x5A, 1):
        raise SystemExit("bad magic or version")
    mac_text = ":".join(f"{b:02X}" for b in mac)
    print(
        f"type={ptype} mac={mac_text} seq={seq} channels={channels} flags={flags:#x} "
        f"mask={mask:#04x} wifi={channel} vcc_mv={vcc} uptime_ms={uptime}"
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Funkmelder radio frame tool")
    sub = parser.add_subparsers(dest="cmd", required=True)
    enc = sub.add_parser("encode")
    enc.add_argument("--mac", required=True)
    enc.add_argument("--seq", type=int, default=1)
    enc.add_argument("--channels", type=int, default=4)
    enc.add_argument("--mask", type=lambda s: int(s, 0), default=0)
    enc.add_argument("--channel", type=int, default=1)
    enc.add_argument("--vcc", type=int, default=3300)
    enc.add_argument("--uptime", type=int, default=0)
    enc.add_argument("--type", type=int, default=1, help="1 occupancy, 2 heartbeat, 3 enter-config")
    dec = sub.add_parser("decode")
    dec.add_argument("hex", help="hex bytes, spaces optional")
    args = parser.parse_args()
    if args.cmd == "encode":
        print(binascii.hexlify(encode(args)).decode())
    else:
        decode(binascii.unhexlify(args.hex.replace(" ", "")))


if __name__ == "__main__":
    main()
