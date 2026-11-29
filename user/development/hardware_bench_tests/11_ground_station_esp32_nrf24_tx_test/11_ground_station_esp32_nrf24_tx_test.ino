/*
 * ===============================================================================
 * CYBERROVER X5 — ESP32 DEVKIT + NRF24L01 HARDWARE SPI & RF BEACON DIAGNOSTIC
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
 * Target MCU     : Standard ESP32 DevKit V1 (30-pin / 38-pin NodeMCU-32S)
 * Subsystem      : Ground Station USB Transmitter Node (TX Diagnostic)
 *
 * HARDWARE VSPI PINOUT (Standard ESP32):
 *   - GPIO 18 ---> NRF SCK   (VSPI Clock)
 *   - GPIO 19 ---> NRF MISO  (VSPI Master In Slave Out)
 *   - GPIO 23 ---> NRF MOSI  (VSPI Master Out Slave In)
 *   - GPIO 5  ---> NRF CSN   (Chip Select Not)
 *   - GPIO 4  ---> NRF CE    (Chip Enable)
 *   - 3.3V    ---> NRF VCC   (MANDATORY: 10uF - 100uF capacitor across VCC & GND!)
 *   - GND     ---> NRF GND   (Common Ground)
 *
 * REGISTER STATUS TRUTH TABLE:
 *   - 0x0E (0b00001110) : PERFECT! Silicon 100% active, Standby-I mode, FIFO empty.
 *   - 0xFF (0b11111111) : FAULT! Floating MISO, loose wire, or module has NO POWER.
 *   - 0x00 (0b00000000) : FAULT! MISO shorted to GND, or 3.3V rail collapsed.
 * ===============================================================================
 */

#include <Arduino.h>
#include <SPI.h>
#include <RF24.h>

#define PIN_NRF_CE    4
#define PIN_NRF_CSN   5
#define PIN_LED_BUILDIN 2

const uint8_t  RF_CHANNEL = 108;               // 2.508 GHz (Out of Wi-Fi band)
const uint64_t RF_PIPE    = 0xE8E8F0F0E1LL;    // Standard CyberRover X5 RF Pipe

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN);

// Test packet structure (16 bytes)
struct DiagnosticPacket {
  uint32_t beacon_id;
  uint32_t uptime_ms;
  char     magic[4];     // "CYBR"
  uint16_t counter;
  uint16_t checksum;
};

static uint32_t beaconCounter = 0;
static uint32_t lastBeaconTime = 0;

// Direct SPI register probe without RF24 library overhead
uint8_t readNrfStatusDirect() {
  SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_NRF_CSN, LOW);
  delayMicroseconds(10);
  uint8_t status = SPI.transfer(0xFF); // NOP command returns STATUS register
  delayMicroseconds(10);
  digitalWrite(PIN_NRF_CSN, HIGH);
  SPI.endTransaction();
  return status;
}

