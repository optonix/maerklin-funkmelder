#!/usr/bin/env python3
"""Talk to the Funkmelder gateway as a Z21 LAN client and print R-BUS feedback.

The gateway is feedback-only. This tool subscribes to R-BUS broadcasts
(flag 0x00000002), polls both groups, and prints contact changes.
"""

from __future__ import annotations

import argparse
import socket
import struct
import time

RBUS_FLAG = 0x00000002
HEADER_GETDATA = 0x0081
HEADER_CHANGED = 0x0080
HEADER_FLAGS = 0x0050
HEADER_SERIAL = 0x0010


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


def contacts(group: int, status: bytes):
    found = []
    for module_index, byte in enumerate(status[:10]):
        module = group * 10 + module_index + 1
        for bit in range(8):
            if byte & (1 << bit):
                found.append((module, bit + 1, (module - 1) * 8 + bit + 1))
    return found


def main() -> None:
    parser = argparse.ArgumentParser(description="Show Z21 R-BUS feedback from a Funkmelder gateway")
    parser.add_argument("--host", default="192.168.1.50")
    parser.add_argument("--port", type=int, default=21105)
    args = parser.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(0.5)
    sock.sendto(dataset(HEADER_SERIAL), (args.host, args.port))
    sock.sendto(dataset(HEADER_FLAGS, struct.pack("<I", RBUS_FLAG)), (args.host, args.port))
    for group in (0, 1):
        sock.sendto(dataset(HEADER_GETDATA, bytes([group])), (args.host, args.port))

    seen = {}
    next_keepalive = time.monotonic() + 25
    print(f"listening for R-BUS feedback from {args.host}:{args.port}")
    while True:
        try:
            packet, _addr = sock.recvfrom(512)
        except socket.timeout:
            if time.monotonic() >= next_keepalive:
                sock.sendto(dataset(HEADER_FLAGS, struct.pack("<I", RBUS_FLAG)), (args.host, args.port))
                next_keepalive = time.monotonic() + 25
            continue
        for header, payload in iter_datasets(packet):
            if header != HEADER_CHANGED or len(payload) < 11:
                continue
            group = payload[0]
            status = payload[1:11]
            for module, contact, address in contacts(group, status):
                key = (module, contact)
                if seen.get(key) is True:
                    continue
                seen[key] = True
                print(f"belegt  Modul {module:2d} Kontakt {contact}  Adresse {address}")
            for module_index in range(10):
                module = group * 10 + module_index + 1
                byte = status[module_index]
                for bit in range(8):
                    key = (module, bit + 1)
                    if seen.get(key) is True and (byte & (1 << bit)) == 0:
                        seen[key] = False
                        address = (module - 1) * 8 + bit + 1
                        print(f"frei    Modul {module:2d} Kontakt {bit + 1}  Adresse {address}")


if __name__ == "__main__":
    main()
