# CyberRover X5 — Stable Release v4.5 (Zero-Latency ESP-NOW + Unified VDO.Ninja Sunlight Web Cockpit)

**Lead Architect & Developer:** Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh, Jharkhand, India  
**Release Status:** Field-Verified & Working Smoothly  
**Git Tag:** `v4.5-stable-espnow-vdoninja`  
**Date:** November 2026

---

## 1. Architecture Summary

This release upgrades the verified **2-MCU Pure ESP-NOW Zero-Latency Direct Teleoperation Stack** with a **Unified VDO.Ninja + Outdoor Sunlight Web Cockpit**:
* **PC Cockpit (`pc_ground_station_cockpit.py` + `cockpit_hud.html`)**: Windows `ctypes` `200 Hz` + event-driven (`2 ms` min-gap) direct control thread over **`921600` baud**, auto-launching a zero-install stdlib `ThreadingHTTPServer` + `30 Hz` SSE Web HUD (`http://127.0.0.1:8050`) embedding live **VDO.Ninja** FPV video, SVG speedometer, battery/current bars, 1-click **`SUNLIGHT`** mode (pure white/black high-contrast for 200-nit outdoor screens), and instant USB-unplug auto-quit.
* **USB Ground Station Dongle (`06_v4_esp32_espnow_tx_dongle.ino`)**: 38-pin USB Type-C ESP32 (`08:F9:E0:9D:F1:C4`), Channel 1 ESP-NOW (`WIFI_STA`, `setSleep(false)`), `portMUX` spinlock protection, `25 Hz` keepalive, `250 ms` fast broadcast fallback on EMI/shock drops, and zero-hold `STAT:ACK_OK` telemetry streaming at `921600` baud.
* **Rover Unified Supervisor (`07_v4_esp32_espnow_rover_rx.ino`)**: 30-pin Micro-USB ESP32 DevKit V1 (`B0:CB:D8:CE:10:D4`), direct zero-ramp `applyDirectDrive()` (`0 ms` lag with `15 ms` polarity-reversal guard), `650 ms` dead-man failsafe, brownout reboot detection (`rover_flags` bit `0x04`), calibrated `5.422f` `GPIO 36` battery sensing (`8`-sample trimmed mean), `GPIO 19` PWM LED headlights, and `GPIO 18` multi-tone buzzer synth with hard `0.00 V` LEDC detach on silence.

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
│   ├── pc_ground_station_cockpit.py
│   └── cockpit_hud.html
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
