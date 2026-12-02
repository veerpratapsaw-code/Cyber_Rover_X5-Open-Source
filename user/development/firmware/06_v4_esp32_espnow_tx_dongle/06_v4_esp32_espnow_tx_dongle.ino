/*
 * ===============================================================================
 * CYBERROVER X5 — V4.3 COMMERCIAL ESP-NOW: USB GROUND STATION DONGLE (TX NODE)
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 38-Pin USB Type-C ESP32 DevKit (Select "ESP32 Dev Module")
 *
 * V4.3 FEATURES:
 *   1. 8-Byte Serial Frame from PC: [0xAA][cmd][arg1][arg2][flags][aux][seq][0x55]
 *   2. 10-Byte ESP-NOW Control Packet -> Rover RX (with Aux Lights/Siren & pc_seq)
 *   3. 18-Byte Return Telemetry Packet <- Rover RX (echoes exact pc_seq for true
 *      end-to-end RTT latency measurement in ms + rover overload/battery flags!)
 *   4. Auto-Discovery Broadcast + Dynamic Unicast Lock + WIFI_PS_NONE zero-lag.
 * ===============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>
#include <esp_idf_version.h>

#define ESPNOW_CHANNEL             1
#define PIN_LED_BUILTIN            2
#define LINK_TIMEOUT_MS            800
#define FAST_BROADCAST_FALLBACK_MS 250
#define KEEPALIVE_INTERVAL_MS      40   // 25 Hz keepalive prevents 500-650ms failsafe starvation

// Default Rover RX MAC (auto-updated dynamically if different!)
uint8_t roverMAC[6]     = { 0xB0, 0xCB, 0xD8, 0xCE, 0x10, 0xD4 };
uint8_t broadcastMAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

// --- 10-Byte Packed Control Packet (TX -> Rover RX) ---
#pragma pack(push, 1)
struct GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0..8 = Discrete, 9 = Ares Analog
  uint8_t  speed;       // speed (0..8) or left_pwm (9)
  uint8_t  gear;        // gear (0..8) or right_pwm (9)
  uint8_t  turbo;       // bit0..2=dir/turbo, bit3=revBeep, bit4=hornHold
  uint8_t  aux_cmd;     // bits0-2=lightMode, bits3-5=hornType, bit6=policeMode
  uint8_t  pc_seq;      // Rolling sequence byte from PC for true RTT latency
};

// --- 18-Byte Packed Return Telemetry Packet (Rover RX -> TX) ---
struct RoverFeedbackPacket {
  uint32_t ack_packet_id;
  int16_t  left_pwm;
  int16_t  right_pwm;
  uint16_t battery_mv;
  uint16_t left_current_ma;
  uint16_t right_current_ma;
  uint8_t  failsafe_tripped;
  uint8_t  echo_pc_seq;
  uint8_t  rover_flags; // bit0=highLoad, bit1=lowBat
  uint8_t  checksum;
};
#pragma pack(pop)
static_assert(sizeof(GamerControlPacket) == 10, "GamerControlPacket must be 10 bytes");
static_assert(sizeof(RoverFeedbackPacket) == 18, "RoverFeedbackPacket must be 18 bytes");

// --- State & Telemetry ---
portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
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
static uint8_t  lastAuxCmd           = 0;
static uint8_t  lastPcSeq            = 0;

// Serial 8-Byte Frame Parser: [0xAA][cmd][arg1][arg2][flags][aux][seq][0x55]
enum SerialState {
  STATE_WAIT_HEADER,
  STATE_CMD_ID,
  STATE_SPEED,
  STATE_GEAR,
  STATE_TURBO,
  STATE_AUX,
  STATE_SEQ,
  STATE_TRAILER
};

static SerialState serialState = STATE_WAIT_HEADER;
static uint8_t inCmdId = 0;
static uint8_t inSpeed = 0;
static uint8_t inGear  = 1;
static uint8_t inTurbo = 0;
static uint8_t inAux   = 0;
static uint8_t inSeq   = 0;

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

  portENTER_CRITICAL_ISR(&rxMux);
  memcpy((void *)&latestFeedback, &pkt, sizeof(pkt));
  for (int i = 0; i < 6; i++) learnedRoverMAC[i] = src[i];
  roverMacLearned  = true;
  lastFeedbackMs   = millis();
  totalAcksReceived++;
  newFeedbackReady = true;
  portEXIT_CRITICAL_ISR(&rxMux);
}

void transmitControlPacket(uint8_t cmd, uint8_t spd, uint8_t gr, uint8_t trb, uint8_t aux, uint8_t seq) {
  packetCounter++;
  txPacket.packet_id = packetCounter;
  txPacket.cmd_id    = cmd;
  txPacket.speed     = spd;
  txPacket.gear      = gr;
  txPacket.turbo     = trb;
  txPacket.aux_cmd   = aux;
  txPacket.pc_seq    = seq;

  lastCmdId       = cmd;
  lastSpeed       = spd;
  lastGear        = gr;
  lastTurbo       = trb;
  lastAuxCmd      = aux;
  lastPcSeq       = seq;
  lastKeepaliveMs = millis();

  uint32_t fbAge = millis() - lastFeedbackMs;
  bool fastUnicastOk = (totalAcksReceived > 0) && ((int32_t)fbAge < FAST_BROADCAST_FALLBACK_MS);
  const uint8_t *dest = (fastUnicastOk && unicastLocked) ? roverMAC : broadcastMAC;
  esp_err_t err = esp_now_send(dest, (const uint8_t *)&txPacket, sizeof(txPacket));
  if (err != ESP_OK) {
    // Immediate broadcast fallback if unicast TX queue backed up during EMI/shock
    unicastLocked = false;
    esp_now_send(broadcastMAC, (const uint8_t *)&txPacket, sizeof(txPacket));
  }
}

void setup() {
  Serial.begin(921600);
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
  Serial.println(F("  CYBERROVER X5 — V4.4 ZERO-LATENCY DIRECT ESP-NOW USB DONGLE (TX)    "));
  Serial.print(F("  Own STA MAC: "));
  Serial.print(WiFi.macAddress());
  Serial.println(F(" | Ch:1 | 921600 Baud | Direct Zero-Queue Mode"));
  Serial.println(F("======================================================================"));
}

void loop() {
  uint32_t now = millis();

  if (roverMacLearned && !unicastLocked) {
    uint8_t macCopy[6];
    portENTER_CRITICAL(&rxMux);
    for (int i = 0; i < 6; i++) macCopy[i] = learnedRoverMAC[i];
    portEXIT_CRITICAL(&rxMux);
    memcpy(roverMAC, macCopy, 6);
    ensurePeer(roverMAC);
    unicastLocked = true;
  }

  // 1. Drain Serial & Keep ONLY the Freshest 8-Byte Frame (Zero USB Queue Lag!)
  bool hasFreshFrame = false;
  uint8_t freshCmd = 0, freshSpd = 0, freshGear = 1, freshTrb = 0, freshAux = 0, freshSeq = 0;

  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();

    if (serialState == STATE_WAIT_HEADER) {
      if (b == 0xAA) {
        serialState = STATE_CMD_ID;
        continue;
      }
      // Quick Arduino Serial Monitor test keys
      if (b == 'w' || b == 'W') { transmitControlPacket(1, 165, 5, 0, lastAuxCmd, 0); continue; }
      if (b == 's' || b == 'S') { transmitControlPacket(2, 165, 5, 0, lastAuxCmd, 0); continue; }
      if (b == 'a' || b == 'A') { transmitControlPacket(3, 165, 5, 0, lastAuxCmd, 0); continue; }
      if (b == 'd' || b == 'D') { transmitControlPacket(4, 165, 5, 0, lastAuxCmd, 0); continue; }
      if (b == 'x' || b == 'X' || b == ' ') { transmitControlPacket(0, 0, 1, 0, lastAuxCmd, 0); continue; }
      continue;
    }

    switch (serialState) {
      case STATE_CMD_ID:  inCmdId = b; serialState = STATE_SPEED;   break;
      case STATE_SPEED:   inSpeed = b; serialState = STATE_GEAR;    break;
      case STATE_GEAR:    inGear  = b; serialState = STATE_TURBO;   break;
      case STATE_TURBO:   inTurbo = b; serialState = STATE_AUX;     break;
      case STATE_AUX:     inAux   = b; serialState = STATE_SEQ;     break;
      case STATE_SEQ:     inSeq   = b; serialState = STATE_TRAILER; break;
      case STATE_TRAILER:
        if (b == 0x55) {
          freshCmd  = inCmdId;
          freshSpd  = inSpeed;
          freshGear = inGear;
          freshTrb  = inTurbo;
          freshAux  = inAux;
          freshSeq  = inSeq;
          hasFreshFrame = true;
        }
        serialState = STATE_WAIT_HEADER;
        break;
      default:
        serialState = STATE_WAIT_HEADER;
        break;
    }
  }

  if (hasFreshFrame) {
    transmitControlPacket(freshCmd, freshSpd, freshGear, freshTrb, freshAux, freshSeq);
  }

  // 2. Background Keepalive at 25 Hz when idle (faster recovery after shock/EMI drops)
  if (now - lastKeepaliveMs >= KEEPALIVE_INTERVAL_MS) {
    transmitControlPacket(lastCmdId, lastSpeed, lastGear, lastTurbo, lastAuxCmd, lastPcSeq);
  }

  // 3. Immediate Zero-Hold Telemetry Print to PC Cockpit
  uint32_t fbAge = now - lastFeedbackMs;
  bool linkAlive = (totalAcksReceived > 0) && ((int32_t)fbAge < LINK_TIMEOUT_MS);
  if (!linkAlive || (int32_t)fbAge >= FAST_BROADCAST_FALLBACK_MS) unicastLocked = false;

  if (linkAlive) {
    if (newFeedbackReady) {
      RoverFeedbackPacket fb;
      uint32_t acksCopy;
      portENTER_CRITICAL(&rxMux);
      newFeedbackReady = false;
      memcpy(&fb, (const void *)&latestFeedback, sizeof(fb));
      acksCopy = totalAcksReceived;
      portEXIT_CRITICAL(&rxMux);
      lastStatusPrintMs = now;

      Serial.printf("STAT:ACK_OK,ID:%lu,ACKS:%lu,SEQ:%u,BAT:%.2fV,ML:%d,MR:%d,IL:%.2fA,IR:%.2fA,FS:%u,RF:%u\n",
                    (unsigned long)fb.ack_packet_id,
                    (unsigned long)acksCopy,
                    fb.echo_pc_seq,
                    fb.battery_mv / 1000.0f,
                    fb.left_pwm,
                    fb.right_pwm,
                    fb.left_current_ma / 1000.0f,
                    fb.right_current_ma / 1000.0f,
                    fb.failsafe_tripped,
                    fb.rover_flags);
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