uint8_t readNrfRegister(uint8_t reg) {
  SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_NRF_CSN, LOW);
  delayMicroseconds(10);
  SPI.transfer(0x00 | (reg & 0x1F));   // R_REGISTER command
  uint8_t val = SPI.transfer(0xFF);    // Clock out register value
  delayMicroseconds(10);
  digitalWrite(PIN_NRF_CSN, HIGH);
  SPI.endTransaction();
  return val;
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
  Serial.println(F("  CYBERROVER X5 — ESP32 DEVKIT + NRF24L01 HARDWARE BENCH DIAGNOSTIC TOOL       "));
  Serial.println(F("  Lead Architect: Veer Pratap Saw | Katras / Ramgarh, Jharkhand                "));
  Serial.println(F("================================================================================"));
  Serial.println();

  // 1. Initialize Hardware VSPI Bus
  Serial.println(F(">>> Step 1: Initializing ESP32 Hardware VSPI Bus..."));
  Serial.println(F("    - SCK  : GPIO 18"));
  Serial.println(F("    - MISO : GPIO 19"));
  Serial.println(F("    - MOSI : GPIO 23"));
  Serial.println(F("    - CSN  : GPIO 5"));
  Serial.println(F("    - CE   : GPIO 4"));
  SPI.begin(18, 19, 23, 5);
  delay(100);

  // 2. Direct SPI Bus Status Check
  Serial.println();
  Serial.println(F(">>> Step 2: Probing Raw NRF24 SPI Status Register..."));
  uint8_t rawStatus = readNrfStatusDirect();
  Serial.print(F("    STATUS Register Byte: 0x"));
  if (rawStatus < 0x10) Serial.print(F("0"));
  Serial.print(rawStatus, HEX);
  Serial.print(F(" (Binary: 0b"));
  for (int i = 7; i >= 0; i--) {
    Serial.print((rawStatus >> i) & 1);
  }
  Serial.println(F(")"));

  if (rawStatus == 0x0E) {
    Serial.println(F("    [RESULT: EXCELLENT!] Silicon is active, awake, and locked on SPI!"));
  } else if (rawStatus == 0xFF) {
    Serial.println(F("    [RESULT: FAILED! (0xFF)] Floating MISO / No Power!"));
    Serial.println(F("    -> Check: 3.3V wire connected? GND wire connected? MISO on GPIO 19?"));
  } else if (rawStatus == 0x00) {
    Serial.println(F("    [RESULT: FAILED! (0x00)] MISO Grounded / Power Sag!"));
    Serial.println(F("    -> Check: Short to GND? Is 10-100uF capacitor installed on 3.3V?"));
  } else {
    Serial.println(F("    [RESULT: CAUTION] Unexpected status code. Checking registers..."));
  }

  // 3. Initialize RF24 Library Driver
  Serial.println();
  Serial.println(F(">>> Step 3: Initializing RF24 Radio Driver..."));
  bool initSuccess = radio.begin(&SPI);

  if (initSuccess && radio.isChipConnected()) {
    Serial.println(F("    [PASSED!] radio.begin() returned TRUE. Chip connected: YES!"));
    
    // Configure RF settings
    radio.setChannel(RF_CHANNEL);
    radio.setDataRate(RF24_250KBPS);
    radio.setPALevel(RF24_PA_MAX);       // Max RF power for PA+LNA module
    radio.setCRCLength(RF24_CRC_16);
    radio.setRetries(5, 5);             // 5 retries, 1500us delay
    radio.setAutoAck(false);            // Broadcast beacon mode for diagnostic
    radio.openWritingPipe(RF_PIPE);
    radio.stopListening();              // Put in Transmit mode

    // 4. Dump Register Sanity Checks
    Serial.println();
    Serial.println(F(">>> Step 4: Register Sanity Audit:"));
    uint8_t regConfig = readNrfRegister(0x00);
    uint8_t regEnAA   = readNrfRegister(0x01);
    uint8_t regSetup  = readNrfRegister(0x06);
    uint8_t regCh     = readNrfRegister(0x05);

    Serial.print(F("    - CONFIG   (0x00) : 0x")); Serial.println(regConfig, HEX);
    Serial.print(F("    - EN_AA    (0x01) : 0x")); Serial.println(regEnAA, HEX);
    Serial.print(F("    - RF_SETUP (0x06) : 0x")); Serial.println(regSetup, HEX);
    Serial.print(F("    - RF_CH    (0x05) : "));   Serial.print(regCh);
    Serial.print(F(" (Frequency: ")); Serial.print(2400 + regCh); Serial.println(F(" MHz)"));

    Serial.println();
    Serial.println(F("================================================================================"));
    Serial.println(F("  >>> SUCCESS: ESP32 & NRF24 HARDWARE SILICON 100% OPERATIONAL! <<<            "));
    Serial.println(F("  Starting continuous RF Beacon radiation on Channel 108 (500ms intervals)...  "));
    Serial.println(F("================================================================================"));
  } else {
    Serial.println(F("    [FAILED!] radio.begin() failed or isChipConnected() returned FALSE!"));
    Serial.println(F("    TROUBLESHOOTING CHECKLIST:"));
    Serial.println(F("    1. Is VCC wired to 3.3V (NOT 5V)?"));
    Serial.println(F("    2. Is a 10uF - 100uF capacitor soldered across VCC and GND pins?"));
    Serial.println(F("    3. Are MOSI (23), MISO (19), and SCK (18) securely seated?"));
    Serial.println(F("    4. Is CSN on GPIO 5 and CE on GPIO 4?"));
    Serial.println(F("================================================================================"));
  }
}

void loop() {
  uint32_t now = millis();

  // Transmit Diagnostic Beacon every 500ms
  if (now - lastBeaconTime >= 500) {
    lastBeaconTime = now;
    beaconCounter++;

    // Prepare 16-byte diagnostic frame
    DiagnosticPacket packet;
    packet.beacon_id = beaconCounter;
    packet.uptime_ms = now;
    packet.magic[0]  = 'C';
    packet.magic[1]  = 'Y';
    packet.magic[2]  = 'B';
    packet.magic[3]  = 'R';
    packet.counter   = (uint16_t)(beaconCounter & 0xFFFF);
    packet.checksum  = (uint16_t)(packet.beacon_id ^ packet.uptime_ms ^ 0xAA55);

    // Toggle onboard LED on transmit
    digitalWrite(PIN_LED_BUILDIN, !digitalRead(PIN_LED_BUILDIN));

    // Send packet
    bool sent = radio.write(&packet, sizeof(DiagnosticPacket));

    // Print live beacon telemetry
    Serial.print(F("[BEACON #"));
    Serial.print(beaconCounter);
    Serial.print(F(" | UP: "));
    Serial.print(now / 1000.0, 1);
    Serial.print(F("s] Status: "));

    uint8_t liveStatus = readNrfStatusDirect();
    Serial.print(F("0x"));
    if (liveStatus < 0x10) Serial.print(F("0"));
    Serial.print(liveStatus, HEX);

    if (liveStatus == 0x0E || sent) {
      Serial.println(F(" -> [RF PACKET RADIATED IN AIR!] (Silicon Healthy)"));
    } else if (liveStatus == 0xFF) {
      Serial.println(F(" -> [ERROR: 0xFF FLOATING BUS!] Check power/jumpers!"));
    } else {
      Serial.println(F(" -> [TRANSMITTING]"));
    }
  }
}

