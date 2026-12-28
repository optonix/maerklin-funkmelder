#!/usr/bin/env python3
"""Serve the gateway page with sample data so it can be screenshotted."""

import json
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PAGE = (ROOT / "firmware" / "gateway" / "ui" / "index.html").read_bytes()

SNAPSHOT = {
    "gateway_channel": 6,
    "learn": True,
    "learn_remaining_ms": 482000,
    "firmware": "dev",
    "board": "esp32dev",
    "ip": "192.168.1.50",
    "ssid": "Anlage",
    "z21_port": 21105,
    "z21_clients": 1,
    "password_set": True,
    "nodes": [
        {"mac": "AA:BB:CC:DD:EE:01", "name": "Ostausfahrt", "note": "Gleis 1, Bahnhof",
         "fw": "dev", "base": 1, "channels": 1, "mask": 1, "rssi": -61, "gaps": 0,
         "vcc_mv": 3280, "wifi_channel": 6, "age_ms": 4000, "learned_age_ms": 0, "health": "ok"},
        {"mac": "AA:BB:CC:DD:EE:02", "name": "Schatten 3", "note": "Schattenbahnhof",
         "fw": "dev", "base": 2, "channels": 2, "mask": 2, "rssi": -74, "gaps": 0,
         "vcc_mv": 3110, "wifi_channel": 6, "age_ms": 9000, "learned_age_ms": 120000, "health": "ok"},
        {"mac": "AA:BB:CC:DD:EE:03", "name": "Weiche 12", "note": "Gleis 4",
         "fw": "dev", "base": 8, "channels": 1, "mask": 0, "rssi": -88, "gaps": 3,
         "vcc_mv": 2940, "wifi_channel": 6, "age_ms": 180000, "learned_age_ms": 0, "health": "gaps"},
        {"mac": "AA:BB:CC:DD:EE:04", "name": "Abstellgleis", "note": "",
         "fw": "", "base": 12, "channels": 1, "mask": 0, "rssi": -81, "gaps": 0,
         "vcc_mv": 0, "wifi_channel": 6, "age_ms": 400000, "learned_age_ms": 0, "health": "stale"},
    ],
    "candidates": [
        {"mac": "AA:BB:CC:DD:EE:09", "rssi": -69, "channel": 6, "age_ms": 5000},
    ],
}

FIRMWARE = {
    "gateway_version": "dev",
    "board": "esp32dev",
    "target_version": "v0.1.3",
    "image_ready": True,
    "busy": False,
    "nodes": [
        {"mac": "AA:BB:CC:DD:EE:01", "name": "Ostausfahrt", "fw": "dev", "status": "update-available"},
        {"mac": "AA:BB:CC:DD:EE:02", "name": "Schatten 3", "fw": "v0.1.3", "status": "up-to-date"},
        {"mac": "AA:BB:CC:DD:EE:03", "name": "Weiche 12", "fw": "v0.1.2", "status": "queued"},
        {"mac": "AA:BB:CC:DD:EE:04", "name": "Abstellgleis", "fw": "", "status": "unknown"},
    ],
}


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/api/firmware"):
            body = json.dumps(FIRMWARE).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path.startswith("/api/snapshot") or self.path.startswith("/api/nodes"):
            body = json.dumps(SNAPSHOT).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path.startswith("/api/export"):
            body = b'{"version":1,"nodes":[]}'
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
            return
        preview = dict(SNAPSHOT)
        preview["firmwareStatus"] = FIRMWARE
        injected = PAGE.replace(
            b"<script>",
            b"<script>window.__PREVIEW = " + json.dumps(preview).encode() + b";</script><script>",
            1,
        )
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.end_headers()
        self.wfile.write(injected)

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        self.rfile.read(length)
        body = b'{"ok":true,"token":"preview"}'
        if self.path.startswith("/api/check"):
            body = b'{"ok":true}'
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        return


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", 8765), Handler).serve_forever()
