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

### 📁 `v4_espnow_direct_teleop/` (Release 4.4 - November 2026)
* **Architecture**: 2-MCU Zero-Latency Direct ESP-NOW Topology
  * **Transmitter**: 38-Pin USB Type-C ESP32 Dongle (`921600` baud, zero-hold telemetry, fresh-frame burst drain).
  * **Link**: ESP-NOW (2.4 GHz, Channel 1, `WIFI_PS_NONE`).
  * **Rover Receiver & Powertrain**: 30-Pin Micro-USB ESP32 DevKit V1 driving dual BTS7960 43A H-bridges (`0 ms` direct drive + `15 ms` polarity-flip guard), `GPIO 19` PWM LED headlights (6 modes), and `GPIO 18` 12V passive buzzer synthesizer (5 horn/siren modes).
* **Control**: `200+ Hz` event-driven Windows PC Cockpit with Cosmic Byte Ares Tri-Mode (`5%` deadzone, exact proportional inner-wheel slowdown steering) and zero-latch Keyboard fallback.

---

## 🧪 ACTIVE DEVELOPMENT WORKSPACE

* **Next Stage Upgrades (VDO.Ninja FPV Video + 60 FPS Graphical Dashboard + 4G/5G Phone OTG)**:
  * Located in: [`user/development/firmware/`](file:///c:/Users/sanjay/Desktop/Folders/Programs/cyber_rover/cyberrover%20X5/user/development/firmware)
  * Latest verified snapshot promoted to `user/stable_versions/v4_espnow_direct_teleop/`.


