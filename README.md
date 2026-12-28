# Pebble SOLIX C1000 (`pebble-anker-solix`)

Direct BLE Central watchapp for the **Anker SOLIX C1000** (`A1761` / `B105`) built against the experimental PebbleOS BLE Central & App Crypto APIs ([OrlovSA/PebbleOS `wristla/ble-central`](https://github.com/OrlovSA/PebbleOS/tree/wristla/ble-central)) and the Anker BLE protocol from `bluetooth_rp2_webapp`.

## Supported Watches
- **Pebble Time 2** (`emery` — 200×228 color)
- **Pebble Round 2** (`gabbro` — 260×260 round color, radial battery ring)
- **Pebble 2 Duo** (`flint` — 144×168 monochrome)

> **Firmware requirement:** Requires PebbleOS firmware built from `wristla/ble-central` with `CONFIG_BT_CENTRAL_SCAN=y`, `CONFIG_BT_CENTRAL_CONN=y`, `CONFIG_BT_CENTRAL_GATT=y`, `CONFIG_SERVICE_BLE_CENTRAL=y`, and `CONFIG_SERVICE_APP_CRYPTO=y`.

## Features
- **Direct Watch-to-C1000 BLE Central** (no phone gateway required once configured):
  - Passive BLE advertisement scanner (`0xFF09` + Anker `0xFFFF` manufacturer payload) + direct MAC connect
  - Full P-256 ECDH handshake (`0x0001` → `0x0003` → `0x0029` → `0x0005` → `0x0021` → `0x0022`/`0x0040` → `0x0027`) with **AES-128-GCM** and automatic fallback to **ECIES AES-256-CBC / AES-128-CBC / Account-CBC**
  - Passive button-press pairing prompt when connecting with a newly generated local guest key
  - Merges live `0x0402` push notifications with periodic full `0x0840` telemetry polls
- **Telemetry & Controls**:
  - **Dashboard**: SoC %, remaining runtime, BMS state & temperature (°C/°F), total In/Out W, AC/DC/USB status strip
  - **USB Ports (6)**: Individual state & wattage for USB-C1 (PD1), USB-C2 (PD2), USB-A1, USB-A2, USB-A3, USB-A4
  - **Inverter & Outputs**: AC Inverter ON/OFF (with OFF confirmation), AC output W, AC frequency Hz, Smart AC, adjustable AC shutoff timer (Off–24h), DC/Car output ON/OFF, DC output W, Car power saving, adjustable DC shutoff timer (Off–24h)
  - **Charging & Limits**: Total input W, AC charging speed W, DC/Solar charging speed W, adjustable AC charge limit (100–1300 W in 50 W increments), Ultra-Fast charging toggle, work limits, expansion battery
  - **Display & System**: Display ON/OFF, ambient light bar (Off/Low/Mid/High/SOS), LCD brightness, temp unit, port memory, adjustable device auto-off (Never / 30m–24h) & screen timeout (20s–30m), serial/FW/faults, BLE usage/budget & adjustable poll interval (2–60s)
- **Key Management (Zero Baked-In Secrets)**:
  - No private keys, user IDs, or device MAC addresses are hardcoded in the repository or compiled `.pbw`. Credentials are stored exclusively in watch persistent flash (`persist_write_data`) and phone-side PebbleKit JS storage.
  - **On-watch local key generation**: Automatically generates a fresh hardware-RNG P-256 keypair + guest UUID via `app_crypto_p256_generate` on first connect (or manually under *Keys & Pairing*). Press the physical button on the C1000 once when prompted to authorize the watch.
  - **Pebble phone app settings** (self-contained HTML page, no external hosting): generate a local P-256 keypair + guest UUID, import/export a raw 64-hex P-256 private key + Anker user ID or `anker.json` / `btgw-anker-key-v1` JSON, clear saved credentials, or configure target MAC, poll interval, and temperature unit.

## Building

### With `pebble` CLI (SDK 4.44 + bundled `wristla` jump-table shim)
```bash
pebble build
```
Produces `build/pebble_ble_anker.pbw` containing `emery`, `flint`, and `gabbro` binaries linked against the exact `wristla/ble-central` rev 123 jump-table offsets.

### Directly against a `wristla/ble-central` PebbleOS SDK build (CMake)
```bash
cmake -S cmake/wristla -B build-cmake -G Ninja -DPebbleSDK_DIR=/path/to/PebbleOS/build/sdk/cmake
cmake --build build-cmake
```

### Host Unit Tests
```bash
gcc -std=c99 -Wall -Wextra -Werror -Isrc/c -Isrc/c/crypto \
  test/host_test.c src/c/anker_frame.c src/c/anker_tlv.c src/c/anker_adv.c \
  src/c/anker_c1000.c src/c/crypto/aes.c src/c/crypto/ghash.c \
  src/c/crypto/sha256.c src/c/crypto/anker_crypto.c -o test/host_test && ./test/host_test
```
