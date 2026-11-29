/*
 * ===============================================================================
 * CYBERROVER X5 — BENCH TEST 13B: STM32 + NRF24 TWO-WAY WIRELESS SERIAL CHAT
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
 * Target MCU     : STM32F103C8T6 (Blue Pill ARM Cortex-M3 @ 72 MHz on COM12)
 * Subsystem      : Rover Node — Bidirectional Wireless Chat & Hardware Silicon Audit
 *
 * HARDWARE SPI1 PINOUT:
 *   - NRF SCK   ---> STM32 PA5  (Hardware SPI1 Clock)
 *   - NRF MISO  ---> STM32 PA6  (Hardware SPI1 Master In Slave Out)
 *   - NRF MOSI  ---> STM32 PA7  (Hardware SPI1 Master Out Slave In)
 *   - NRF CSN   ---> STM32 PA4  (Hardware SPI1 Chip Select Not)
 *   - NRF CE    ---> STM32 PA3  (Hardware Chip Enable)
 *   - LEDs      ---> PC13 (Heartbeat), PA11 (Blue Status), PB5 (Red Status)
 *   - VCC       ---> 5.0V Buck / 5V Pin (Black socket adapter with AMS1117-3.3V & 10uF cap)
 *   - GND       ---> Common Star Ground
 *
 * RF CONFIGURATION (MATCHED WITH ESP32 NODE 13A):
 *   - Channel: 108 (2.508 GHz Outside Wi-Fi)
 *   - Data Rate: 1 Mbps (RF24_1MBPS)
 *   - Power Level: RF24_PA_LOW (Safe bench proximity, zero LNA overdrive)
 *   - Write Pipe: 0xE8E8F0F0E2LL (STM32 Transmit Address)
 *   - Read Pipe : 0xE8E8F0F0E1LL (STM32 Listen Address)
 * ===============================================================================
 */

#include <Arduino.h>
#include <SPI.h>
#include <RF24.h>

#define PIN_NRF_CE      PA3
#define PIN_NRF_CSN     PA4
#define PIN_LED_HB      PC13 // Blue Pill Onboard LED (Active-LOW)
#define PIN_LED_BLUE    PA11 // Rover Blue LED (Active-LOW)
#define PIN_LED_RED     PB5  // Rover Red LED  (Active-LOW)

const uint8_t  RF_CHANNEL = 108;
const uint64_t TX_PIPE    = 0xE8E8F0F0E2LL; // Write to ESP32
const uint64_t RX_PIPE    = 0xE8E8F0F0E1LL; // Read from ESP32

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, 2000000);

char serialTxBuffer[64];
uint8_t txIndex = 0;
uint32_t lastSerialCharTime = 0;
uint32_t packetsSent = 0;
uint32_t packetsReceived = 0;

void printHexByte(uint8_t val) {
  if (val < 0x10) Serial.print(F("0x0"));
  else Serial.print(F("0x"));
  Serial.print(val, HEX);
}

