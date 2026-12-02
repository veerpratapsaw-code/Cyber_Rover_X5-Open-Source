# 🛰️ CYBERROVER X5 — STABLE RELEASES DIRECTORY

This directory houses the fully verified, field-tested stable releases of the CyberRover X5 teleoperation systems:

---

## 📂 AVAILABLE STABLE ARCHITECTURES

### 📁 `v1_espnow_dongle_teleop/` (Release 1.0 - October 2026)
* **Architecture**: 3-MCU Distributed Topology
  * **Transmitter**: ESP32 DevKit USB Dongle connected to Laptop.
  * **Link**: ESP-NOW (2.4 GHz Wi-Fi protocol, Channel 1).
  * **Rover Receiver**: ESP32-S3 Bridge Node.
  * **Rover Powertrain**: STM32F103C8T6 Blue Pill Motor Supervisor.
* **Control**: Python PC Gamepad/Keyboard Cockpit.

---

### 📁 `v2_handheld_remote_teleop/` (Release 2.0 - October 2026)
* **Architecture**: 4-MCU Standalone Handheld Remote Controller
  * **Transmitter Carrier**: STM32F103C8T6 Blue Pill handling dual joysticks, 3x rotary pots, digital switches, buzzer/haptic alerts, and 1.3" I2C OLED HUD.
  * **Transmitter Gateway**: ESP32 DevKit handling high-speed ESP-NOW broadcast.
  * **Rover Receiver**: ESP32-S3 Bridge Node receiving ESP-NOW and relaying via UART.
  * **Rover Powertrain**: STM32F103C8T6 Blue Pill controlling dual BTS7960 drivers.
* **Chassis**: Handcrafted 2mm MDF + 6mm plywood internal post wooden transmitter case.

---

### 📁 `v4_espnow_direct_teleop/` (Release 4.5 - November 2026)
* **Architecture**: 2-MCU Zero-Latency Direct ESP-NOW + Unified VDO.Ninja Sunlight Web Cockpit
  * **Transmitter**: 38-Pin USB Type-C ESP32 Dongle (`921600` baud, `25 Hz` keepalive, `250 ms` fast broadcast recovery, `portMUX` thread-safe RX).
  * **Link**: ESP-NOW (2.4 GHz, Channel 1, `WIFI_PS_NONE`).
  * **Rover Receiver & Powertrain**: 30-Pin Micro-USB ESP32 DevKit V1 driving dual BTS7960 43A H-bridges (`0 ms` direct drive + `15 ms` polarity-flip guard, `650 ms` failsafe, brownout flag `0x04`), calibrated `5.422f` `GPIO 36` battery sense, `GPIO 19` PWM LED headlights, and `GPIO 18` multi-tone buzzer with `0.00 V` detach silence.
* **Control & FPV**: `200+ Hz` event-driven Windows PC Cockpit with Cosmic Byte Ares Tri-Mode + auto-launched fullscreen **VDO.Ninja + Sunlight High-Contrast Web HUD** (`http://127.0.0.1:8050`) and USB unplug auto-quit.

---

### 📁 `v5_5g_tailscale_asphalt_hud/` (Release 5.0 - December 2026) — LATEST STABLE
* **Architecture**: Hybrid 2.4 GHz Direct ESP-NOW + Global 5G Tailscale UDP-to-OTG + Asphalt 9 Web HUD
  * **Dual Transport Cockpit**: Supports `[1]` Local ESP-NOW USB Dongle (`921600` baud, `200+ Hz`) AND `[2]` 5G Internet Tailscale UDP (`150`–`250 ms` RTT via non-rooted Termux `termux-usb` + `otg_bridge.c`).
  * **Rover Receiver & Powertrain**: 30-Pin ESP32 DevKit V1 (`07_v4`) with OTG priority lock (`850 ms` failsafe), `50 Hz` `STAT:` telemetry, `400 µs` multi-cycle PWM-averaged motor current (`IL`/`IR`), `0.00V` disconnected/zero-default telemetry, calibrated `5.422f` VBAT sense, brownout detection, LED headlights, and multi-tone buzzer with `0.00V` detach.
  * **FPV Web HUD**: Asphalt 9–style HUD (`cockpit_hud.html`) featuring sharp top trapezoid speed bar & gear plate, crimson `ON` / `MOVE` mission timer strip, `0.00V` battery readout, Control RTT + VDO.Ninja `postMessage` Video Latency, trapezium `IL` graph, 90° vertical `IR` bar graph, and monochrome B&W fixed-width toggle dock.

---

## 🧪 ACTIVE DEVELOPMENT WORKSPACE

* **Next Stage Upgrades (Phase 2 Dual-Band NRF24/LoRa Handheld Remote, 2D LiDAR & USB-C OTG Relay):**
  * Located in: [`user/development/firmware/`](file:///c:/Users/sanjay/Desktop/Folders/Programs/cyber_rover/cyberrover%20X5/user/development/firmware)
  * Latest verified snapshot promoted to `user/stable_versions/v5_5g_tailscale_asphalt_hud/`.


