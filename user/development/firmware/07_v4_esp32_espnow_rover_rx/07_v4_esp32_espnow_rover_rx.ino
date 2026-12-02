/*
 * ===============================================================================
 * CYBERROVER X5 — V4.3 COMMERCIAL ESP-NOW: 30-PIN ESP32 ROVER SUPERVISOR
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 30-Pin Micro-USB ESP32 DevKit V1 (Select "ESP32 Dev Module")
 *
 * V4.3 COMMERCIAL FEATURES:
 *   1. Passive 12V Buzzer Synthesizer (GPIO 18 via TIP122 + ledcWriteTone):
 *      - Startup Boot Fanfare, Link-Lock Chirp, Mode-Switch Pip
 *      - 5 Horn/Siren Modes: Dual Car Horn, Police Sweep Siren, Tactical Chirp,
 *        Hi-Lo European Siren, Victory Melody
 *      - Auto Reverse Truck Beep & Low-Battery Alarm
 *   2. Smart PWM Headlights (GPIO 19 via TIP122):
 *      - OFF, Low Beam (35%), High Beam (100%), Fast Strobe, Police Sync Flash,
 *        and Failsafe SOS Blink
 *   3. True End-to-End RTT Latency Echo (pc_seq echoed in 18-byte feedback)
 *   4. 10-Cycle PWM-Averaged Current Sensing (GPIO 34 / 35) + High-Load Flag
 * ===============================================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_err.h>
#include <esp_idf_version.h>
#include <esp_system.h>

// --- Verified Rover Hardware Pinout ---
#define PIN_LEFT_IS     34
#define PIN_RIGHT_IS    35
#define PIN_LEFT_RPWM   32
#define PIN_LEFT_LPWM   33
#define PIN_RIGHT_RPWM  26
#define PIN_RIGHT_LPWM  25
#define PIN_STATUS_LED  2
#define PIN_AUX_LED     19    // 12V LED Headlights (via TIP122 + 1k)
#define PIN_AUX_BUZZER  18    // 12V Passive Buzzer (via TIP122 + 1k)
#define PIN_VBAT_ADC    36    // 66k/56k + 10k divider on VP

// Calibrated against Veer's real battery check: 13.1V readout with 6.5765 vs 10.8V real -> 5.422f
#define ENABLE_BATTERY_SENSE true
#define VBAT_DIVIDER_RATIO   5.422f

// --- PWM Configuration (10 kHz Motors & LED; GPIO 18 gets isolated tone synth + 0V detach) ---
#define PWM_FREQ_HZ     10000
#define PWM_RES_BITS    8
#define CH_L_RPWM       0
#define CH_L_LPWM       1
#define CH_R_RPWM       2
#define CH_R_LPWM       3
#define CH_AUX_LED      4
#define CH_AUX_BUZZER   6     // Isolated LEDC Timer 3 on Core v2.x

// --- Radio & Safety Configuration ---
#define ESPNOW_CHANNEL          1
#define FAILSAFE_TIMEOUT_MS     650
#define FAILSAFE_OTG_TIMEOUT_MS 850

uint8_t activePeerMAC[6] = { 0x08, 0xF9, 0xE0, 0x9D, 0xF1, 0xC4 };
bool    peerAdded        = false;
static bool brownoutBootAlert = false;
static uint32_t bootTimestampMs = 0;

// --- Powertrain Constants (Direct Zero-Lag Path + 15ms Polarity-Flip Guard) ---
const uint32_t REVERSAL_DWELL_MS = 15;
const float IS_AMPS_PER_VOLT     = 8.5f;
const float HIGH_LOAD_AMPS       = 10.0f;

// --- 10-Byte Packed Control Packet ---
#pragma pack(push, 1)
struct GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0..8 = Discrete, 9 = Ares Analog
  uint8_t  speed;
  uint8_t  gear;
  uint8_t  turbo;       // bit0..2=dir/turbo, bit3=revBeepEn, bit4=hornHold
  uint8_t  aux_cmd;     // bits0-2=lightMode(0..5), bits3-5=hornType(0..4), bit6=policePursuit
  uint8_t  pc_seq;
};

// --- 18-Byte Packed Return Telemetry Packet ---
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

// --- Shared ISR / Loop Buffers ---
portMUX_TYPE radioMux = portMUX_INITIALIZER_UNLOCKED;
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
static uint16_t latestBatteryMv      = 0;
static uint32_t lastAckPacketId      = 0;
static uint8_t  lastPcSeqEcho        = 0;
static bool     failsafeActive       = true;

// --- Aux Lights & Passive Buzzer Audio Engine State ---
static uint8_t  cmdLightMode         = 0; // 0=OFF, 1=LOW, 2=HIGH, 3=STROBE, 4=POLICE, 5=SOS
static uint8_t  cmdHornType          = 0; // 0=HORN, 1=POLICE, 2=CHIRP, 3=HILO, 4=MELODY
static bool     cmdHornHold          = false;
static bool     cmdPolicePursuit     = false;
static bool     cmdRevBeepEn         = true;

static uint8_t  prevLightMode        = 0;
static uint8_t  prevHornType         = 0;
static bool     prevPolicePursuit    = false;

static uint32_t oneShotSoundUntil    = 0;
static uint8_t  oneShotSoundType     = 0; // 1=Boot, 2=LinkRestored, 3=Pip
static uint32_t oneShotSoundStart    = 0;
static uint16_t lastToneFreq         = 0xFFFF;
static bool     buzzerPwmAttached    = false;

static uint32_t lastAdcTick          = 0;
static uint32_t lastFeedbackTxTick   = 0;
static uint32_t lastLogTick          = 0;
static uint32_t lastOtgPacketMs      = 0;
static uint32_t lastOtgStatTick      = 0;
static uint32_t otgPacketsRx         = 0;
static int16_t  lastHwLeftPwm        = 9999;
static int16_t  lastHwRightPwm       = 9999;

// Serial0 OTG Backup Parser (8-byte frame ready for Phase 4 Phone 5G!)
enum SerialState { S_WAIT, S_CMD, S_SPD, S_GEAR, S_TURBO, S_AUX, S_SEQ, S_END };
static SerialState otgState = S_WAIT;
static uint8_t otgCmd = 0, otgSpd = 0, otgGear = 1, otgTurbo = 0, otgAux = 0, otgSeq = 0;

void attachPwm(uint8_t pin, uint8_t ch, uint32_t freq) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcAttach(pin, freq, PWM_RES_BITS);
#else
  ledcSetup(ch, freq, PWM_RES_BITS);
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

void setBuzzerTone(uint16_t freqHz) {
  if (freqHz == lastToneFreq) return;
  lastToneFreq = freqHz;

  if (freqHz == 0) {
    if (buzzerPwmAttached) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
      ledcWriteTone(PIN_AUX_BUZZER, 0);
      ledcWrite(PIN_AUX_BUZZER, 0);
      ledcDetach(PIN_AUX_BUZZER);
#else
      ledcWriteTone(CH_AUX_BUZZER, 0);
      ledcWrite(CH_AUX_BUZZER, 0);
      ledcDetachPin(PIN_AUX_BUZZER);
#endif
      buzzerPwmAttached = false;
    }
    pinMode(PIN_AUX_BUZZER, OUTPUT);
    digitalWrite(PIN_AUX_BUZZER, LOW);
    return;
  }

  if (!buzzerPwmAttached) {
    attachPwm(PIN_AUX_BUZZER, CH_AUX_BUZZER, 2000);
    buzzerPwmAttached = true;
  }
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWriteTone(PIN_AUX_BUZZER, freqHz);
#else
  ledcWriteTone(CH_AUX_BUZZER, freqHz);
#endif
}

void triggerOneShotSound(uint8_t soundType, uint32_t durationMs) {
  oneShotSoundType  = soundType;
  oneShotSoundStart = millis();
  oneShotSoundUntil = oneShotSoundStart + durationMs;
}

uint8_t buildRoverFlags(uint32_t now) {
  uint8_t rFlags = 0;
  if ((filteredLeftCurrent + filteredRightCurrent) >= HIGH_LOAD_AMPS) rFlags |= 0x01;
#if ENABLE_BATTERY_SENSE
  if (latestBatteryMv > 6500 && ((latestBatteryMv < 9900) || (latestBatteryMv > 12800 && latestBatteryMv < 13400))) {
    rFlags |= 0x02;
  }
#endif
  if (brownoutBootAlert && (now - bootTimestampMs < 8000)) {
    rFlags |= 0x04;
  }
  return rFlags;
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
  if (leftPwm == lastHwLeftPwm && rightPwm == lastHwRightPwm) return;
  lastHwLeftPwm  = leftPwm;
  lastHwRightPwm = rightPwm;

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

void applyDirectDrive() {
  uint32_t now = millis();

  int16_t outLeft = targetSpeedLeft;
  int8_t targetDirLeft = (outLeft > 0) ? 1 : ((outLeft < 0) ? -1 : 0);
  if (lastDirLeft != 0 && targetDirLeft != 0 && lastDirLeft != targetDirLeft) {
    if (leftReversalTimer == 0) leftReversalTimer = now;
    if (now - leftReversalTimer < REVERSAL_DWELL_MS) {
      outLeft = 0;
    } else {
      leftReversalTimer = 0;
      lastDirLeft = targetDirLeft;
    }
  } else {
    lastDirLeft = targetDirLeft;
    leftReversalTimer = 0;
  }

  int16_t outRight = targetSpeedRight;
  int8_t targetDirRight = (outRight > 0) ? 1 : ((outRight < 0) ? -1 : 0);
  if (lastDirRight != 0 && targetDirRight != 0 && lastDirRight != targetDirRight) {
    if (rightReversalTimer == 0) rightReversalTimer = now;
    if (now - rightReversalTimer < REVERSAL_DWELL_MS) {
      outRight = 0;
    } else {
      rightReversalTimer = 0;
      lastDirRight = targetDirRight;
    }
  } else {
    lastDirRight = targetDirRight;
    rightReversalTimer = 0;
  }

  actualSpeedLeft  = (float)outLeft;
  actualSpeedRight = (float)outRight;
  writeMotorHardware(outLeft, outRight);
}

void executeCommand(uint8_t cmd, uint8_t speed, uint8_t gearOrRight, uint8_t flags, uint8_t auxCmd) {
  cmdRevBeepEn     = (flags & 0x08) != 0;
  cmdHornHold      = (flags & 0x10) != 0;
  cmdLightMode     = auxCmd & 0x07;
  cmdHornType      = (auxCmd >> 3) & 0x07;
  cmdPolicePursuit = (auxCmd & 0x40) != 0;

  // Trigger crisp confirmation pip ONLY when Light or Police mode changes (never interrupt Horn!)
  if (cmdLightMode != prevLightMode || cmdPolicePursuit != prevPolicePursuit) {
    prevLightMode     = cmdLightMode;
    prevPolicePursuit = cmdPolicePursuit;
    if (!cmdHornHold) triggerOneShotSound(3, 40);
  }
  prevHornType = cmdHornType;

  if (cmd == 9) {
    targetSpeedLeft  = (flags & 0x01) ? -(int16_t)speed       : (int16_t)speed;
    targetSpeedRight = (flags & 0x02) ? -(int16_t)gearOrRight : (int16_t)gearOrRight;
    applyDirectDrive();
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
  applyDirectDrive();
}

// ==============================================================================
// NON-BLOCKING HEADLIGHT PWM ENGINE (GPIO 19)
// ==============================================================================
void updateLightsEngine(uint32_t now) {
  uint8_t duty = 0;

  if (failsafeActive && totalPacketsRx > 0) {
    // Failsafe SOS / Rapid Hazard Blink
    uint32_t phase = now % 600;
    duty = (phase < 120 || (phase >= 200 && phase < 320)) ? 255 : 0;
  } else if (cmdPolicePursuit || cmdLightMode == 4) {
    // Police Double-Strobe Burst
    uint32_t phase = now % 400;
    duty = (phase < 55 || (phase >= 100 && phase < 155)) ? 255 : 0;
  } else {
    switch (cmdLightMode) {
      case 1: duty = 90;  break; // Low Beam (35%)
      case 2: duty = 255; break; // High Beam (100%)
      case 3: // Fast Strobe
        duty = ((now % 140) < 60) ? 255 : 0;
        break;
      case 5: { // Smooth Breathing / Heartbeat Pulse (15 <-> 255 over 1400ms)
        uint32_t phase = now % 1400;
        duty = (phase < 700) ? (uint8_t)(15 + (phase * 240) / 700)
                             : (uint8_t)(255 - ((phase - 700) * 240) / 700);
        break;
      }
      case 0:
      default:
        duty = 0;
        break;
    }
  }

  writePwm(PIN_AUX_LED, CH_AUX_LED, duty);
}

// ==============================================================================
// NON-BLOCKING MULTI-TONE BUZZER SYNTHESIZER (GPIO 18 — HARD 0V DETACH ON SILENCE)
// ==============================================================================
void updateAudioEngine(uint32_t now) {
  // Priority 1: One-Shot System Chimes (Boot / Link / Light Pip)
  if ((int32_t)(oneShotSoundUntil - now) > 0) {
    uint32_t dt = now - oneShotSoundStart;
    if (oneShotSoundType == 1) {
      if (dt < 100)      setBuzzerTone(1480);
      else if (dt < 200) setBuzzerTone(1865);
      else               setBuzzerTone(2349);
      return;
    } else if (oneShotSoundType == 2) {
      if (dt < 70)       setBuzzerTone(1950);
      else if (dt < 110) setBuzzerTone(0);
      else               setBuzzerTone(2550);
      return;
    } else {
      setBuzzerTone(2250);
      return;
    }
  }

  // Priority 2: Police Pursuit Mode OR Active Horn Button (X / X+DPad)
  if (!failsafeActive && (cmdPolicePursuit || cmdHornHold)) {
    uint8_t mode = cmdPolicePursuit ? 1 : cmdHornType;
    switch (mode) {
      case 0: // Default Horn (Crisp resonant 2250 Hz continuous tone!)
        setBuzzerTone(2250);
        return;

      case 1: { // Police Sweeping Siren (X + D-Pad UP: 1450 Hz <-> 2650 Hz)
        uint32_t p = now % 680;
        uint16_t f = (p < 340) ? (1450 + (p * 1200) / 340) : (2650 - ((p - 340) * 1200) / 340);
        setBuzzerTone(f);
        return;
      }

      case 2: // European Hi-Lo Siren (X + D-Pad DOWN: 1550 Hz / 2250 Hz)
        setBuzzerTone(((now / 260) % 2 == 0) ? 1550 : 2250);
        return;

      case 3: { // Tactical Triple-Chirp Burst (X + D-Pad LEFT: 2650 Hz x3)
        uint32_t p = now % 520;
        if (p < 55 || (p >= 100 && p < 155) || (p >= 200 && p < 255)) setBuzzerTone(2650);
        else setBuzzerTone(0);
        return;
      }

      case 4: { // Show Fanfare Melody (X + D-Pad RIGHT)
        uint32_t p = now % 720;
        if (p < 120)      setBuzzerTone(1480);
        else if (p < 240) setBuzzerTone(1865);
        else if (p < 360) setBuzzerTone(2217);
        else if (p < 540) setBuzzerTone(2794);
        else              setBuzzerTone(0);
        return;
      }
    }
  }

  // Priority 3: Low Battery Warning Alarm (only when real >6.5V battery connected)
  bool isLowBat = false;
#if ENABLE_BATTERY_SENSE
  if (latestBatteryMv > 6500) {
    isLowBat = (latestBatteryMv < 9900) || (latestBatteryMv > 12800 && latestBatteryMv < 13400);
  }
#endif
  if (isLowBat) {
    uint32_t p = now % 1500;
    if (p < 80 || (p >= 160 && p < 240)) {
      setBuzzerTone(2650);
      return;
    }
  }

  // Priority 4: Auto Reverse Truck Beep (when reversing)
  if (!failsafeActive && cmdRevBeepEn && actualSpeedLeft < -25.0f && actualSpeedRight < -25.0f) {
    setBuzzerTone(((now % 550) < 170) ? 1850 : 0);
    return;
  }

  setBuzzerTone(0);
}

float readDriverCurrentAmps(uint8_t pin) {
  // Sample across 400 us (4 complete 10 kHz PWM periods) so low vs high gears reflect real duty-averaged current
  uint32_t tStart = micros();
  uint32_t sumMv = 0;
  uint16_t count = 0;
  while ((uint32_t)(micros() - tStart) < 400) {
    sumMv += (uint32_t)analogReadMilliVolts(pin);
    count++;
    delayMicroseconds(7);
  }
  float mv = (count > 0) ? ((float)sumMv / (float)count) : 0.0f;
  float amps = (mv / 1000.0f) * IS_AMPS_PER_VOLT;
  return (amps < 0.15f) ? 0.0f : amps;
}

static float    latestVbatPinVolts   = 0.0f;

uint16_t sampleVbatPinMv() {
  uint16_t s[8];
  for (int i = 0; i < 8; i++) {
    s[i] = (uint16_t)analogReadMilliVolts(PIN_VBAT_ADC);
  }
  for (int i = 0; i < 7; i++) {
    for (int j = i + 1; j < 8; j++) {
      if (s[j] < s[i]) { uint16_t t = s[i]; s[i] = s[j]; s[j] = t; }
    }
  }
  uint32_t midSum = (uint32_t)s[2] + s[3] + s[4] + s[5];
  return (uint16_t)(midSum / 4);
}

uint16_t readBatteryMv() {
#if ENABLE_BATTERY_SENSE
  float pinVolts = (float)sampleVbatPinMv() / 1000.0f;
  latestVbatPinVolts = pinVolts;
  uint16_t rawMv = (uint16_t)(pinVolts * VBAT_DIVIDER_RATIO * 1000.0f);
  if (rawMv < 1500) {
    return 0;
  }
  if (latestBatteryMv == 0) {
    return rawMv;
  }
  return (uint16_t)((latestBatteryMv * 0.85f) + (rawMv * 0.15f));
#else
  return 0;
#endif
}

void sampleCurrentSensors() {
  if (!failsafeActive && fabsf(actualSpeedLeft) > 5.0f) {
    float a = readDriverCurrentAmps(PIN_LEFT_IS);
    filteredLeftCurrent = (filteredLeftCurrent * 0.70f) + (a * 0.30f);
  } else {
    filteredLeftCurrent = 0.0f;
  }

  if (!failsafeActive && fabsf(actualSpeedRight) > 5.0f) {
    float a = readDriverCurrentAmps(PIN_RIGHT_IS);
    filteredRightCurrent = (filteredRightCurrent * 0.70f) + (a * 0.30f);
  } else {
    filteredRightCurrent = 0.0f;
  }

  latestBatteryMv = readBatteryMv();
}

#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
void OnDataRecv(const esp_now_recv_info_t *info, const uint8_t *incomingData, int len) {
  const uint8_t *src = info->src_addr;
#else
void OnDataRecv(const uint8_t *mac_addr, const uint8_t *incomingData, int len) {
  const uint8_t *src = mac_addr;
#endif
  if (len != sizeof(GamerControlPacket)) return;

  portENTER_CRITICAL_ISR(&radioMux);
  memcpy((void *)&rxPacket, incomingData, sizeof(GamerControlPacket));
  for (int i = 0; i < 6; i++) incomingSrcMac[i] = src[i];
  lastPacketMs = millis();
  totalPacketsRx++;
  newRadioPacket = true;
  portEXIT_CRITICAL_ISR(&radioMux);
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
  Serial.begin(921600);
  delay(800);

  pinMode(PIN_STATUS_LED, OUTPUT);
  digitalWrite(PIN_STATUS_LED, LOW);

  pinMode(PIN_LEFT_IS, INPUT);
  pinMode(PIN_RIGHT_IS, INPUT);
  pinMode(PIN_VBAT_ADC, INPUT);

  pinMode(PIN_LEFT_RPWM, OUTPUT);  digitalWrite(PIN_LEFT_RPWM, LOW);
  pinMode(PIN_LEFT_LPWM, OUTPUT);  digitalWrite(PIN_LEFT_LPWM, LOW);
  pinMode(PIN_RIGHT_RPWM, OUTPUT); digitalWrite(PIN_RIGHT_RPWM, LOW);
  pinMode(PIN_RIGHT_LPWM, OUTPUT); digitalWrite(PIN_RIGHT_LPWM, LOW);
  pinMode(PIN_AUX_LED, OUTPUT);    digitalWrite(PIN_AUX_LED, LOW);
  pinMode(PIN_AUX_BUZZER, OUTPUT); digitalWrite(PIN_AUX_BUZZER, LOW);

  attachPwm(PIN_LEFT_RPWM,  CH_L_RPWM,  PWM_FREQ_HZ);
  attachPwm(PIN_LEFT_LPWM,  CH_L_LPWM,  PWM_FREQ_HZ);
  attachPwm(PIN_RIGHT_RPWM, CH_R_RPWM,  PWM_FREQ_HZ);
  attachPwm(PIN_RIGHT_LPWM, CH_R_LPWM,  PWM_FREQ_HZ);
  attachPwm(PIN_AUX_LED,    CH_AUX_LED, PWM_FREQ_HZ);
  setBuzzerTone(0);
  writeMotorHardware(0, 0);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

#if ENABLE_BATTERY_SENSE
  latestVbatPinVolts = (float)sampleVbatPinMv() / 1000.0f;
  uint16_t bootMv = (uint16_t)(latestVbatPinVolts * VBAT_DIVIDER_RATIO * 1000.0f);
  latestBatteryMv = (bootMv < 1500) ? 0 : bootMv;
#endif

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

  bootTimestampMs = millis();
  esp_reset_reason_t rstReason = esp_reset_reason();
  brownoutBootAlert = (rstReason == ESP_RST_BROWNOUT);

  // Trigger non-blocking bootup chime!
  triggerOneShotSound(1, 360);

  Serial.println();
  Serial.println(F("======================================================================"));
  Serial.println(F("  CYBERROVER X5 — V4.4 ZERO-LATENCY DIRECT ROVER SUPERVISOR (30-PIN)  "));
  Serial.print(F("  Own STA MAC: "));
  Serial.print(WiFi.macAddress());
  Serial.printf(" | ResetReason:%d%s\n", (int)rstReason, brownoutBootAlert ? " (BROWNOUT!)" : "");
  Serial.println(F("  Direct Drive (0ms Ramp) | 921600 OTG | Audio + Lights"));
  Serial.println(F("======================================================================"));
}

void loop() {
  uint32_t now = millis();
  bool otgActive = (lastOtgPacketMs != 0) && ((int32_t)(now - lastOtgPacketMs) < FAILSAFE_OTG_TIMEOUT_MS);

  if (newRadioPacket) {
    GamerControlPacket pkt;
    uint8_t srcMac[6];
    portENTER_CRITICAL(&radioMux);
    newRadioPacket = false;
    memcpy(&pkt, (const void *)&rxPacket, sizeof(pkt));
    for (int i = 0; i < 6; i++) srcMac[i] = incomingSrcMac[i];
    portEXIT_CRITICAL(&radioMux);

    if (!peerAdded || memcmp(srcMac, activePeerMAC, 6) != 0) {
      ensurePeerRegistered(srcMac);
    }

    if (!otgActive && pkt.cmd_id <= 9) {
      if (failsafeActive) {
        failsafeActive = false;
        triggerOneShotSound(2, 180); // Link-Lock Double Chirp!
        Serial.printf(">>> [LINK RESTORED] Paired with TX MAC %02X:%02X:%02X:%02X:%02X:%02X!\n",
                      srcMac[0], srcMac[1], srcMac[2], srcMac[3], srcMac[4], srcMac[5]);
      }
      lastAckPacketId = pkt.packet_id;
      lastPcSeqEcho   = pkt.pc_seq;
      executeCommand(pkt.cmd_id, pkt.speed, pkt.gear, pkt.turbo, pkt.aux_cmd);
    }
  }

  // Serial0 OTG Backup Frame Parser (5G Phone Bridge — Drain & Apply Latest Frame Immediately!)
  bool hasOtgFrame = false;
  uint8_t fOtgCmd = 0, fOtgSpd = 0, fOtgGear = 1, fOtgTrb = 0, fOtgAux = 0, fOtgSeq = 0;
  while (Serial.available() > 0) {
    uint8_t b = (uint8_t)Serial.read();
    switch (otgState) {
      case S_WAIT:  if (b == 0xAA) otgState = S_CMD; break;
      case S_CMD:   otgCmd = b;   otgState = S_SPD;   break;
      case S_SPD:   otgSpd = b;   otgState = S_GEAR;  break;
      case S_GEAR:  otgGear = b;  otgState = S_TURBO; break;
      case S_TURBO: otgTurbo = b; otgState = S_AUX;   break;
      case S_AUX:   otgAux = b;   otgState = S_SEQ;   break;
      case S_SEQ:   otgSeq = b;   otgState = S_END;   break;
      case S_END:
        if (b == 0x55 && otgCmd <= 9) {
          fOtgCmd = otgCmd; fOtgSpd = otgSpd; fOtgGear = otgGear;
          fOtgTrb = otgTurbo; fOtgAux = otgAux; fOtgSeq = otgSeq;
          hasOtgFrame = true;
        }
        otgState = S_WAIT;
        break;
    }
  }
  if (hasOtgFrame) {
    uint32_t otgNow = millis();
    lastOtgPacketMs = otgNow;
    lastPacketMs    = otgNow;
    otgActive       = true;
    totalPacketsRx++;
    otgPacketsRx++;
    if (failsafeActive) {
      failsafeActive = false;
      triggerOneShotSound(2, 180);
    }
    lastAckPacketId = otgPacketsRx;
    lastPcSeqEcho   = fOtgSeq;
    executeCommand(fOtgCmd, fOtgSpd, fOtgGear, fOtgTrb, fOtgAux);
  }

  uint32_t watchdogNow = millis();
  int32_t elapsedMs = (int32_t)(watchdogNow - lastPacketMs);
  int32_t activeFailsafeMs = otgActive ? FAILSAFE_OTG_TIMEOUT_MS : FAILSAFE_TIMEOUT_MS;
  if (!failsafeActive && (totalPacketsRx == 0 || elapsedMs > activeFailsafeMs)) {
    failsafeActive   = true;
    targetSpeedLeft  = 0;
    targetSpeedRight = 0;
    cmdHornHold      = false;
    cmdPolicePursuit = false;
    applyDirectDrive();
    Serial.println(F("!!! [FAILSAFE ENGAGED] Signal lost -> 0.00V Brake Lock !!!"));
  }

  // Only re-run direct drive if a 15ms polarity-flip dwell is completing
  if (leftReversalTimer != 0 || rightReversalTimer != 0) {
    applyDirectDrive();
  }

  if (now - lastAdcTick >= 20) {
    lastAdcTick = now;
    sampleCurrentSensors();
  }

  // Run smooth non-blocking lighting & multi-tone buzzer every loop
  updateLightsEngine(now);
  updateAudioEngine(now);

  uint8_t rFlags = buildRoverFlags(now);

  // Return telemetry over Serial0 OTG when controlled by 5G Phone Bridge (up to 50 Hz)
  if (!failsafeActive && otgActive && (hasOtgFrame || (now - lastOtgStatTick >= 20))) {
    if (now - lastOtgStatTick >= 15) {
      lastOtgStatTick = now;
      Serial.printf("STAT:ACK_OK,ID:%lu,ACKS:%lu,SEQ:%u,BAT:%.2fV,ML:%d,MR:%d,IL:%.2fA,IR:%.2fA,FS:%u,RF:%u\n",
                    (unsigned long)otgPacketsRx,
                    (unsigned long)otgPacketsRx,
                    lastPcSeqEcho,
                    latestBatteryMv / 1000.0f,
                    (int)actualSpeedLeft,
                    (int)actualSpeedRight,
                    filteredLeftCurrent,
                    filteredRightCurrent,
                    failsafeActive ? 1 : 0,
                    rFlags);
    }
  }

  if (!failsafeActive && !otgActive && peerAdded && (now - lastFeedbackTxTick >= 20)) {
    lastFeedbackTxTick = now;

    RoverFeedbackPacket fb;
    fb.ack_packet_id    = lastAckPacketId;
    fb.left_pwm         = (int16_t)actualSpeedLeft;
    fb.right_pwm        = (int16_t)actualSpeedRight;
    fb.battery_mv       = latestBatteryMv;
    fb.left_current_ma  = (uint16_t)(filteredLeftCurrent * 1000.0f);
    fb.right_current_ma = (uint16_t)(filteredRightCurrent * 1000.0f);
    fb.failsafe_tripped = failsafeActive ? 1 : 0;
    fb.echo_pc_seq      = lastPcSeqEcho;
    fb.rover_flags      = rFlags;
    fb.checksum         = computeFeedbackChecksum(fb);

    esp_now_send(activePeerMAC, (const uint8_t *)&fb, sizeof(fb));
  }

  if (failsafeActive) {
    digitalWrite(PIN_STATUS_LED, ((now / 200) % 2) == 0 ? HIGH : LOW);
  } else {
    digitalWrite(PIN_STATUS_LED, HIGH);
  }

  if (!otgActive && (now - lastLogTick >= 1000)) {
    lastLogTick = now;
    if (failsafeActive) {
      Serial.print(F("[RX WAITING] My MAC: "));
      Serial.print(WiFi.macAddress());
      Serial.printf(" | BAT:%.2fV (Pin:%.3fV) | PKTS:%lu\n",
                    latestBatteryMv / 1000.0f, latestVbatPinVolts, (unsigned long)totalPacketsRx);
    } else {
      Serial.printf("[RX OK] BAT:%.2fV (Pin:%.3fV) | L:%+4d (%.2fA) | R:%+4d (%.2fA) | Lgt:%u Hrn:%u\n",
                    latestBatteryMv / 1000.0f, latestVbatPinVolts,
                    (int)actualSpeedLeft, filteredLeftCurrent,
                    (int)actualSpeedRight, filteredRightCurrent,
                    cmdLightMode, cmdHornType);
    }
  }
}
