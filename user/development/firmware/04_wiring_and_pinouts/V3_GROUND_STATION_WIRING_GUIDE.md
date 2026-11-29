# 🔌 CYBERROVER X5 — VERSION 3.0: MASTER WIRING & PINOUT BLUEPRINT

## 👤 Project Metadata
* **Lead Architect**: Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh, Jharkhand
* **System Generation**: Version 3.0 (Ground Station Teleoperation Rig)
* **Core Rule**: **ZERO MOTOR DRIVER WIRING CHANGES!** All previous motor PWM, 4-pin current sense, and status LED wires remain 100% untouched on the vehicle. You only connect the new NRF24 module.

---

## 1. TRANSMITTER: USB GROUND STATION DONGLE (PILOT SIDE)
* **MCU**: NodeMCU-32S V1.1 (Silicon Labs CP2102 + USB Type-C) in Handheld MDF Enclosure
* **Radio**: NRF24L01+PA+LNA (+20 dBm 100mW) with external 2.4 GHz rubber-duck dipole antenna

### Exact Solder Pin Connections (Already Built & Boxed):
| NRF24 Pin | Label | ESP32 Pin | Function / Location |
| :---: | :---: | :---: | :--- |
| **Pin 1** | **GND** | **Left Row Pin 7 (GND)** | True solid ground (beeps to USB-C shell). |
| **Pin 2** | **VCC** | **Right Row Pin 1 (3V3)**| ⚠️ **3.3V ONLY!** Soldered with 10µF–100µF capacitor across Pin 1 & Pin 2! |
| **Pin 3** | **CE**  | **Left Row Pin 13 (P4)** | RF Chip Enable. |
| **Pin 4** | **CSN** | **Left Row Pin 10 (P5)** | Hardware VSPI Chip Select. |
| **Pin 5** | **SCK** | **Left Row Pin 9 (P18)** | Hardware VSPI Clock (SCK). |
| **Pin 6** | **MOSI**| **Left Row Pin 2 (P23)** | Hardware VSPI Master Out Slave In. |
| **Pin 7** | **MISO**| **Left Row Pin 8 (P19)** | Hardware VSPI Master In Slave Out. |
| **Pin 8** | **IRQ** | *Unconnected* | Leave open (NC). |

---

## 2. RECEIVER & SUPERVISOR: ROVER VEHICLE DECK (VEHICLE SIDE)

### 🟢 PART A: EXISTING MOTOR DRIVER WIRING (100% UNTOUCHED — KEEP EXACTLY AS IS!)

#### 1. Left Side BTS7960 Driver (Controls Left Wheels)
| BTS7960 Pin | STM32 Blue Pill Pin | Description / Function |
| :---: | :---: | :--- |
| **RPWM** | **PB9** | Forward PWM (`TIM4_CH4` Hardware PWM) |
| **LPWM** | **PB8** | Reverse PWM (`TIM4_CH3` Hardware PWM) |
| **R_IS** | **PA0** | Forward Current Diagnostic (`ADC1_IN0`) |
| **L_IS** | **PA1** | Reverse Current Diagnostic (`ADC1_IN1`) |
| **VCC**  | **3.3V Rail** | Powers 74HC244 buffer at 3.3V for noise margin |
| **GND**  | **System Star GND** | Logic Ground Reference |
| **R_EN & L_EN** | **Tied to 3.3V / 5.0V** | Permanently enabled half-bridges |

#### 2. Right Side BTS7960 Driver (Controls Right Wheels)
| BTS7960 Pin | STM32 Blue Pill Pin | Description / Function |
| :---: | :---: | :--- |
| **RPWM** | **PB6** | Forward PWM (`TIM4_CH1` Hardware PWM) |
| **LPWM** | **PB7** | Reverse PWM (`TIM4_CH2` Hardware PWM) |
| **R_IS** | **PB0** | Forward Current Diagnostic (`ADC1_IN8`) |
| **L_IS** | **PB1** | Reverse Current Diagnostic (`ADC1_IN9`) |
| **VCC**  | **3.3V Rail** | Powers 74HC244 buffer at 3.3V for noise margin |
| **GND**  | **System Star GND** | Logic Ground Reference |
| **R_EN & L_EN** | **Tied to 3.3V / 5.0V** | Permanently enabled half-bridges |

