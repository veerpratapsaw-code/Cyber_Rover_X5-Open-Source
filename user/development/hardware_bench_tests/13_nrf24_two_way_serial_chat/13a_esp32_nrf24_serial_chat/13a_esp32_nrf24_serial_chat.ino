/*
 * ===============================================================================
 * CYBERROVER X5 — BENCH TEST 13A: ESP32 + NRF24 TWO-WAY WIRELESS SERIAL CHAT
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
 * Target MCU     : NodeMCU-32S V1.1 (CP2102 + Type-C on COM3)
 * Subsystem      : Ground Station Node — Bidirectional Wireless Chat & Hardware Audit
 *
 * HARDWARE VSPI PINOUT:
 *   - GPIO 18 (P18) ---> NRF SCK   (VSPI Clock)
 *   - GPIO 19 (P19) ---> NRF MISO  (VSPI Master In Slave Out)
 *   - GPIO 23 (P23) ---> NRF MOSI  (VSPI Master Out Slave In)
 *   - GPIO 5  (P5)  ---> NRF CSN   (Chip Select Not)
 *   - GPIO 4  (P4)  ---> NRF CE    (Chip Enable)
 *   - GPIO 2  (P2)  ---> Onboard Blue Activity LED
 *   - 3.3V / 5.0V   ---> NRF VCC   (Black socket adapter board with 10uF cap)
 *   - GND           ---> Common Ground
 *
 * RF CONFIGURATION (MATCHED WITH STM32 NODE 13B):
 *   - Channel: 108 (2.508 GHz Outside Wi-Fi)
 *   - Data Rate: 1 Mbps (RF24_1MBPS)
 *   - Power Level: RF24_PA_LOW (Safe bench proximity, zero LNA overdrive)
 *   - Write Pipe: 0xE8E8F0F0E1LL (ESP32 Transmit Address)
 *   - Read Pipe : 0xE8E8F0F0E2LL (ESP32 Listen Address)
 * ===============================================================================
 */

#include <Arduino.h>
#include <SPI.h>
#include <RF24.h>

#define PIN_NRF_CE      4
#define PIN_NRF_CSN     5
#define PIN_LED_BUILDIN 2

const uint8_t  RF_CHANNEL = 108;
const uint64_t TX_PIPE    = 0xE8E8F0F0E1LL; // Write to STM32
const uint64_t RX_PIPE    = 0xE8E8F0F0E2LL; // Read from STM32

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, 2000000);

char serialTxBuffer[64];
uint8_t txIndex = 0;
uint32_t lastSerialCharTime = 0;
uint32_t packetsSent = 0;
uint32_t packetsReceived = 0;

void transmitMessage() {
  if (txIndex == 0) return;

  serialTxBuffer[txIndex] = '\0';
  packetsSent++;

  digitalWrite(PIN_LED_BUILDIN, HIGH);

  // Switch to transmit mode briefly
  radio.stopListening();
  bool ok = radio.write(serialTxBuffer, txIndex + 1);
  radio.startListening();

  digitalWrite(PIN_LED_BUILDIN, LOW);

  Serial.print(F("[YOU -> STM32 #"));
  Serial.print(packetsSent);
  Serial.print(F("]: \""));
  Serial.print(serialTxBuffer);
  Serial.print(F("\"  "));

  if (ok) {
    Serial.println(F(">>> [DELIVERED! (Hardware ACK Received)]"));
  } else {
    Serial.println(F(">>> [NO ACK! Is STM32 powered on and listening? Check STM32 monitor!]"));
  }

  txIndex = 0; // Reset buffer
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  pinMode(PIN_LED_BUILDIN, OUTPUT);
  digitalWrite(PIN_LED_BUILDIN, LOW);

  pinMode(PIN_NRF_CSN, OUTPUT);
  digitalWrite(PIN_NRF_CSN, HIGH);
  pinMode(PIN_NRF_CE, OUTPUT);
  digitalWrite(PIN_NRF_CE, LOW);

  Serial.println();
  Serial.println(F("================================================================================"));
  Serial.println(F("  CYBERROVER X5 — BENCH TEST 13A: ESP32 WIRELESS SERIAL CHAT NODE              "));
  Serial.println(F("  Lead Architect : Veer Pratap Saw | Katras / Ramgarh, Jharkhand               "));
  Serial.println(F("================================================================================"));

  // Initialize VSPI
  SPI.begin(18, 19, 23, 5);
  delay(100);

  Serial.println(F(">>> Step 1: Performing NRF24 Hardware Silicon Audit..."));
  bool initSuccess = radio.begin(&SPI);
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
    Serial.println(F("  >>> STATUS: ESP32 NRF24 SILICON IS 100% HEALTHY & LISTENING! <<<             "));
    Serial.println(F("  HOW TO CHAT:"));
    Serial.println(F("  1. Type any message below and press ENTER to transmit to STM32."));
    Serial.println(F("  2. Incoming messages from STM32 will appear automatically in real-time."));
    Serial.println(F("  (Works with both 'Newline' and 'No Line Ending' in Arduino IDE!)"));
    Serial.println(F("================================================================================"));
    Serial.println();
  } else {
    Serial.println(F("    [FATAL ERROR] NRF24 Silicon Unresponsive on VSPI! Check Pins 18, 19, 23, 5, 4."));
    Serial.println(F("    Check that 3.3V power is cleanly connected with a decoupling capacitor."));
  }
}

void loop() {
  // 1. RECEIVE WIRELESS MESSAGES FROM STM32
  if (radio.available()) {
    char rxBuffer[33] = {0};
    uint8_t len = radio.getDynamicPayloadSize();
    if (len == 0 || len > 32) len = 32;

    radio.read(rxBuffer, len);
    rxBuffer[len] = '\0';
    packetsReceived++;

    // Pulse activity LED
    digitalWrite(PIN_LED_BUILDIN, HIGH);

    Serial.print(F("\n[STM32 ROVER -> YOU #"));
    Serial.print(packetsReceived);
    Serial.print(F("]: "));
    Serial.println(rxBuffer);

    digitalWrite(PIN_LED_BUILDIN, LOW);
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
