# BENCH TEST 13: NRF24 BIDIRECTIONAL WIRELESS SERIAL CHAT BRIDGE

## Overview
This bench test provides an interactive, two-way wireless serial terminal chat between the **ESP32 Ground Station (COM3)** and the **STM32 Rover (COM12)** over the 2.4 GHz NRF24L01 radio link.

It fulfills two critical objectives:
1. **Hardware Health Verification**: On boot, each node performs a silicon sanity check and registers audit, proving that the MCU hardware SPI bus, wiring, power, and NRF24 radio are 100% healthy.
2. **Interactive Two-Way Chat**: Type any message in one Serial Monitor, press **ENTER**, and watch it appear instantly in the other Serial Monitor!

---

## Hardware Configuration
| Parameter | ESP32 Ground Station (13A) | STM32 Blue Pill Rover (13B) |
| :--- | :--- | :--- |
| **COM Port** | `COM3` | `COM12` |
| **Baud Rate** | 115200 baud | 115200 baud |
| **RF Channel** | Channel 108 (2.508 GHz) | Channel 108 (2.508 GHz) |
| **Data Rate** | 1 Mbps (`RF24_1MBPS`) | 1 Mbps (`RF24_1MBPS`) |
| **RF Power** | `RF24_PA_LOW` (Safe bench proximity) | `RF24_PA_LOW` (Safe bench proximity) |
| **Write Pipe** | `0xE8E8F0F0E1LL` | `0xE8E8F0F0E2LL` |
| **Read Pipe** | `0xE8E8F0F0E2LL` | `0xE8E8F0F0E1LL` |
| **Auto-ACK** | Enabled (Hardware CRC16) | Enabled (Hardware CRC16) |
| **SPI Clock** | 2 MHz Hardware VSPI | 2 MHz Hardware SPI1 |

---

## How to Run the Two-Way Chat:

### Method 1: Using Two Arduino IDE Windows (Recommended)
1. **Window 1 (ESP32)**:
   - In Arduino IDE, open: `user/development/hardware_bench_tests/13_nrf24_two_way_serial_chat/13a_esp32_nrf24_serial_chat/13a_esp32_nrf24_serial_chat.ino`
   - Select Board: `ESP32 Dev Module` on `COM3`.
   - Click **Upload**.
   - Open **Serial Monitor** (set baud to `115200`, Line Ending: `Newline` or `Both NL & CR`).

2. **Window 2 (STM32)**:
   - Open a **second window** of Arduino IDE (`File -> New Window` or launch Arduino IDE again).
   - In the second window, open: `user/development/hardware_bench_tests/13_nrf24_two_way_serial_chat/13b_stm32_nrf24_serial_chat/13b_stm32_nrf24_serial_chat.ino`
   - Select Board: `Generic STM32F1 series` on `COM12`.
   - Click **Upload**.
   - Open **Serial Monitor** (set baud to `115200`, Line Ending: `Newline` or `Both NL & CR`).

3. **Start Chatting!**:
   - In the COM3 window, type `Hello CyberRover!` and press **ENTER**.
   - Watch it appear in the COM12 window: `[ESP32 GROUND -> YOU #1]: Hello CyberRover!`
   - In the COM12 window, type `Rovers are ready!` and press **ENTER**.
   - Watch it appear in the COM3 window: `[STM32 ROVER -> YOU #1]: Rovers are ready!`

