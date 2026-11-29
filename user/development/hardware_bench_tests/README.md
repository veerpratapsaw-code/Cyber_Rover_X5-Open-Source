# 🔬 CYBERROVER X5 — HARDWARE BENCH TEST REPOSITORY

Before mounting microcontrollers, sensors, and motor drivers permanently onto perfboards or inside chassis enclosures, run these isolated test sketches to verify silicon health, detect cold solder joints, and validate pinouts.

Every folder is named self-descriptively so you know exactly which hardware component and subsystem is being tested without opening documentation.

---

## 🎮 1. HANDHELD REMOTE CONTROLLER BENCH TESTS (TESTS 01 – 07)
*Target MCU:* STM32F103C8T6 (Blue Pill Carrier Node)

| Test Folder | Target Peripheral | Verification Purpose |
| :--- | :--- | :--- |
| `01_remote_joysticks_test/` | 2x 2-Axis Gimbals (PA0, PA1, PA2, PA3) | Calibrates 12-bit ADC range (0–4095), centers (2048), and filters noise. |
| `02_remote_potentiometers_test/` | 3x Rotary Pots (PA6, PA7, PB0) | Tests linear sweep, hysteresis detents, and bounds. |
| `03_remote_buttons_switches_test/` | 6x Digital Inputs (PB1, PB10, PB11, PB12, PA8, PA15) | Verifies software debouncing (35ms) and active-low pullup switches. |
| `04_remote_i2c_oled_display_test/` | 1.3" I2C OLED (SH1106 / SSD1306 @ PB6/PB7) | Scans I2C bus address (0x3C) and validates graphics refresh rate. |
| `05_remote_buzzer_haptic_test/` | Active Buzzer (PB13) & Haptic Motor (PB14) | Tests non-blocking pulse trains and alert patterns. |
| `06_remote_nrf24_rf_test/` | NRF24L01+PA+LNA on SPI1 (PA5/6/7, CSN=PA4, CE=PA3) | Verifies SPI register access (0x0E health) and standalone RF beacon broadcast. |
| `07_remote_oled_dashboard_ui_test/` | Complete OLED HUD (SH1106 @ 128x64) | Renders dual moving-arc gauges, live telemetry widgets, and status icons. |

---

## 🚜 2. ROVER CHASSIS & POWERTRAIN BENCH TESTS (TESTS 08 – 10)
*Target MCU:* STM32F103C8T6 (Blue Pill) & ESP32-S3 (Legacy Bridge)

| Test Folder | Target Peripheral | Verification Purpose |
| :--- | :--- | :--- |
| `08_rover_stm32_nrf24_rx_diagnostic/` | NRF24L01 on STM32 Hardware SPI1 | Confirms rover STM32 receives RF packets, checks signal strength, and logs payload health. |
| `09_rover_esp32s3_legacy_nrf24_test/` | NRF24L01 on ESP32-S3 (FSPI pins) | Diagnostic tool for legacy S3 receiver node (used in V1 / V2). |
| `10_rover_dual_bts7960_drivetrain_test/` | Dual BTS7960 43A MOSFET Drivers | Tests soft-start ramp-up, left/right motor direction, PWM deadbands, and optical status LED. |

---

## 📡 3. USB GROUND STATION & RF BEACON TESTS (TESTS 11 – 12)

| Test Folder | Target Peripheral | Verification Purpose |
| :--- | :--- | :--- |
| `11_ground_station_esp32_nrf24_tx_test/` | NRF24L01 on ESP32 VSPI (GPIO 18/19/23, CSN=5, CE=4) | Reads silicon status register (`0x0E`), verifies +20 dBm RF output, and transmits test beacon stream. |
| `12_rover_stm32_nrf24_tx_beacon_test/` | NRF24L01 on STM32 SPI1 (PA5/6/7, CSN=PA4, CE=PA3) | STM32 counterpart to Test 11! Reads SPI status (`0x0E`), verifies 5V adapter power with 10uF cap, and radiates 500ms beacons with bidirectional sniffer mode. |

---

## 💬 4. TWO-WAY BIDIRECTIONAL WIRELESS SERIAL CHAT (TEST 13)
*Target MCU:* ESP32 (COM3) <---> STM32 Blue Pill (COM12)

| Test Folder | Target Nodes | Verification Purpose |
| :--- | :--- | :--- |
| `13_nrf24_two_way_serial_chat/` | ESP32 Node (13A) & STM32 Node (13B) | Direct 2-way wireless chat! Open Serial Monitor on COM3 and COM12. Type on one side, message pops up instantly on the other side with hardware Auto-ACK. Proves 100% silicon health and wireless link stability. |

