#!/usr/bin/env python3
"""Tiny Z21 R-BUS simulator so tools/z21_monitor.py can be tried without hardware.

It answers LAN_GET_SERIAL_NUMBER, stores LAN_SET_BROADCASTFLAGS, and replies to
LAN_RMBUS_GETDATA. With --demo it toggles contact 1 of module 1 every two seconds
for clients that set the R-BUS broadcast flag.
"""

from __future__ import annotations

import argparse
import socket
import struct
import time

HEADER_SERIAL = 0x0010
HEADER_FLAGS = 0x0050
HEADER_GETDATA = 0x0081
HEADER_CHANGED = 0x0080


def dataset(header: int, payload: bytes = b"") -> bytes:
    return struct.pack("<HH", 4 + len(payload), header) + payload


def iter_datasets(packet: bytes):
    offset = 0
    while offset + 4 <= len(packet):
        length, header = struct.unpack_from("<HH", packet, offset)
        if length < 4 or offset + length > len(packet):
            return
        yield header, packet[offset + 4 : offset + length]
        offset += length


def main() -> None:
    parser = argparse.ArgumentParser(description="Simulate a feedback-only Z21 R-BUS device")
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=21105)
    parser.add_argument("--demo", action="store_true", help="toggle module 1 contact 1")
    args = parser.parse_args()

    groups = [bytearray(10), bytearray(10)]
    clients: dict[tuple[str, int], int] = {}
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((args.bind, args.port))
    sock.settimeout(0.2)
    print(f"sim listening on {args.bind}:{args.port}")
    next_toggle = time.monotonic() + 2
    occupied = False

    while True:
        if args.demo and time.monotonic() >= next_toggle:
            occupied = not occupied
            if occupied:
                groups[0][0] |= 0x01
            else:
                groups[0][0] &= ~0x01
            packet = dataset(HEADER_CHANGED, bytes([0]) + bytes(groups[0]))
            for (host, port), flags in list(clients.items()):
                if flags & 0x02:
                    sock.sendto(packet, (host, port))
            print("demo", "belegt" if occupied else "frei")
            next_toggle = time.monotonic() + 2
        try:
            packet, addr = sock.recvfrom(512)
        except socket.timeout:
            continue
        reply = bytearray()
        for header, payload in iter_datasets(packet):
            if header == HEADER_SERIAL:
                reply += dataset(HEADER_SERIAL, struct.pack("<I", 0x4B4E5546))
            elif header == HEADER_FLAGS and len(payload) >= 4:
                clients[addr] = struct.unpack_from("<I", payload)[0]
            elif header == HEADER_GETDATA and payload:
                group = payload[0]
                if group < 2:
                    reply += dataset(HEADER_CHANGED, bytes([group]) + bytes(groups[group]))
        if reply:
            sock.sendto(reply, addr)


if __name__ == "__main__":
    main()
