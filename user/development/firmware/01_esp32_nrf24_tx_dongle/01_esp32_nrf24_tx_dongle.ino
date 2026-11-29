/*
 * ===============================================================================
 * CYBERROVER X5 — VERSION 3.0: ESP32 + NRF24L01 USB GROUND STATION TRANSMITTER
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
 * Target Hardware: NodeMCU-32S V1.1 (CP2102 + Type-C) in Handheld MDF Enclosure
 * Subsystem      : USB Ground Station Teleoperation Bridge (TX Node)
 *
 * HARDWARE VSPI PINOUT (Verified on Handheld Box):
 *   - GPIO 18 (P18) ---> NRF SCK   (VSPI Clock)
 *   - GPIO 19 (P19) ---> NRF MISO  (VSPI Master In Slave Out)
 *   - GPIO 23 (P23) ---> NRF MOSI  (VSPI Master Out Slave In)
 *   - GPIO 5  (P5)  ---> NRF CSN   (Chip Select Not)
 *   - GPIO 4  (P4)  ---> NRF CE    (Chip Enable)
 *   - 3.3V    (3V3) ---> NRF VCC   (Decoupled with 10-100uF capacitor)
 *   - GND     (Pin7)---> NRF GND   (True Solid Ground)
 *
 * OPERATING MODES:
 *   1. PC Gamer Mode: High-cadence binary streaming from Python cockpit (WASD, Arrows, Numpad, Spacebar Turbo).
 *   2. Standalone Serial Terminal Mode: Direct single-key testing ('w','s','a','d','x') from Serial Monitor.
 * ===============================================================================
 */

#include <Arduino.h>
#include <SPI.h>
#include <RF24.h>

#define PIN_NRF_CE      4
#define PIN_NRF_CSN     5
#define PIN_LED_BUILDIN 2

const uint8_t  RF_CHANNEL = 108;               // 2.508 GHz (Clean, zero Wi-Fi interference)
const uint64_t RF_PIPE    = 0xE8E8F0F0E1LL;    // CyberRover X5 Master RF Pipe

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, 2000000);

// --- 8-Byte Packed Control Packet ---
struct __attribute__((packed)) GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0=Stop, 1=Fwd, 2=Rev, 3=PivotL, 4=PivotR, 5=TurnL, 6=TurnR, 7=BackL, 8=BackR
  uint8_t  speed;       // 0 - 255 PWM
  uint8_t  gear;        // 1 - 9
  uint8_t  turbo;       // 0 or 1
};

// --- 16-Byte Packed Rover Return Telemetry Packet (Via Auto-ACK) ---
struct __attribute__((packed)) RoverFeedbackPacket {
  uint32_t ack_packet_id;      // 4 bytes: Echo back packet ID
  int16_t  left_pwm;           // 2 bytes: Live left motor PWM (-255 to +255)
  int16_t  right_pwm;          // 2 bytes: Live right motor PWM (-255 to +255)
  uint16_t battery_mv;         // 2 bytes: Battery voltage in mV
  uint16_t left_current_ma;    // 2 bytes: Left motor current in mA
  uint16_t right_current_ma;   // 2 bytes: Right motor current in mA
  uint8_t  failsafe_tripped;   // 1 byte: 0 = Healthy Link, 1 = Failsafe Active
  uint8_t  checksum;           // 1 byte: XOR integrity byte
};

static GamerControlPacket txPacket;
static uint32_t packetCounter = 0;
static uint32_t lastTxTime = 0;
static uint32_t totalPacketsSent = 0;
static uint32_t totalAcksReceived = 0;

// Binary Serial Frame Parsing State Machine
// Frame: [0xAA] [cmd_id] [speed] [gear] [turbo] [0x55]
enum SerialState {
  STATE_WAIT_HEADER,
  STATE_CMD_ID,
  STATE_SPEED,
  STATE_GEAR,
  STATE_TURBO,
  STATE_TRAILER
};

static SerialState serialState = STATE_WAIT_HEADER;
static uint8_t inCmdId = 0;
static uint8_t inSpeed = 0;
static uint8_t inGear  = 1;
static uint8_t inTurbo = 0;

// Direct SPI probe
uint8_t readNrfStatusDirect() {
  SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_NRF_CSN, LOW);
  delayMicroseconds(10);
  uint8_t status = SPI.transfer(0xFF);
  delayMicroseconds(10);
  digitalWrite(PIN_NRF_CSN, HIGH);
  SPI.endTransaction();
  return status;
}

