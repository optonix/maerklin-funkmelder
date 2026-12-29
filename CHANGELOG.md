# Changelog

## v0.2.6 — 2025-12-29

### Fixed

- **ESP8266 ESP-NOW unicast:** Restore the v0.1.2 pairing (`ESP_NOW_ROLE_CONTROLLER` + fresh `ESP_NOW_ROLE_SLAVE` peer per send). v0.2.x kept COMBO peers without re-adding them; the send callback then reported failure even when `esp_now_send` returned OK, so nodes never got past channel lock.
- **Broadcast fallback:** If unicast fails while beacons are still heard, nodes send Occupancy/Info/Heartbeat as broadcast and stay on the locked channel; the gateway logs `Knoten sendet Broadcast-Fallback`.

### Added

- Node serial `air:` debug lines (compile-time `FUNKMELDER_NODE_AIR_DEBUG` on the node env).
- Heartbeat desync: MAC-derived 0–3 s boot offset and ±10 % jitter on each interval after a sent packet.