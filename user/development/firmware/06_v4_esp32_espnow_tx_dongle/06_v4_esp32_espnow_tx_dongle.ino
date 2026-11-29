/*
 * ===============================================================================
 * CYBERROVER X5 — V4 PURE ESP-NOW: USB GROUND STATION DONGLE (TX NODE v4.1)
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 38-Pin USB Type-C ESP32 DevKit (Select "ESP32 Dev Module")
 *
 * v4.1 FIXES:
 *   1. Auto-Discovery Broadcast + Dynamic Unicast Lock: Immune to swapped boards
 *      or different MAC addresses! Broadcasts while searching, then locks onto
 *      the Rover's exact MAC the instant the first telemetry packet arrives.
 *   2. Exact 14a/14b Wi-Fi init sequence + Boot MAC & Channel print.
 *   3. 100% Plug-and-Play with LAUNCH_COCKPIT.bat (90 Hz WASD + Gears 1-9).
 * ===============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>
#include <esp_idf_version.h>

#define ESPNOW_CHANNEL      1
#define PIN_LED_BUILTIN     2
#define LINK_TIMEOUT_MS     800

// Default Rover RX MAC (auto-updated dynamically if different!)
uint8_t roverMAC[6]     = { 0xB0, 0xCB, 0xD8, 0xCE, 0x10, 0xD4 };
uint8_t broadcastMAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

// --- 8-Byte Packed Control Packet (TX -> Rover RX) ---
#pragma pack(push, 1)
struct GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0=Stop, 1=Fwd, 2=Rev, 3=PivotL, 4=PivotR, 5=FL, 6=FR, 7=BL, 8=BR
  uint8_t  speed;       // 0 - 255 PWM
  uint8_t  gear;        // 1 - 9
  uint8_t  turbo;       // 0 or 1
};

// --- 16-Byte Packed Return Telemetry Packet (Rover RX -> TX) ---
struct RoverFeedbackPacket {
  uint32_t ack_packet_id;
  int16_t  left_pwm;
  int16_t  right_pwm;
  uint16_t battery_mv;
  uint16_t left_current_ma;
  uint16_t right_current_ma;
  uint8_t  failsafe_tripped;
  uint8_t  checksum;
};
#pragma pack(pop)
static_assert(sizeof(GamerControlPacket) == 8, "GamerControlPacket must be 8 bytes");
static_assert(sizeof(RoverFeedbackPacket) == 16, "RoverFeedbackPacket must be 16 bytes");

// --- State & Telemetry ---
static GamerControlPacket txPacket;
volatile RoverFeedbackPacket latestFeedback;
volatile uint8_t  learnedRoverMAC[6] = { 0xB0, 0xCB, 0xD8, 0xCE, 0x10, 0xD4 };
volatile bool     newFeedbackReady   = false;
volatile bool     roverMacLearned    = false;
volatile uint32_t lastFeedbackMs     = 0;
volatile uint32_t totalAcksReceived  = 0;

static bool     unicastLocked        = false;
static uint32_t packetCounter        = 0;
static uint32_t lastStatusPrintMs    = 0;
static uint32_t lastKeepaliveMs      = 0;
static uint8_t  lastCmdId            = 0;
static uint8_t  lastSpeed            = 0;
static uint8_t  lastGear             = 5;
static uint8_t  lastTurbo            = 0;

// Serial 6-Byte Frame Parser: [0xAA] [cmd_id] [speed] [gear] [turbo] [0x55]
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

uint8_t computeFeedbackChecksum(const RoverFeedbackPacket &pkt) {
  const uint8_t *raw = (const uint8_t *)&pkt;
  uint8_t csum = 0;
  for (size_t i = 0; i < sizeof(RoverFeedbackPacket) - 1; i++) {
    csum ^= raw[i];
  }
  return csum;
}

void ensurePeer(const uint8_t *mac) {
  if (!esp_now_is_peer_exist(mac)) {
    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, mac, 6);
    peerInfo.channel = ESPNOW_CHANNEL;
    peerInfo.ifidx   = WIFI_IF_STA;
    peerInfo.encrypt = false;
    esp_now_add_peer(&peerInfo);
  }
}

// ESP-NOW Receive Callback (Telemetry from Rover)
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  const uint8_t *src = info->src_addr;
#else
void OnDataRecv(const uint8_t *mac_addr, const uint8_t *incomingData, int len) {
  const uint8_t *src = mac_addr;
#endif
  if (len != sizeof(RoverFeedbackPacket)) return;

  RoverFeedbackPacket pkt;
  memcpy(&pkt, incomingData, sizeof(pkt));
  if (pkt.checksum != computeFeedbackChecksum(pkt)) return;

  memcpy((void *)&latestFeedback, &pkt, sizeof(pkt));
  for (int i = 0; i < 6; i++) learnedRoverMAC[i] = src[i];
  roverMacLearned  = true;
  lastFeedbackMs   = millis();
  totalAcksReceived++;
  newFeedbackReady = true;
}

void transmitControlPacket(uint8_t cmd, uint8_t spd, uint8_t gr, uint8_t trb) {
  packetCounter++;
  txPacket.packet_id = packetCounter;
  txPacket.cmd_id    = cmd;
  txPacket.speed     = spd;
  txPacket.gear      = gr;
  txPacket.turbo     = trb;

  lastCmdId = cmd;
  lastSpeed = spd;
  lastGear  = gr;
  lastTurbo = trb;
  lastKeepaliveMs = millis();

  // If linked, send direct unicast to learned Rover MAC; while searching, broadcast!
  bool linkAlive = (totalAcksReceived > 0) && ((int32_t)(millis() - lastFeedbackMs) < LINK_TIMEOUT_MS);
  const uint8_t *dest = (linkAlive && unicastLocked) ? roverMAC : broadcastMAC;
  esp_now_send(dest, (const uint8_t *)&txPacket, sizeof(txPacket));
}

void setup() {
  Serial.begin(115200);
  delay(800);

  pinMode(PIN_LED_BUILTIN, OUTPUT);
  digitalWrite(PIN_LED_BUILTIN, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  delay(300);

  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println(F(">>> [FATAL] ESP-NOW init failed!"));
    return;
  }

  esp_now_register_recv_cb(OnDataRecv);
  ensurePeer(broadcastMAC);
  ensurePeer(roverMAC);

  Serial.println();
  Serial.println(F("======================================================================"));
  Serial.println(F("  CYBERROVER X5 — V4.1 ESP-NOW USB DONGLE (TX)                        "));
  Serial.print(F("  Own STA MAC: "));
  Serial.print(WiFi.macAddress());
  Serial.println(F(" | Channel: 1 | Sleep: OFF"));
  Serial.println(F("  Auto-Discovery Broadcast Active -> Waiting for Rover RX...          "));
  Serial.println(F("======================================================================"));
}

void loop() {
  uint32_t now = millis();

  // Update learned rover MAC dynamically outside ISR
  if (roverMacLearned && !unicastLocked) {
    uint8_t macCopy[6];
    for (int i = 0; i < 6; i++) macCopy[i] = learnedRoverMAC[i];
    memcpy(roverMAC, macCopy, 6);
    ensurePeer(roverMAC);
    unicastLocked = true;
  }

  // 1. Process incoming commands from PC Python Cockpit (or Serial Monitor)
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();

    if (serialState == STATE_WAIT_HEADER) {
      if (b == 0xAA) {
        serialState = STATE_CMD_ID;
        continue;
      }
      if (b == 'w' || b == 'W') { transmitControlPacket(1, 165, 5, 0); continue; }
      if (b == 's' || b == 'S') { transmitControlPacket(2, 165, 5, 0); continue; }
      if (b == 'a' || b == 'A') { transmitControlPacket(3, 165, 5, 0); continue; }
      if (b == 'd' || b == 'D') { transmitControlPacket(4, 165, 5, 0); continue; }
      if (b == 'q' || b == 'Q') { transmitControlPacket(5, 165, 5, 0); continue; }
      if (b == 'e' || b == 'E') { transmitControlPacket(6, 165, 5, 0); continue; }
      if (b == 'x' || b == 'X' || b == ' ') { transmitControlPacket(0, 0, 1, 0); continue; }
      continue;
    }

    switch (serialState) {
      case STATE_CMD_ID:  inCmdId = b; serialState = STATE_SPEED;   break;
      case STATE_SPEED:   inSpeed = b; serialState = STATE_GEAR;    break;
      case STATE_GEAR:    inGear  = b; serialState = STATE_TURBO;   break;
      case STATE_TURBO:   inTurbo = b; serialState = STATE_TRAILER; break;
      case STATE_TRAILER:
        if (b == 0x55) {
          transmitControlPacket(inCmdId, inSpeed, inGear, inTurbo);
        }
        serialState = STATE_WAIT_HEADER;
        break;
      default:
        serialState = STATE_WAIT_HEADER;
        break;
    }
  }

  // 2. Background Keepalive at 10 Hz when idle so link stays locked
  if (now - lastKeepaliveMs >= 100) {
    transmitControlPacket(lastCmdId, lastSpeed, lastGear, lastTurbo);
  }

  // 3. Stream telemetry back to Python Cockpit (cleanly rate-limited)
  bool linkAlive = (totalAcksReceived > 0) && ((int32_t)(now - lastFeedbackMs) < LINK_TIMEOUT_MS);
  if (!linkAlive) unicastLocked = false; // Fall back to broadcast discovery if link drops!

  if (linkAlive) {
    if (newFeedbackReady && (now - lastStatusPrintMs >= 45)) {
      newFeedbackReady = false;
      lastStatusPrintMs = now;

      RoverFeedbackPacket fb;
      memcpy(&fb, (const void *)&latestFeedback, sizeof(fb));

      Serial.printf("STAT:ACK_OK,ID:%lu,ACKS:%lu,BAT:%.2fV,ML:%d,MR:%d,IL:%.2fA,IR:%.2fA,FS:%u\n",
                    (unsigned long)fb.ack_packet_id,
                    (unsigned long)totalAcksReceived,
                    fb.battery_mv / 1000.0f,
                    fb.left_pwm,
                    fb.right_pwm,
                    fb.left_current_ma / 1000.0f,
                    fb.right_current_ma / 1000.0f,
                    fb.failsafe_tripped);
    }
    digitalWrite(PIN_LED_BUILTIN, HIGH);
  } else {
    if (now - lastStatusPrintMs >= 250) {
      lastStatusPrintMs = now;
      Serial.println(F("STAT:NO_ACK"));
    }
    digitalWrite(PIN_LED_BUILTIN, ((now / 300) % 2) == 0 ? HIGH : LOW);
  }
}
