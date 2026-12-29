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
    "secret_is_default": False,
    "secret_set": True,
    "rollover_ready": True,
    "rollover_active": True,
    "adopt": True,
    "adopt_remaining_ms": 482000,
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

LOGS = {
    "config": {"mode": "compact", "melder_debug": True, "melder_debug_remaining_ms": 780000, "latest_seq": 42},
    "entries": [
        {"seq": 38, "uptime_ms": 182400, "source": "gateway", "mac": None, "category": "system", "level": "info", "message": "Gateway gestartet"},
        {"seq": 39, "uptime_ms": 183050, "source": "node", "mac": "84:F3:EB:99:EA:51", "category": "learn", "level": "info", "message": "Probe"},
        {"seq": 40, "uptime_ms": 183120, "source": "node", "mac": "84:F3:EB:99:EA:51", "category": "firmware", "level": "info", "message": "v0.2.0"},
        {"seq": 41, "uptime_ms": 183125, "source": "node", "mac": "84:F3:EB:99:EA:51", "category": "occupancy", "level": "info", "message": "Heartbeat"},
        {"seq": 42, "uptime_ms": 184800, "source": "gateway", "mac": None, "category": "espnow", "level": "warn", "message": "esp_now_send 84:F3:EB:99:EA:51 FAIL"},
    ],
}

FIRMWARE = {
    "gateway_version": "dev",
    "board": "esp32dev",
    "target_version": "v0.1.3",
    "image_ready": True,
    "busy": False,
    "fleet_stop": "",
    "nodes": [
        {"mac": "AA:BB:CC:DD:EE:01", "name": "Ostausfahrt", "fw": "dev", "status": "update-available"},
        {"mac": "AA:BB:CC:DD:EE:02", "name": "Schatten 3", "fw": "v0.1.3", "status": "up-to-date"},
        {"mac": "AA:BB:CC:DD:EE:03", "name": "Weiche 12", "fw": "v0.1.2", "status": "queued"},
        {"mac": "AA:BB:CC:DD:EE:04", "name": "Abstellgleis", "fw": "", "status": "version-unknown"},
        {
            "mac": "84:F3:EB:99:EA:51",
            "name": "nEA51",
            "fw": "v0.3.1",
            "status": "done",
            "ota_phase": "success",
            "ota_result": "success",
            "finished_age_ms": 120000,
            "duration_ms": 37000,
            "result_version": "v0.3.1",
            "ota_detail": "Aktualisiert auf v0.3.1 · Dauer 37s",
        },
    ],
}


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.startswith("/api/key"):
            body = json.dumps({
                "secret_is_default": False,
                "rollover_ready": True,
                "rollover_active": True,
                "nodes": [
                    {"mac": "AA:BB:CC:DD:EE:01", "name": "Ostausfahrt", "state": "switched", "retries": 1},
                    {"mac": "AA:BB:CC:DD:EE:02", "name": "Schatten 3", "state": "offline", "retries": 4},
                ],
            }).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path.startswith("/api/firmware"):
            body = json.dumps(FIRMWARE).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(body)
            return
        if self.path.startswith("/api/logs"):
            body = json.dumps(LOGS).encode()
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
        if self.path.startswith("/api/logs"):
            body = json.dumps(LOGS["config"]).encode()
        if self.path.startswith("/api/firmware/gateway/github") or self.path.startswith(
            "/api/firmware/node/github"
        ):
            lines = [
                b'{"phase":"connecting"}\n',
                b'{"phase":"downloading","bytes":65536,"total":1124544}\n',
                b'{"phase":"flashing"}\n',
                b'{"phase":"done","version":"v0.1.3"}\n',
            ]
            self.send_response(200)
            self.send_header("Content-Type", "application/x-ndjson")
            self.end_headers()
            for line in lines:
                self.wfile.write(line)
            return
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        return


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", 8765), Handler).serve_forever()
