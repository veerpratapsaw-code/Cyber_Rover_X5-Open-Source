/*
 * ===============================================================================
 * CYBERROVER X5 — V4.1 PURE ESP-NOW: 30-PIN ESP32 ROVER RECEIVER & SUPERVISOR
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 30-Pin Micro-USB ESP32 DevKit V1 (Select "ESP32 Dev Module")
 *
 * v4.1 FIXES:
 *   1. Exact 14a/14b Wi-Fi init sequence + Boot MAC print + 1s Waiting Heartbeat.
 *   2. Dynamic Auto-Pairing: Accepts packets from ANY TX MAC (or broadcast) and
 *      automatically registers the sender's real MAC for instant return feedback!
 *   3. Preserves Veer's exact Zero-PCB pins: L[32,33,IS=34] | R[26,25,IS=35].
 * ===============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>
#include <esp_idf_version.h>

// --- Verified Rover Hardware Pinout ---
#define PIN_LEFT_IS     34
#define PIN_RIGHT_IS    35
#define PIN_LEFT_RPWM   32
#define PIN_LEFT_LPWM   33
#define PIN_RIGHT_RPWM  26
#define PIN_RIGHT_LPWM  25
#define PIN_STATUS_LED  2
#define PIN_AUX_LED     19    // 12V LED Headlight (via TIP122 + 1k)
#define PIN_AUX_BUZZER  18    // 12V Buzzer Horn   (via TIP122 + 1k + 1N4007)
#define PIN_VBAT_ADC    36    // Optional 3S Voltage Divider (33k + 10k) on VP

// Flip to 'true' once you connect the 33k + 10k voltage divider to GPIO 36 (VP)
#define ENABLE_BATTERY_SENSE false
#define VBAT_DIVIDER_RATIO   4.30f // (33k + 10k) / 10k

// --- PWM Configuration (Core v2.x & v3.x compatible) ---
#define PWM_FREQ_HZ     10000
#define PWM_RES_BITS    8
#define CH_L_RPWM       0
#define CH_L_LPWM       1
#define CH_R_RPWM       2
#define CH_R_LPWM       3

// --- Radio & Safety Configuration ---
#define ESPNOW_CHANNEL       1
#define FAILSAFE_TIMEOUT_MS  500

uint8_t activePeerMAC[6] = { 0x08, 0xF9, 0xE0, 0x9D, 0xF1, 0xC4 };
bool    peerAdded        = false;

// --- Ramping & Powertrain Constants ---
const float MIN_START_PWM        = 48.0f;
const float ACCEL_STEP           = 8.0f;
const float DECEL_STEP           = 22.0f;
const uint32_t REVERSAL_DWELL_MS = 35;
const float IS_AMPS_PER_VOLT     = 8.5f;  // Calibrated BTS7960 average current scale (with 10-cycle PWM averaging)

// --- 8-Byte Packed Control Packet ---
#pragma pack(push, 1)
struct GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0=Stop, 1=Fwd, 2=Rev, 3=PivotL, 4=PivotR, 5=FL, 6=FR, 7=BL, 8=BR
  uint8_t  speed;       // 0 - 255 PWM
  uint8_t  gear;        // 1 - 9
  uint8_t  turbo;       // 0 or 1
};

// --- 16-Byte Packed Return Telemetry Packet ---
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

// --- Shared ISR / Loop Buffers ---
volatile GamerControlPacket rxPacket;
volatile bool     newRadioPacket     = false;
volatile uint32_t lastPacketMs       = 0;
volatile uint32_t totalPacketsRx     = 0;
volatile uint8_t  incomingSrcMac[6]  = { 0x08, 0xF9, 0xE0, 0x9D, 0xF1, 0xC4 };

// --- Motion & Telemetry State ---
static int16_t  targetSpeedLeft      = 0;
static int16_t  targetSpeedRight     = 0;
static float    actualSpeedLeft      = 0.0f;
static float    actualSpeedRight     = 0.0f;
static int8_t   lastDirLeft          = 0;
static int8_t   lastDirRight         = 0;
static uint32_t leftReversalTimer    = 0;
static uint32_t rightReversalTimer   = 0;

static float    filteredLeftCurrent  = 0.0f;
static float    filteredRightCurrent = 0.0f;
static uint32_t lastAckPacketId      = 0;
static bool     failsafeActive       = true;

static uint32_t lastRampTick         = 0;
static uint32_t lastAdcTick          = 0;
static uint32_t lastFeedbackTxTick   = 0;
static uint32_t lastLogTick          = 0;

// Serial0 OTG Backup Frame Parser (for future Phase 4 Phone 5G bridge!)
enum SerialState { S_WAIT, S_CMD, S_SPD, S_GEAR, S_TURBO, S_END };
static SerialState otgState = S_WAIT;
static uint8_t otgCmd = 0, otgSpd = 0, otgGear = 1, otgTurbo = 0;

void attachPwm(uint8_t pin, uint8_t ch) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcAttach(pin, PWM_FREQ_HZ, PWM_RES_BITS);
#else
  ledcSetup(ch, PWM_FREQ_HZ, PWM_RES_BITS);
  ledcAttachPin(pin, ch);
#endif
}

void writePwm(uint8_t pin, uint8_t ch, uint8_t val) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(pin, val);
#else
  ledcWrite(ch, val);
#endif
}

uint8_t computeFeedbackChecksum(const RoverFeedbackPacket &pkt) {
  const uint8_t *raw = (const uint8_t *)&pkt;
  uint8_t csum = 0;
  for (size_t i = 0; i < sizeof(RoverFeedbackPacket) - 1; i++) {
    csum ^= raw[i];
  }
  return csum;
}

void writeMotorHardware(int16_t leftPwm, int16_t rightPwm) {
  leftPwm  = constrain(leftPwm, -255, 255);
  rightPwm = constrain(rightPwm, -255, 255);

  if (leftPwm > 0) {
    writePwm(PIN_LEFT_LPWM, CH_L_LPWM, 0);
    writePwm(PIN_LEFT_RPWM, CH_L_RPWM, (uint8_t)leftPwm);
  } else if (leftPwm < 0) {
    writePwm(PIN_LEFT_RPWM, CH_L_RPWM, 0);
    writePwm(PIN_LEFT_LPWM, CH_L_LPWM, (uint8_t)(-leftPwm));
  } else {
    writePwm(PIN_LEFT_RPWM, CH_L_RPWM, 0);
    writePwm(PIN_LEFT_LPWM, CH_L_LPWM, 0);
  }

  if (rightPwm > 0) {
    writePwm(PIN_RIGHT_LPWM, CH_R_LPWM, 0);
    writePwm(PIN_RIGHT_RPWM, CH_R_RPWM, (uint8_t)rightPwm);
  } else if (rightPwm < 0) {
    writePwm(PIN_RIGHT_RPWM, CH_R_RPWM, 0);
    writePwm(PIN_RIGHT_LPWM, CH_R_LPWM, (uint8_t)(-rightPwm));
  } else {
    writePwm(PIN_RIGHT_RPWM, CH_R_RPWM, 0);
    writePwm(PIN_RIGHT_LPWM, CH_R_LPWM, 0);
  }
}

void executeCommand(uint8_t cmd, uint8_t speed, uint8_t gearOrRight, uint8_t flags) {
  // Auxiliary 12V LED (bit 3 = 0x08) & 12V Buzzer (bit 4 = 0x10)
  digitalWrite(PIN_AUX_LED,    (flags & 0x08) ? HIGH : LOW);
  digitalWrite(PIN_AUX_BUZZER, (flags & 0x10) ? HIGH : LOW);

  if (cmd == 9) {
    // Proportional Dual-Stick / Trigger Analog Mode (Cosmic Byte Ares XInput)
    targetSpeedLeft  = (flags & 0x01) ? -(int16_t)speed       : (int16_t)speed;
    targetSpeedRight = (flags & 0x02) ? -(int16_t)gearOrRight : (int16_t)gearOrRight;
    return;
  }

  int16_t spd = (int16_t)speed;
  int16_t turnInner = (spd * 35) / 100;

  switch (cmd) {
    case 1: targetSpeedLeft =  spd;       targetSpeedRight =  spd;       break; // Forward
    case 2: targetSpeedLeft = -spd;       targetSpeedRight = -spd;       break; // Reverse
    case 3: targetSpeedLeft = -spd;       targetSpeedRight =  spd;       break; // Pivot Left
    case 4: targetSpeedLeft =  spd;       targetSpeedRight = -spd;       break; // Pivot Right
    case 5: targetSpeedLeft =  turnInner; targetSpeedRight =  spd;       break; // Front Left
    case 6: targetSpeedLeft =  spd;       targetSpeedRight =  turnInner; break; // Front Right
    case 7: targetSpeedLeft = -turnInner; targetSpeedRight = -spd;       break; // Back Left
    case 8: targetSpeedLeft = -spd;       targetSpeedRight = -turnInner; break; // Back Right
    case 0:
    default:
      targetSpeedLeft  = 0;
      targetSpeedRight = 0;
      break;
  }
}

void updateRampingEngine() {
  uint32_t now = millis();

  int8_t targetDirLeft = (targetSpeedLeft > 0) ? 1 : ((targetSpeedLeft < 0) ? -1 : 0);
  if (lastDirLeft != 0 && targetDirLeft != 0 && lastDirLeft != targetDirLeft) {
    if (leftReversalTimer == 0) leftReversalTimer = now;
    if (now - leftReversalTimer < REVERSAL_DWELL_MS) {
      targetSpeedLeft = 0;
    } else {
      leftReversalTimer = 0;
      lastDirLeft = targetDirLeft;
    }
  } else {
    lastDirLeft = targetDirLeft;
    leftReversalTimer = 0;
  }

  if (targetSpeedLeft != 0 && actualSpeedLeft == 0.0f) {
    actualSpeedLeft = (targetSpeedLeft > 0) ? MIN_START_PWM : -MIN_START_PWM;
  } else if (actualSpeedLeft < targetSpeedLeft) {
    actualSpeedLeft += (actualSpeedLeft >= 0) ? ACCEL_STEP : DECEL_STEP;
    if (actualSpeedLeft > targetSpeedLeft) actualSpeedLeft = targetSpeedLeft;
  } else if (actualSpeedLeft > targetSpeedLeft) {
    actualSpeedLeft -= (actualSpeedLeft <= 0) ? ACCEL_STEP : DECEL_STEP;
    if (actualSpeedLeft < targetSpeedLeft) actualSpeedLeft = targetSpeedLeft;
  }

  int8_t targetDirRight = (targetSpeedRight > 0) ? 1 : ((targetSpeedRight < 0) ? -1 : 0);
  if (lastDirRight != 0 && targetDirRight != 0 && lastDirRight != targetDirRight) {
    if (rightReversalTimer == 0) rightReversalTimer = now;
    if (now - rightReversalTimer < REVERSAL_DWELL_MS) {
      targetSpeedRight = 0;
    } else {
      rightReversalTimer = 0;
      lastDirRight = targetDirRight;
    }
  } else {
    lastDirRight = targetDirRight;
    rightReversalTimer = 0;
  }

  if (targetSpeedRight != 0 && actualSpeedRight == 0.0f) {
    actualSpeedRight = (targetSpeedRight > 0) ? MIN_START_PWM : -MIN_START_PWM;
  } else if (actualSpeedRight < targetSpeedRight) {
    actualSpeedRight += (actualSpeedRight >= 0) ? ACCEL_STEP : DECEL_STEP;
    if (actualSpeedRight > targetSpeedRight) actualSpeedRight = targetSpeedRight;
  } else if (actualSpeedRight > targetSpeedRight) {
    actualSpeedRight -= (actualSpeedRight <= 0) ? ACCEL_STEP : DECEL_STEP;
    if (actualSpeedRight < targetSpeedRight) actualSpeedRight = targetSpeedRight;
  }

  writeMotorHardware((int16_t)actualSpeedLeft, (int16_t)actualSpeedRight);
}

float readDriverCurrentAmps(uint8_t pin) {
  // Average 10 samples spaced 100us apart (= 10 full cycles of 10 kHz PWM!)
  // Eliminates instantaneous PWM switching spikes from inflating current readings.
  uint32_t mvSum = 0;
  for (int i = 0; i < 10; i++) {
    mvSum += analogReadMilliVolts(pin);
    delayMicroseconds(100);
  }
  float mvAvg = mvSum / 10.0f;
  float amps = (mvAvg / 1000.0f) * IS_AMPS_PER_VOLT;
  return (amps < 0.25f) ? 0.0f : amps;
}

uint16_t readBatteryMv() {
#if ENABLE_BATTERY_SENSE
  uint32_t mvSum = 0;
  for (int i = 0; i < 8; i++) mvSum += analogReadMilliVolts(PIN_VBAT_ADC);
  float pinVolts = (mvSum / 8.0f) / 1000.0f;
  return (uint16_t)(pinVolts * VBAT_DIVIDER_RATIO * 1000.0f);
#else
  return 12400; // Placeholder until 33k + 10k divider is wired to GPIO 36
#endif
}

void sampleCurrentSensors() {
  if (fabsf(actualSpeedLeft) > 5.0f) {
    float a = readDriverCurrentAmps(PIN_LEFT_IS);
    filteredLeftCurrent = (filteredLeftCurrent * 0.80f) + (a * 0.20f);
  } else {
    filteredLeftCurrent = 0.0f;
  }

  if (fabsf(actualSpeedRight) > 5.0f) {
    float a = readDriverCurrentAmps(PIN_RIGHT_IS);
    filteredRightCurrent = (filteredRightCurrent * 0.80f) + (a * 0.20f);
  } else {
    filteredRightCurrent = 0.0f;
  }
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  const uint8_t *src = info->src_addr;
#else
void OnDataRecv(const uint8_t *mac_addr, const uint8_t *incomingData, int len) {
  const uint8_t *src = mac_addr;
#endif
  if (len != sizeof(GamerControlPacket)) return;

  memcpy((void *)&rxPacket, incomingData, sizeof(GamerControlPacket));
  for (int i = 0; i < 6; i++) incomingSrcMac[i] = src[i];
  lastPacketMs = millis();
  totalPacketsRx++;
  newRadioPacket = true;
}

void ensurePeerRegistered(const uint8_t *mac) {
  if (esp_now_is_peer_exist(mac)) {
    memcpy(activePeerMAC, mac, 6);
    peerAdded = true;
    return;
  }

  memcpy(activePeerMAC, mac, 6);
  esp_now_peer_info_t peerInfo = {};
  memcpy(peerInfo.peer_addr, activePeerMAC, 6);
  peerInfo.channel = ESPNOW_CHANNEL;
  peerInfo.ifidx   = WIFI_IF_STA;
  peerInfo.encrypt = false;

  if (esp_now_add_peer(&peerInfo) == ESP_OK) {
    peerAdded = true;
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);

  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_STATUS_LED, LOW);

  pinMode(PIN_AUX_LED, OUTPUT);
  digitalWrite(PIN_AUX_LED, LOW);
  pinMode(PIN_AUX_BUZZER, OUTPUT);
  digitalWrite(PIN_AUX_BUZZER, LOW);

  pinMode(PIN_LEFT_IS, INPUT);
  pinMode(PIN_RIGHT_IS, INPUT);
  pinMode(PIN_VBAT_ADC, INPUT);

  pinMode(PIN_LEFT_RPWM, OUTPUT);  digitalWrite(PIN_LEFT_RPWM, LOW);
  pinMode(PIN_LEFT_LPWM, OUTPUT);  digitalWrite(PIN_LEFT_LPWM, LOW);
  pinMode(PIN_RIGHT_RPWM, OUTPUT); digitalWrite(PIN_RIGHT_RPWM, LOW);
  pinMode(PIN_RIGHT_LPWM, OUTPUT); digitalWrite(PIN_RIGHT_LPWM, LOW);

  attachPwm(PIN_LEFT_RPWM, CH_L_RPWM);
  attachPwm(PIN_LEFT_LPWM, CH_L_LPWM);
  attachPwm(PIN_RIGHT_RPWM, CH_R_RPWM);
  attachPwm(PIN_RIGHT_LPWM, CH_R_LPWM);
  writeMotorHardware(0, 0);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  delay(300);

  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println(F(">>> [FATAL] ESP-NOW init failed!"));
    return;
  }

  esp_now_register_recv_cb(OnDataRecv);
  ensurePeerRegistered(activePeerMAC);

  Serial.println();
  Serial.println(F("======================================================================"));
  Serial.println(F("  CYBERROVER X5 — V4.1 ESP-NOW ROVER RECEIVER (30-PIN ESP32)          "));
  Serial.print(F("  Own STA MAC: "));
  Serial.print(WiFi.macAddress());
  Serial.println(F(" | Channel: 1 | Sleep: OFF"));
  Serial.println(F("  Waiting for TX Dongle (auto-pairs with any incoming TX MAC)...      "));
  Serial.println(F("======================================================================"));
}

void loop() {
  uint32_t now = millis();

  if (newRadioPacket) {
    newRadioPacket = false;

    GamerControlPacket pkt;
    memcpy(&pkt, (const void *)&rxPacket, sizeof(pkt));

    uint8_t srcMac[6];
    for (int i = 0; i < 6; i++) srcMac[i] = incomingSrcMac[i];
    ensurePeerRegistered(srcMac);

    if (pkt.cmd_id <= 9) {
      if (failsafeActive) {
        failsafeActive = false;
        Serial.printf(">>> [LINK RESTORED] Paired with TX MAC %02X:%02X:%02X:%02X:%02X:%02X!\n",
                      srcMac[0], srcMac[1], srcMac[2], srcMac[3], srcMac[4], srcMac[5]);
      }
      lastAckPacketId = pkt.packet_id;
      executeCommand(pkt.cmd_id, pkt.speed, pkt.gear, pkt.turbo);
    }
  }

  // Serial0 OTG Backup Frame Parser (Future Phase 4 Phone 5G bridge)
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    switch (otgState) {
      case S_WAIT:  if (b == 0xAA) otgState = S_CMD; break;
      case S_CMD:   otgCmd = b;   otgState = S_SPD;   break;
      case S_SPD:   otgSpd = b;   otgState = S_GEAR;  break;
      case S_GEAR:  otgGear = b;  otgState = S_TURBO; break;
      case S_TURBO: otgTurbo = b; otgState = S_END;   break;
      case S_END:
        if (b == 0x55 && otgCmd <= 9) {
          lastPacketMs = millis();
          totalPacketsRx++;
          failsafeActive = false;
          executeCommand(otgCmd, otgSpd, otgGear, otgTurbo);
        }
        otgState = S_WAIT;
        break;
    }
  }

  uint32_t watchdogNow = millis();
  int32_t elapsedMs = (int32_t)(watchdogNow - lastPacketMs);
  if (!failsafeActive && (totalPacketsRx == 0 || elapsedMs > FAILSAFE_TIMEOUT_MS)) {
    failsafeActive   = true;
    targetSpeedLeft  = 0;
    targetSpeedRight = 0;
    digitalWrite(PIN_AUX_BUZZER, LOW); // Silence horn on failsafe
    Serial.println(F("!!! [FAILSAFE ENGAGED] Signal lost >500ms -> 0.00V Brake Lock !!!"));
  }

  if (now - lastRampTick >= 10) {
    lastRampTick = now;
    updateRampingEngine();
  }

  if (now - lastAdcTick >= 20) {
    lastAdcTick = now;
    sampleCurrentSensors();
  }

  if (!failsafeActive && peerAdded && (now - lastFeedbackTxTick >= 50)) {
    lastFeedbackTxTick = now;

    RoverFeedbackPacket fb;
    fb.ack_packet_id    = lastAckPacketId;
    fb.left_pwm         = (int16_t)actualSpeedLeft;
    fb.right_pwm        = (int16_t)actualSpeedRight;
    fb.battery_mv       = readBatteryMv();
    fb.left_current_ma  = (uint16_t)(filteredLeftCurrent * 1000.0f);
    fb.right_current_ma = (uint16_t)(filteredRightCurrent * 1000.0f);
    fb.failsafe_tripped = failsafeActive ? 1 : 0;
    fb.checksum         = computeFeedbackChecksum(fb);

    esp_now_send(activePeerMAC, (const uint8_t *)&fb, sizeof(fb));
  }

  if (failsafeActive) {
    digitalWrite(PIN_STATUS_LED, ((now / 200) % 2) == 0 ? HIGH : LOW);
  } else {
    digitalWrite(PIN_STATUS_LED, HIGH);
  }

  if (now - lastLogTick >= 500) {
    lastLogTick = now;
    if (failsafeActive) {
      Serial.print(F("[RX WAITING] My MAC: "));
      Serial.print(WiFi.macAddress());
      Serial.printf(" | PKTS:%lu\n", (unsigned long)totalPacketsRx);
    } else {
      Serial.printf("[RX OK] L:%+4d (%.2fA) | R:%+4d (%.2fA) | PKTS:%lu\n",
                    (int)actualSpeedLeft, filteredLeftCurrent,
                    (int)actualSpeedRight, filteredRightCurrent,
                    (unsigned long)totalPacketsRx);
    }
  }
}