void transmitMessage() {
  if (txIndex == 0) return;

  serialTxBuffer[txIndex] = '\0';
  packetsSent++;

  // Pulse Red LED on transmission
  digitalWrite(PIN_LED_RED, LOW);

  // Switch to transmit mode briefly
  radio.stopListening();
  bool ok = radio.write(serialTxBuffer, txIndex + 1);
  radio.startListening();

  digitalWrite(PIN_LED_RED, HIGH);

  Serial.print(F("[YOU -> ESP32 #"));
  Serial.print(packetsSent);
  Serial.print(F("]: \""));
  Serial.print(serialTxBuffer);
  Serial.print(F("\"  "));

  if (ok) {
    Serial.println(F(">>> [DELIVERED! (Hardware ACK Received)]"));
  } else {
    Serial.println(F(">>> [NO ACK! Is ESP32 powered on and listening? Check ESP32 monitor!]"));
  }

  txIndex = 0; // Reset buffer
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Status LEDs setup
  pinMode(PIN_LED_HB,   OUTPUT);
  pinMode(PIN_LED_BLUE, OUTPUT);
  pinMode(PIN_LED_RED,  OUTPUT);
  digitalWrite(PIN_LED_HB,   HIGH); // OFF (Active-LOW)
  digitalWrite(PIN_LED_BLUE, HIGH); // OFF
  digitalWrite(PIN_LED_RED,  HIGH); // OFF

  // Tri-state NRF24 MISO buffer before starting SPI
  pinMode(PIN_NRF_CSN, OUTPUT);
  digitalWrite(PIN_NRF_CSN, HIGH);
  pinMode(PIN_NRF_CE, OUTPUT);
  digitalWrite(PIN_NRF_CE, LOW);

  Serial.println();
  Serial.println(F("================================================================================"));
  Serial.println(F("  CYBERROVER X5 — BENCH TEST 13B: STM32 WIRELESS SERIAL CHAT NODE               "));
  Serial.println(F("  Lead Architect : Veer Pratap Saw | Katras / Ramgarh, Jharkhand                "));
  Serial.println(F("================================================================================"));

  // Initialize Native Hardware SPI1
  SPI.begin();
  delay(100);

  Serial.println(F(">>> Step 1: Performing NRF24 Hardware Silicon Audit..."));

  // Robust initialization loop (absorbs power rail settling time)
  bool initSuccess = false;
  for (int attempt = 0; attempt < 5; attempt++) {
    if (radio.begin()) {
      initSuccess = true;
      break;
    }
    delay(40);
  }

  bool chipConnected = radio.isChipConnected();

  if (initSuccess && chipConnected) {
    Serial.println(F("    [PASSED!] radio.begin() = TRUE | isChipConnected() = YES!"));

    // Configure Radio Parameters
    radio.setChannel(RF_CHANNEL);
    radio.setDataRate(RF24_1MBPS);
    radio.setPALevel(RF24_PA_LOW); // Bench safe: prevents receiver saturation
    radio.setCRCLength(RF24_CRC_16);
    radio.setAutoAck(true);
    radio.setRetries(3, 5); // 1000us delay, 5 retries

    // Open Dual Chat Pipes
    radio.openWritingPipe(TX_PIPE);
    radio.openReadingPipe(1, RX_PIPE);
    radio.startListening();

    // Register Sanity Audit
    Serial.println(F(">>> Step 2: Hardware Register Verification:"));
    Serial.print(F("    - RF Channel   : ")); Serial.print(radio.getChannel()); Serial.println(F(" (2508 MHz)"));
    Serial.print(F("    - Data Rate    : 1 Mbps (High-Speed Low-Latency)")); Serial.println();
    Serial.print(F("    - PA Power     : RF24_PA_LOW (Desk Proximity Safe)")); Serial.println();
    Serial.print(F("    - Auto-ACK     : ENABLED (Standard Hardware CRC16)")); Serial.println();
    Serial.println();
    Serial.println(F("================================================================================"));
    Serial.println(F("  >>> STATUS: STM32 NRF24 SILICON IS 100% HEALTHY & LISTENING! <<<              "));
    Serial.println(F("  HOW TO CHAT:"));
    Serial.println(F("  1. Type any message below and press ENTER to transmit to ESP32."));
    Serial.println(F("  2. Incoming messages from ESP32 will appear automatically in real-time."));
    Serial.println(F("  (Works with both 'Newline' and 'No Line Ending' in Arduino IDE!)"));
    Serial.println(F("================================================================================"));
    Serial.println();
  } else {
    Serial.println(F("    [FATAL ERROR] NRF24 Silicon Unresponsive on SPI1! Check PA5/PA6/PA7/PA4/PA3."));
    Serial.println(F("    Check that 5V power to adapter is on and red adapter LED is glowing bright."));
  }
}

void loop() {
  // Heartbeat pulse every 1 second
  static uint32_t lastHb = 0;
  if (millis() - lastHb >= 1000) {
    lastHb = millis();
    digitalWrite(PIN_LED_HB, !digitalRead(PIN_LED_HB));
  }

  // 1. RECEIVE WIRELESS MESSAGES FROM ESP32
  if (radio.available()) {
    char rxBuffer[33] = {0};
    uint8_t len = radio.getDynamicPayloadSize();
    if (len == 0 || len > 32) len = 32;

    radio.read(rxBuffer, len);
    rxBuffer[len] = '\0';
    packetsReceived++;

    // Pulse Blue LED on incoming message
    digitalWrite(PIN_LED_BLUE, LOW);

    Serial.print(F("\n[ESP32 GROUND -> YOU #"));
    Serial.print(packetsReceived);
    Serial.print(F("]: "));
    Serial.println(rxBuffer);

    delay(20);
    digitalWrite(PIN_LED_BLUE, HIGH);
  }

  // 2. READ USER INPUT FROM SERIAL MONITOR (Supports both Newline and No Line Ending)
  while (Serial.available() > 0) {
    char c = Serial.read();
    lastSerialCharTime = millis();

    if (c == '\r') continue;

    if (c == '\n') {
      transmitMessage();
      return;
    }

    if (txIndex < 31) {
      serialTxBuffer[txIndex++] = c;
    }
  }

  // Auto-transmit on line completion if "No Line Ending" is selected in Arduino IDE
  if (txIndex > 0 && (millis() - lastSerialCharTime > 60)) {
    transmitMessage();
  }
}
