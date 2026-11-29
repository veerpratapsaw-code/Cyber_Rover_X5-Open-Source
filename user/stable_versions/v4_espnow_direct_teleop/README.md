# CyberRover X5 — Stable Release v4.4 (Zero-Latency Dual-ESP32 ESP-NOW Direct Teleop)

**Lead Architect & Developer:** Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh, Jharkhand, India  
**Release Status:** Field-Verified & Working Smoothly  
**Git Tag:** `v4.4-stable-espnow-direct`  
**Date:** November 2026

---

## 1. Architecture Summary

This release freezes the verified **2-MCU Pure ESP-NOW Zero-Latency Direct Teleoperation Stack**:
* **PC Cockpit (`pc_ground_station_cockpit.py`)**: Windows `ctypes` `200 Hz` + event-driven (`2 ms` min-gap) direct control thread over **`921600` baud**, isolated background Serial RX telemetry reader + live RTT latency meter, isolated single-flush HUD renderer, zero XInput rumble stalls, **`5%` stick/trigger deadzone**, and **exact proportional inner-wheel slowdown steering**.
* **USB Ground Station Dongle (`06_v4_esp32_espnow_tx_dongle.ino`)**: 38-pin USB Type-C ESP32 (`08:F9:E0:9D:F1:C4`), Channel 1 ESP-NOW (`WIFI_STA`, `setSleep(false)`), burst-drain fresh-frame-only TX (`10`-byte packet), and zero-hold `STAT:ACK_OK` telemetry streaming at `921600` baud.
* **Rover Unified Supervisor (`07_v4_esp32_espnow_rover_rx.ino`)**: 30-pin Micro-USB ESP32 DevKit V1 (`B0:CB:D8:CE:10:D4`), direct zero-ramp `applyDirectDrive()` (`0 ms` lag on start/stop/steer with `15 ms` polarity-reversal guard), dual BTS7960 43A MOSFET drivers (`GPIO 32/33`, `26/25`, `IS` `34/35`), 12V LED PWM lighting engine (`GPIO 19` via TIP122), 12V passive buzzer synthesizer (`GPIO 18` via TIP122), `500 ms` dead-man failsafe, and optional `3S/4S` battery voltage divider (`GPIO 36`).

---

## 2. Folder Layout

```text
v4_espnow_direct_teleop/
├── README.md
├── LAUNCH_COCKPIT.bat
├── firmware/
│   ├── 06_v4_esp32_espnow_tx_dongle/
│   │   └── 06_v4_esp32_espnow_tx_dongle.ino
│   └── 07_v4_esp32_espnow_rover_rx/
│       └── 07_v4_esp32_espnow_rover_rx.ino
├── pc_cockpit/
│   └── pc_ground_station_cockpit.py
└── wiring/
    └── V4_ESPNOW_ZERO_PCB_MASTER_BLUEPRINT.txt
```

---

## 3. Flashing & Launch Guide

1. **Flash 38-Pin TX Dongle**: Open [`06_v4_esp32_espnow_tx_dongle.ino`](file:///c:/Users/sanjay/Desktop/Folders/Programs/cyber_rover/cyberrover%20X5/user/stable_versions/v4_espnow_direct_teleop/firmware/06_v4_esp32_espnow_tx_dongle/06_v4_esp32_espnow_tx_dongle.ino) in Arduino IDE (`ESP32 Dev Module`) and upload.
2. **Flash 30-Pin Rover ESP32**: Open [`07_v4_esp32_espnow_rover_rx.ino`](file:///c:/Users/sanjay/Desktop/Folders/Programs/cyber_rover/cyberrover%20X5/user/stable_versions/v4_espnow_direct_teleop/firmware/07_v4_esp32_espnow_rover_rx/07_v4_esp32_espnow_rover_rx.ino) in Arduino IDE (`ESP32 Dev Module`) and upload. *(Flip `ENABLE_BATTERY_SENSE` to `true` once the `66k + 10k` divider is soldered to `GPIO 36`.)*
3. **Run PC Cockpit**: Close Arduino Serial Monitor, connect Cosmic Byte Ares Tri-Mode (optional; keyboard works simultaneously), and double-click `LAUNCH_COCKPIT.bat` or run:
   ```powershell
   python user/stable_versions/v4_espnow_direct_teleop/pc_cockpit/pc_ground_station_cockpit.py
   ```

---

## 4. Controls Reference

### Cosmic Byte Ares Tri-Mode
| Input | Action |
| :--- | :--- |
| **`RT` / `LT`** OR **`LY`** | Throttle Forward / Reverse (`5%` deadzone) |
| **`RX`** | Steering (`5%` deadzone; `10%` steer slows inner wheel by `10%` while held; **`LX` & `RY` disabled**) |
| **`A`** / **`B`** | Hold Turbo (`255` PWM) / Hold Brake Lock |
| **`LB` / `RB`** | Gear Down / Up (`1`–`9`) |
| **`X` (Hold)** | Continuous `2150 Hz` Resonant Horn |
| **`X` + `D-Pad`** | `UP`: Police Sweep (`1300–2600 Hz`) \| `DOWN`: Hi-Lo (`1450/2150 Hz`) \| `LEFT`: Triple-Chirp (`2650 Hz`) \| `RIGHT`: Show Melody |
| **`Y` (Tap)** | Toggle High Beam (`100%`) ↔ `OFF` |
| **`Y` + `D-Pad`** | `UP`: Low Beam (`35%`) \| `DOWN`: Fast Strobe \| `LEFT`: Police Flash \| `RIGHT`: Breath Pulse |
| **`Start`** / **`Back`** | Toggle Auto Reverse Beep / Toggle Police Pursuit |

### Keyboard Fallback
* **`WASD`** + **`Q/E/Z/C`**: Direct `0 ms`-release driving
* **`1`–`9`**: Select Gear \| **`SPACE`**: Turbo \| **`L`**: Cycle Lights \| **`H`**: Hold Horn \| **`K`**: Cycle Horn Type \| **`P`**: Police Pursuit \| **`R`**: Reverse Beep \| **`ESC`**: Safe Stop & Exit
