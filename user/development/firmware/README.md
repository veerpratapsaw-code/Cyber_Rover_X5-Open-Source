# 🚀 CYBERROVER X5 — VERSION 3.0: HIGH-PERFORMANCE NRF24 GROUND STATION TELEOP

## 👤 Project Metadata
* **Lead Architect & Developer**: Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh, Jharkhand
* **System Generation**: Version 3.0 (V3 Ground Station Teleoperation System)
* **Status**: PRODUCTION ACTIVE

---

## 📡 1. SYSTEM TOPOLOGY & ARCHITECTURE
Version 3.0 permanently eliminates all fragile intermediate links (dead ESP32-S3 and drifting handheld DIY gimbals), replacing them with an industrial-grade **2-node ultra-low-latency Ground Station**:

```
[LAPTOP GROUND COCKPIT]
  ├── Cosmic Byte Ares PC Gamepad (Hall-Effect Precision) OR Laptop Keyboard
  └── High-Performance 90 Hz Python Cockpit (pc_gamer_controller.py)
         │
         ▼ (High-Speed USB-UART Serial @ 115200 baud — 0.1ms latency)
[TRANSMITTER: USB GROUND STATION DONGLE]
  ├── NodeMCU-32S V1.1 (CP2102 + USB Type-C) in Handheld MDF Enclosure
  └── NRF24L01+PA+LNA (+20 dBm 100mW with High-Gain Rubber-Duck Dipole Antenna)
         │
         ▼ (2.4 GHz GFSK Enhanced ShockBurst on Clean Channel 108 — 0.5ms airtime)
         ▼ (Zero Wi-Fi Interference | 500m to 1000m Penetration Range)
         │
[RECEIVER & MOTOR SUPERVISOR: ROVER ONBOARD DECK]
  ├── STM32F103C8T6 Blue Pill ARM Cortex-M3 @ 72 MHz
  ├── NRF24L01+PA+LNA on Native Hardware SPI1 (PA5/6/7, CSN=PA4, CE=PA3)
  ├── 500ms Deterministic Dead-Man Safety Watchdog (0.00V GND motor clamp)
  ├── 100 Hz Soft-Start Inception & Progressive Acceleration Slew Limiter
  └── Dual BTS7960 43A MOSFET Drivers (Right=PB6/PB7, Left=PB9/PB8) -> 4x Johnson 600 RPM Motors
```

---

## 📂 2. DIRECTORY STRUCTURE
* `01_esp32_nrf24_tx_dongle/` — Transmitter firmware for Veer's newly built USB ground station dongle.
* `02_stm32_nrf24_rover_rx/` — Unified vehicle receiver & motor supervisor firmware for STM32 Blue Pill.
* `03_pc_cockpit/` — High-cadence Python teleoperation cockpit (Cosmic Byte Ares + Keyboard).
* `04_wiring_and_pinouts/` — Master wiring blueprints and pinout maps for both TX and RX nodes.

