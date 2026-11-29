# 🛠️ CYBERROVER X5 — ACTIVE DEVELOPMENT & BENCH TEST LAB

This directory contains the testing suites, diagnostic benches, and development firmware used during prototyping and component validation.

---

## 📂 DIRECTORY BREAKDOWN

### 📁 `hardware_bench_tests/`
Contains **11 isolated hardware diagnostic test sketches** (01 to 11) for validating every sensor, display, RF module, and motor driver before vehicle assembly:
* **01 to 07**: Handheld Remote Controller bench tests (Joysticks, Pots, Switches, OLED HUD, Buzzer/Haptic, NRF24).
* **08 to 10**: Rover Chassis bench tests (STM32 NRF24 receiver, ESP32-S3 legacy test, Dual BTS7960 powertrain).
* **11**: USB Ground Station transmitter diagnostic test (ESP32 DevKit + NRF24L01).

### 📁 `unit_tests/`
Host automated C++17 unit test harness (`unit_tests.cpp`). Runs **289 production verification assertions** (100% pass rate) covering:
* Protocol memory layout & CRC-8 integrity.
* Median filtering & 35ms debouncing algorithms.
* Watchdog safety clamps & dead-man failsafe timeout bounds.
* BTS7960 dynamic slew-rate limiters.

### 📁 `firmware/`
Active Version 3.0 (NRF24 Ground Station Teleoperation) development suite:
* `01_esp32_nrf24_tx_dongle/` — Ground station transmitter firmware (NodeMCU-32S + NRF24L01+PA+LNA).
* `02_stm32_nrf24_rover_rx/` — Unified vehicle receiver & dual BTS7960 motor supervisor for STM32 Blue Pill.
* `03_pc_cockpit/` — High-cadence 90 Hz Python teleoperation cockpit (pc_ground_station_cockpit.py).
* `04_wiring_and_pinouts/` — Master wiring blueprints and pinout maps for both TX and RX nodes.
* `LAUNCH_COCKPIT.bat` — 1-click launcher for the V3 cockpit.

### 📁 `scratch/`
Development scratchpad scripts, UI mockups, and experimental python utilities.

---

> [!NOTE]
> For complete, field-tested stable teleoperation releases, see [`user/stable_versions/`](../stable_versions/):
> * `v1_espnow_dongle_teleop/` — Release 1.0 (ESP-NOW 3-MCU Dongle Teleop).
> * `v2_handheld_remote_teleop/` — Release 2.0 (Handheld Wooden Remote 4-MCU Teleop).
> *(Version 3.0 is actively undergoing testing and bench stabilization in `user/development/firmware/`)*.

