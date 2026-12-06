#!/usr/bin/env python3
"""Ask the gateway to summon one node into its configuration portal.

The installation secret stays on the gateway. This tool only calls the REST
endpoint on the home WiFi; the gateway signs the ESP-NOW command.
"""

from __future__ import annotations

import argparse
import urllib.error
import json
import urllib.parse
import urllib.request


def main() -> None:
    parser = argparse.ArgumentParser(description="Summon a Funkmelder node into config/OTA mode")
    parser.add_argument("--host", required=True, help="gateway IP on the home WiFi")
    parser.add_argument("--port", type=int, default=80)
    parser.add_argument("--mac", required=True, help="node STA MAC, aa:bb:cc:dd:ee:ff")
    parser.add_argument("--channels", type=int, help="set active inputs 1..4 instead of opening the portal")
    parser.add_argument("--password", help="admin password from the gateway setup")
    args = parser.parse_args()
    headers = {}
    if args.password:
        login = urllib.request.Request(
            f"http://{args.host}:{args.port}/api/login",
            data=urllib.parse.urlencode({"password": args.password}).encode(),
            method="POST",
        )
        with urllib.request.urlopen(login, timeout=5) as response:
            payload = json.loads(response.read().decode())
        headers["X-Token"] = payload["token"]
    path = "/api/channels" if args.channels else "/api/config"
    fields = {"mac": args.mac}
    if args.channels:
        fields["channels"] = str(args.channels)
    body = urllib.parse.urlencode(fields).encode()
    request = urllib.request.Request(
        f"http://{args.host}:{args.port}{path}",
        data=body,
        method="POST",
        headers=headers,
    )
    try:
        with urllib.request.urlopen(request, timeout=5) as response:
            print(response.status, response.read().decode("utf-8", "replace"))
    except urllib.error.HTTPError as exc:
        raise SystemExit(f"{exc.code} {exc.read().decode('utf-8', 'replace')}") from exc


if __name__ == "__main__":
    main()