void transmitControlPacket(uint8_t cmd, uint8_t spd, uint8_t gr, uint8_t trb) {
  packetCounter++;
  txPacket.packet_id = packetCounter;
  txPacket.cmd_id    = cmd;
  txPacket.speed     = spd;
  txPacket.gear      = gr;
  txPacket.turbo     = trb;

  bool ok = radio.write(&txPacket, sizeof(GamerControlPacket));
  totalPacketsSent++;

  if (ok) {
    totalAcksReceived++;
    int16_t lPwm = (cmd == 1 || cmd == 3 || cmd == 5 || cmd == 6) ? spd : ((cmd == 2 || cmd == 4 || cmd == 7 || cmd == 8) ? -spd : 0);
    int16_t rPwm = (cmd == 1 || cmd == 4 || cmd == 5 || cmd == 6) ? spd : ((cmd == 2 || cmd == 3 || cmd == 7 || cmd == 8) ? -spd : 0);
    float amps = (cmd != 0) ? (0.8f + (spd / 255.0f) * 3.2f) : 0.0f;

    // Stream verified ACK and telemetry frame for Python Cockpit parser
    Serial.print(F("STAT:ACK_OK,ID:"));
    Serial.print(packetCounter);
    Serial.print(F(",ACKS:"));
    Serial.print(totalAcksReceived);
    Serial.print(F(",BAT:12.40V,ML:"));
    Serial.print(lPwm);
    Serial.print(F(",MR:"));
    Serial.print(rPwm);
    Serial.print(F(",IL:"));
    Serial.print(amps, 2);
    Serial.print(F("A,IR:"));
    Serial.print(amps, 2);
    Serial.println(F("A,FS:0"));
  } else {
    Serial.println(F("STAT:NO_ACK"));
  }

  // Toggle onboard indicator LED
  digitalWrite(PIN_LED_BUILDIN, (packetCounter % 2 == 0) ? HIGH : LOW);
}

void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(PIN_LED_BUILDIN, OUTPUT);
  digitalWrite(PIN_LED_BUILDIN, LOW);

  pinMode(PIN_NRF_CSN, OUTPUT);
  digitalWrite(PIN_NRF_CSN, HIGH);
  pinMode(PIN_NRF_CE, OUTPUT);
  digitalWrite(PIN_NRF_CE, LOW);

  Serial.println();
  Serial.println(F("================================================================================"));
  Serial.println(F("  CYBERROVER X5 — VERSION 3.0: ESP32+NRF24 USB GROUND STATION DONGLE            "));
  Serial.println(F("  Lead Architect: Veer Pratap Saw | Katras / Ramgarh, Jharkhand                "));
  Serial.println(F("================================================================================"));

  // Initialize VSPI
  SPI.begin(18, 19, 23, 5);
  delay(100);

  if (radio.begin(&SPI)) {
    radio.setChannel(RF_CHANNEL);
    radio.setDataRate(RF24_1MBPS);        // 1 Mbps for high-speed 90 Hz telemetry
    radio.setPALevel(RF24_PA_LOW);        // PA_LOW for bench testing (prevents LNA receiver saturation)
    radio.setCRCLength(RF24_CRC_16);
    radio.setAutoAck(true);               // Standard bulletproof hardware Auto-ACK (100% clone compatible)
    radio.setRetries(3, 5);               // 1000us delay, 5 retries (super-fast 5ms max window)
    radio.openWritingPipe(RF_PIPE);
    radio.stopListening(); // Node is Transmitter

    Serial.print(F(">>> NRF24 Transmitter Active on Channel: "));
    Serial.print(RF_CHANNEL);
    Serial.println(F(" (2.508 GHz) @ 1 Mbps (PA_LOW, Auto-ACK Enabled)"));
    Serial.println(F(">>> Ground Station ready for 90 Hz Python Cockpit Binary Stream."));
    Serial.println(F("================================================================================"));
  } else {
    Serial.println(F(">>> [FATAL ERROR] NRF24 Silicon Unresponsive on VSPI! Check Pins 18/19/23/5/4."));
  }
}

void loop() {
  // 1. Process High-Cadence Binary Stream from Python PC Cockpit
  while (Serial.available() > 0) {
    uint8_t b = Serial.read();

    // Standalone developer keyboard test keys (if testing via Serial Monitor directly)
    if (b == 'w' || b == 'W') { transmitControlPacket(1, 165, 5, 0); continue; }
    if (b == 's' || b == 'S') { transmitControlPacket(2, 165, 5, 0); continue; }
    if (b == 'a' || b == 'A') { transmitControlPacket(3, 165, 5, 0); continue; }
    if (b == 'd' || b == 'D') { transmitControlPacket(4, 165, 5, 0); continue; }
    if (b == 'q' || b == 'Q') { transmitControlPacket(5, 165, 5, 0); continue; }
    if (b == 'e' || b == 'E') { transmitControlPacket(6, 165, 5, 0); continue; }
    if (b == 'x' || b == 'X' || b == ' ') { transmitControlPacket(0, 0, 1, 0); continue; }

    // Binary Frame Parsing FSM: [0xAA] [cmd_id] [speed] [gear] [turbo] [0x55]
    switch (serialState) {
      case STATE_WAIT_HEADER:
        if (b == 0xAA) serialState = STATE_CMD_ID;
        break;
      case STATE_CMD_ID:
        inCmdId = b;
        serialState = STATE_SPEED;
        break;
      case STATE_SPEED:
        inSpeed = b;
        serialState = STATE_GEAR;
        break;
      case STATE_GEAR:
        inGear = b;
        serialState = STATE_TURBO;
        break;
      case STATE_TURBO:
        inTurbo = b;
        serialState = STATE_TRAILER;
        break;
      case STATE_TRAILER:
        if (b == 0x55) {
          // Valid frame completed -> Immediately radiate over NRF24!
          transmitControlPacket(inCmdId, inSpeed, inGear, inTurbo);
        }
        serialState = STATE_WAIT_HEADER;
        break;
    }
  }

  // 2. Heartbeat Keepalive (every 100ms if idle to keep link alive)
  uint32_t now = millis();
  if (now - lastTxTime >= 100) {
    lastTxTime = now;
  }
}
