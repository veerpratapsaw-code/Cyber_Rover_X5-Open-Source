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

## 🧪 ACTIVE DEVELOPMENT WORKSPACE

* **Version 3.0 (NRF24 Ground Station Teleop)**:
  * Currently in active testing and bench stabilization.
  * Located in: [`user/development/firmware/`](file:///c:/Users/sanjay/Desktop/Folders/Programs/cyber_rover/cyberrover%20X5/user/development/firmware)
  * Once fully stabilized and field-verified, it will be promoted to `user/stable_versions/v3_nrf24_ground_station_teleop/`.


