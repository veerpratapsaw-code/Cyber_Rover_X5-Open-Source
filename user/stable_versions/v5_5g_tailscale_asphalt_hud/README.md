# CyberRover X5 — Stable Release v5.0 (Hybrid 5G Tailscale UDP + ESP-NOW + Asphalt 9 Tactical Web HUD)

**Lead Architect & Developer:** Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh, Jharkhand, India  
**Release Status:** Field-Verified Live (2.4 GHz Local ESP-NOW + 5G Tailscale Internet Teleop)  
**Git Tag:** `v5.0-stable-5g-asphalt-hud`  
**Date:** December 2026

---

## 1. What's New in v5.0

1. **Dual-Transport Teleoperation (`Mode [1]` Local ESP-NOW + `Mode [2]` 5G Tailscale UDP):**
   * **Mode `[1]` Local ESP-NOW (`0 ms`–`15 ms` RTT):** Direct USB Dongle (`921600` baud, `200 Hz` loop, `2 ms` min-gap burst).
   * **Mode `[2]` 5G Tailscale UDP (`150`–`250 ms` RTT anywhere):** Streams `8`-byte control packets from Windows PC → Tailscale WireGuard UDP (`port 5005`) → Rover 5G Android Phone (`Termux` + `termux-usb` + `otg_bridge.c`) → Rover ESP32 `921600` baud `Serial0` OTG bridge.
2. **Asphalt 9–Inspired Sleek Web Cockpit HUD (`cockpit_hud.html`):**
   * **Top-Center:** Inverted sharp trapezoid speed bar + integrated `G1`–`G9` gear selector and digital speedo (`0.0` km/h when offline).
   * **Top-Right:** Battery Voltage (`0.00V` strictly when offline—zero imaginary `12.40V` defaults), crimson Online & Moving mission timers (`ON MM:SS` | `MOVE MM:SS.d`), `ACK` status, Control RTT latency, and live VDO.Ninja WebRTC video latency (`postMessage` `getStats`).
   * **Bottom-Left (`IL`):** Left Motor current (`0.00 A` offline) rendered in a real-time **trapezium SVG graph** + trapezium fill bar.
   * **Bottom-Right (`IR`):** Right Motor current (`0.00 A` offline) rendered as a **90-degree rotated vertical bar graph** (`0–15 A`).
   * **Bottom-Center:** Fixed-width monochrome Black & White toggle dock (`LOAD`, `VP8/H264`, `500K/1000K`, `STATS`, `ROT`, `LED`, `HORN`, `POLICE`, `REV`, `FULL`) with zero size shift on click.
3. **True Duty-Averaged Motor Current & Zero-Default Telemetry (`07_v4_esp32_espnow_rover_rx.ino`):**
   * Fixed misleading identical motor current across Gears `1`–`9` by upgrading `readDriverCurrentAmps()` from single-sample `analogReadMilliVolts()` to **`400 µs` multi-cycle PWM averaging** (~4 full `10 kHz` cycles) plus `failsafeActive` clamp to `0.0f`.
   * Initialized `latestBatteryMv = 0` with `< 1500 mV` floating-noise clamp and OTG priority lock (`850 ms` OTG failsafe timeout, `50 Hz` `STAT:` telemetry output).

---

## 2. Folder Layout

```text
v5_5g_tailscale_asphalt_hud/
├── README.md
├── LAUNCH_COCKPIT.bat
├── firmware/
│   ├── 06_v4_esp32_espnow_tx_dongle/
│   │   └── 06_v4_esp32_espnow_tx_dongle.ino
│   ├── 07_v4_esp32_espnow_rover_rx/
│   │   └── 07_v4_esp32_espnow_rover_rx.ino
│   └── 08_5g_phone_otg_bridge/
│       ├── otg_bridge.c
│       ├── start_5g_bridge.sh
│       └── README_5G_SETUP.md
├── pc_cockpit/
│   ├── pc_ground_station_cockpit.py
│   └── cockpit_hud.html
└── wiring/
    └── V4_ESPNOW_ZERO_PCB_MASTER_BLUEPRINT.txt
```

---

## 3. Quick Launch Guide

1. **Flash ESP32 Hardware (One Time):**
   * Flash [`06_v4_esp32_espnow_tx_dongle.ino`](firmware/06_v4_esp32_espnow_tx_dongle/06_v4_esp32_espnow_tx_dongle.ino) onto the 38-pin Ground Station Dongle.
   * Flash [`07_v4_esp32_espnow_rover_rx.ino`](firmware/07_v4_esp32_espnow_rover_rx/07_v4_esp32_espnow_rover_rx.ino) onto the 30-pin Rover Supervisor (`ESP32 Dev Module`).
2. **Phone 5G + Camera (for 5G mode):**
   * Run `start_5g_bridge.sh` (or `CyberRover5G.sh` Termux widget) with OTG plugged into the Rover ESP32 and Tailscale active.
   * Open low-latency VDO.Ninja push URL in Chrome:
     `https://vdo.ninja/?push=cyberrover5&lowlatency&quality=2&maxframerate=30&outboundvideobitrate=500&audiodevice=0&facing=rear&autostart`
3. **PC Ground Station:**
   * Double-click `LAUNCH_COCKPIT.bat` (or run `python pc_cockpit/pc_ground_station_cockpit.py`), select `[1]` Local ESP-NOW or `[2]` 5G Tailscale UDP, and drive with Cosmic Byte Ares or Keyboard.