#### 3. Optical Status Indicator LEDs (Preserved)
| LED Element | STM32 Blue Pill Pin | Function |
| :---: | :---: | :--- |
| **Red LED Cathode** | **PB5** | Active-LOW: Lights up on Reverse & Failsafe |
| **Blue LED Cathode**| **PA11**| Active-LOW: Lights up on Forward Drive & Curves |
| **Common Anode**    | **3.3V Rail via 220Ω** | Common positive anode |
| **Heartbeat LED**   | **PC13** | Built-in active-LOW LED blinks on every valid packet |

---

### 🔵 PART B: NEW NRF24L01 RECEIVER WIRING (THE ONLY NEW WIRES TO CONNECT!)

Connect your new NRF24L01+PA+LNA module directly to the STM32 Blue Pill Hardware SPI1 pins:

| NRF24 Pin | STM32 Blue Pill Pin | Bus Description | Notes |
| :---: | :---: | :--- | :--- |
| **GND (Pin 1)** | **GND** | System Star Ground | Common ground with STM32 |
| **VCC (Pin 2)** | **3.3V** | 3.3V Power Rail | ⚠️ **3.3V ONLY! Solder 10µF–100µF capacitor across VCC/GND!** |
| **CE  (Pin 3)** | **PA3** | Hardware Chip Enable | Radio RX/TX Control |
| **CSN (Pin 4)** | **PA4** | Hardware SPI1 CSN | Radio Chip Select |
| **SCK (Pin 5)** | **PA5** | Hardware SPI1 Clock | Master Clock |
| **MISO(Pin 7)** | **PA6** | Hardware SPI1 MISO | Master In Slave Out |
| **MOSI(Pin 6)** | **PA7** | Hardware SPI1 MOSI | Master Out Slave In |
| **IRQ (Pin 8)** | *Unconnected* | Leave open (NC) | Polled via software |

---

## 🔍 WHY WERE THERE 4 CURRENT PINS BEFORE VS 2 PINS DISCUSSED EARLIER?

1. **Why the BTS7960 has 2 IS pins per board:**
   * On each BTS7960 driver board, `R_IS` only outputs a voltage when current flows **forward** (through the Right Half-Bridge).
   * `L_IS` only outputs a voltage when current flows in **reverse** (through the Left Half-Bridge).
2. **Why you have 4 wires on your car:**
   * You have 2 driver boards (Left & Right).
   * Left Driver has `R_IS` (Forward) $\rightarrow$ `PA0` and `L_IS` (Reverse) $\rightarrow$ `PA1`.
   * Right Driver has `R_IS` (Forward) $\rightarrow$ `PB0` and `L_IS` (Reverse) $\rightarrow$ `PB1`.
   * That makes **4 separate wires total**, which was implemented in Version 1.0!
3. **Why "merging" was previously mentioned:**
   * In generic tutorials, builders sometimes solder a tiny bridge wire between `R_IS` and `L_IS` on the driver board itself so both directions use 1 wire (2 wires total for 2 drivers).
4. **The Verdict for Your Build:**
   * **DO NOT MERGE ANYTHING!**
   * Keep your 4 wires on `PA0`, `PA1`, `PB0`, `PB1` exactly as they are soldered on your car!
   * The new firmware (`02_stm32_nrf24_rover_rx.ino`) is specifically configured to read:
     - Left Track: Reads `PA0` when driving Forward, reads `PA1` when driving Reverse.
     - Right Track: Reads `PB0` when driving Forward, reads `PB1` when driving Reverse.
   * **Zero wiring changes on your motor drivers!**
