/*
 * ===============================================================================
 * CYBERROVER X5 — VERSION 3.0: STM32 + NRF24L01 UNIFIED ROVER RECEIVER & SUPERVISOR
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student, Katras / Ramgarh
 * Target MCU     : STM32F103C8T6 (Blue Pill) @ 72 MHz ARM Cortex-M3
 * Subsystem      : Unified Vehicle Receiver, Dual BTS7960 Supervisor & Current Monitor
 *
 * PRESERVED VEHICLE WIRING (100% UNCHANGED FROM PREVIOUS V1 / V2 BUILDS):
 *   - Left Motor Driver:
 *       * RPWM = PB9 (Left Forward, TIM4_CH4 Hardware PWM)
 *       * LPWM = PB8 (Left Reverse, TIM4_CH3 Hardware PWM)
 *       * R_IS = PA0 (Left Forward Current Sense, ADC1_IN0)
 *       * L_IS = PA1 (Left Reverse Current Sense, ADC1_IN1)
 *       * VCC  = 3.3V Rail | GND = System Star GND
 *       * R_EN & L_EN = Tied to 3.3V / 5.0V Rail
 *   - Right Motor Driver:
 *       * RPWM = PB6 (Right Forward, TIM4_CH1 Hardware PWM)
 *       * LPWM = PB7 (Right Reverse, TIM4_CH2 Hardware PWM)
 *       * R_IS = PB0 (Right Forward Current Sense, ADC1_IN8)
 *       * L_IS = PB1 (Right Reverse Current Sense, ADC1_IN9)
 *       * VCC  = 3.3V Rail | GND = System Star GND
 *       * R_EN & L_EN = Tied to 3.3V / 5.0V Rail
 *   - Optical Status Indicators:
 *       * PB5  = Red Status LED (Active-LOW)
 *       * PA11 = Blue Status LED (Active-LOW)
 *       * PC13 = Onboard Heartbeat LED (Active-LOW)
 *
 * NEW NRF24L01+PA+LNA RECEIVER WIRING (ONLY NEW WIRES TO ADD):
 *   - PA3  ---> NRF CE   (Hardware Chip Enable)
 *   - PA4  ---> NRF CSN  (Hardware SPI1 Chip Select)
 *   - PA5  ---> NRF SCK  (Hardware SPI1 Clock)
 *   - PA6  ---> NRF MISO (Hardware SPI1 Master In Slave Out)
 *   - PA7  ---> NRF MOSI (Hardware SPI1 Master Out Slave In)
 *   - 3.3V ---> NRF VCC  (With 10uF-100uF capacitor soldered across VCC/GND)
 *   - GND  ---> STM32 GND(Common Star Ground)
 * ===============================================================================
 */

#include <Arduino.h>
#include <SPI.h>
#include <RF24.h>

// --- New NRF24 Hardware Pins on SPI1 ---
#define PIN_NRF_CE      PA3
#define PIN_NRF_CSN     PA4

// --- Preserved BTS7960 Drivetrain Pins (Hardware Timer 4) ---
#define PIN_RIGHT_RPWM  PB6 // Right Forward
#define PIN_RIGHT_LPWM  PB7 // Right Reverse
#define PIN_LEFT_RPWM   PB9 // Left Forward
#define PIN_LEFT_LPWM   PB8 // Left Reverse

// --- Preserved 4-Pin Analog Current Sensing (ADC1 12-Bit) ---
#define PIN_LEFT_R_IS   PA0 // Left Forward Current Sense
#define PIN_LEFT_L_IS   PA1 // Left Reverse Current Sense
#define PIN_RIGHT_R_IS  PB0 // Right Forward Current Sense
#define PIN_RIGHT_L_IS  PB1 // Right Reverse Current Sense

// --- Preserved Optical Status Indicators (Common Anode: Active-LOW) ---
#define PIN_LED_RED     PB5  // Red Cathode
#define PIN_LED_BLUE    PA11 // Blue Cathode
#define PIN_LED_HB      PC13 // Onboard Heartbeat LED

// --- RF Radio Configuration (Channel 108 = 2.508 GHz Outside Wi-Fi) ---
const uint8_t  RF_CHANNEL = 108;
const uint64_t RF_PIPE    = 0xE8E8F0F0E1LL;

RF24 radio(PIN_NRF_CE, PIN_NRF_CSN, 2000000);

// --- 8-Byte Packed Control Packet (From Ground Station Cockpit) ---
struct __attribute__((packed)) GamerControlPacket {
  uint32_t packet_id;
  uint8_t  cmd_id;      // 0=Stop, 1=Fwd, 2=Rev, 3=PivotL, 4=PivotR, 5=TurnL, 6=TurnR, 7=BackL, 8=BackR
  uint8_t  speed;       // 0 - 255 PWM
  uint8_t  gear;        // 1 - 9
  uint8_t  turbo;       // 0 or 1
};

// --- 16-Byte Packed Telemetry Feedback Packet (Piggybacked via Auto-ACK) ---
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

// --- Motion & Kinematic Targets ---
static int16_t targetSpeedLeft  = 0;
static int16_t targetSpeedRight = 0;
static float   actualSpeedLeft  = 0.0f;
static float   actualSpeedRight = 0.0f;

// --- Ramping & Powertrain Constants ---
const float MIN_START_PWM = 48.0f;  // Soft-Start breakaway torque threshold
const float ACCEL_STEP    = 8.0f;   // 800 PWM/sec acceleration ramp
const float DECEL_STEP    = 22.0f;  // Fast dead-man braking
const uint32_t REVERSAL_DWELL_MS = 35;

static uint32_t leftReversalTimer  = 0;
static uint32_t rightReversalTimer = 0;
static int8_t   lastDirLeft        = 0;
static int8_t   lastDirRight       = 0;

// --- Filtered Analog Telemetry ---
static float filteredLeftCurrent  = 0.0f;
static float filteredRightCurrent = 0.0f;

// --- Safety Watchdog ---
const uint32_t FAILSAFE_TIMEOUT_MS = 500;
static uint32_t lastPacketTimestamp = 0;
static bool     failsafeActive      = true;
static uint32_t totalPacketsRx      = 0;
static uint32_t lastLoopTick        = 0;
static uint32_t lastAdcTick         = 0;

// Low-level hardware PWM writing with absolute 0.00V GND lock
void writeMotorHardware(int16_t leftPwm, int16_t rightPwm) {
  // --- Left Motor Control ---
  if (leftPwm > 0) {
    analogWrite(PIN_LEFT_LPWM, 0);
    digitalWrite(PIN_LEFT_LPWM, LOW);
    analogWrite(PIN_LEFT_RPWM, constrain(leftPwm, 0, 255));
  } else if (leftPwm < 0) {
    analogWrite(PIN_LEFT_RPWM, 0);
    digitalWrite(PIN_LEFT_RPWM, LOW);
    analogWrite(PIN_LEFT_LPWM, constrain(-leftPwm, 0, 255));
  } else {
    analogWrite(PIN_LEFT_RPWM, 0);
    digitalWrite(PIN_LEFT_RPWM, LOW);
    analogWrite(PIN_LEFT_LPWM, 0);
    digitalWrite(PIN_LEFT_LPWM, LOW);
  }

  // --- Right Motor Control ---
  if (rightPwm > 0) {
    analogWrite(PIN_RIGHT_LPWM, 0);
    digitalWrite(PIN_RIGHT_LPWM, LOW);
    analogWrite(PIN_RIGHT_RPWM, constrain(rightPwm, 0, 255));
  } else if (rightPwm < 0) {
    analogWrite(PIN_RIGHT_RPWM, 0);
    digitalWrite(PIN_RIGHT_RPWM, LOW);
    analogWrite(PIN_RIGHT_LPWM, constrain(-rightPwm, 0, 255));
  } else {
    analogWrite(PIN_RIGHT_RPWM, 0);
    digitalWrite(PIN_RIGHT_RPWM, LOW);
    analogWrite(PIN_RIGHT_LPWM, 0);
    digitalWrite(PIN_RIGHT_LPWM, LOW);
  }
}

// Optical Status LED Palette
void updateOpticalStatusLeds() {
  if (failsafeActive) {
    digitalWrite(PIN_LED_RED, LOW);   // Red ON (Failsafe)
    digitalWrite(PIN_LED_BLUE, HIGH); // Blue OFF
  } else if (actualSpeedLeft == 0.0f && actualSpeedRight == 0.0f) {
    digitalWrite(PIN_LED_RED, HIGH);  // OFF (Neutral Park)
    digitalWrite(PIN_LED_BLUE, HIGH); // OFF
  } else if ((actualSpeedLeft > 0 && actualSpeedRight < 0) || (actualSpeedLeft < 0 && actualSpeedRight > 0)) {
    digitalWrite(PIN_LED_RED, LOW);   // Magenta ON (Tank Spin)
    digitalWrite(PIN_LED_BLUE, LOW);
  } else if (actualSpeedLeft < 0 || actualSpeedRight < 0) {
    digitalWrite(PIN_LED_RED, LOW);   // Red ON (Reverse)
    digitalWrite(PIN_LED_BLUE, HIGH);
  } else {
    digitalWrite(PIN_LED_RED, HIGH);  // Blue ON (Forward Drive)
    digitalWrite(PIN_LED_BLUE, LOW);
  }
}

// 100 Hz Non-Blocking Progressive Slew Limiter
void updateRampingEngine() {
  // --- Left Track Slew Limiter ---
  int8_t targetDirLeft = (targetSpeedLeft > 0) ? 1 : ((targetSpeedLeft < 0) ? -1 : 0);
  if (lastDirLeft != 0 && targetDirLeft != 0 && lastDirLeft != targetDirLeft) {
    if (leftReversalTimer == 0) leftReversalTimer = millis();
    if (millis() - leftReversalTimer < REVERSAL_DWELL_MS) {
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

  // --- Right Track Slew Limiter ---
  int8_t targetDirRight = (targetSpeedRight > 0) ? 1 : ((targetSpeedRight < 0) ? -1 : 0);
  if (lastDirRight != 0 && targetDirRight != 0 && lastDirRight != targetDirRight) {
    if (rightReversalTimer == 0) rightReversalTimer = millis();
    if (millis() - rightReversalTimer < REVERSAL_DWELL_MS) {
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
  updateOpticalStatusLeds();
}

// Calibrated 8-Direction Drive Kinematics
void executeCommand(uint8_t cmd, uint8_t speed) {
  int16_t spd = (int16_t)speed;
  int16_t turnInner = (spd * 35) / 100; // Inner wheel runs at 35% speed for sweeping turns

  switch (cmd) {
    case 1: // Forward Drive
      targetSpeedLeft  = spd;
      targetSpeedRight = spd;
      break;
    case 2: // Reverse Drive
      targetSpeedLeft  = -spd;
      targetSpeedRight = -spd;
      break;
    case 3: // Pivot Left (Tank Spin CCW)
      targetSpeedLeft  = -spd;
      targetSpeedRight = spd;
      break;
    case 4: // Pivot Right (Tank Spin CW)
      targetSpeedLeft  = spd;
      targetSpeedRight = -spd;
      break;
    case 5: // Turn Front-Left
      targetSpeedLeft  = turnInner;
      targetSpeedRight = spd;
      break;
    case 6: // Turn Front-Right
      targetSpeedLeft  = spd;
      targetSpeedRight = turnInner;
      break;
    case 7: // Turn Back-Left
      targetSpeedLeft  = -turnInner;
      targetSpeedRight = -spd;
      break;
    case 8: // Turn Back-Right
      targetSpeedLeft  = -spd;
      targetSpeedRight = -turnInner;
      break;
    case 0: // Controlled Dead-Man Stop
    default:
      targetSpeedLeft  = 0;
      targetSpeedRight = 0;
      break;
  }
}

// Read Current in Amperes from a BTS7960 IS Pin
float readDriverCurrent(uint8_t pin) {
  uint32_t raw = 0;
  for (int i = 0; i < 4; i++) raw += analogRead(pin);
  raw /= 4;
  // BTS7960: ((raw * 3.3V) / 4095.0) * 8.5A
  return ((raw * 3.3f) / 4095.0f) * 8.5f;
}

// 50 Hz Analog Current Telemetry Sampling Across All 4 Preserved Pins
void sampleAnalogTelemetry() {
  // 1. Read Left Track Current (PA0 when Forward, PA1 when Reverse)
  if (actualSpeedLeft > 5.0f) {
    float amps = readDriverCurrent(PIN_LEFT_R_IS);
    filteredLeftCurrent = (filteredLeftCurrent * 0.80f) + (amps * 0.20f);
  } else if (actualSpeedLeft < -5.0f) {
    float amps = readDriverCurrent(PIN_LEFT_L_IS);
    filteredLeftCurrent = (filteredLeftCurrent * 0.80f) + (amps * 0.20f);
  } else {
    filteredLeftCurrent = 0.0f; // Clamped to 0.0A when stopped
  }

  // 2. Read Right Track Current (PB0 when Forward, PB1 when Reverse)
  if (actualSpeedRight > 5.0f) {
    float amps = readDriverCurrent(PIN_RIGHT_R_IS);
    filteredRightCurrent = (filteredRightCurrent * 0.80f) + (amps * 0.20f);
  } else if (actualSpeedRight < -5.0f) {
    float amps = readDriverCurrent(PIN_RIGHT_L_IS);
    filteredRightCurrent = (filteredRightCurrent * 0.80f) + (amps * 0.20f);
  } else {
    filteredRightCurrent = 0.0f; // Clamped to 0.0A when stopped
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  // Configure ADC resolution
  analogReadResolution(12);

  // Configure Preserved 4-Pin Current Sense Analog Inputs
  pinMode(PIN_LEFT_R_IS,  INPUT_ANALOG);
  pinMode(PIN_LEFT_L_IS,  INPUT_ANALOG);
  pinMode(PIN_RIGHT_R_IS, INPUT_ANALOG);
  pinMode(PIN_RIGHT_L_IS, INPUT_ANALOG);

  // Configure Preserved Optical Status LED Outputs
  pinMode(PIN_LED_RED,  OUTPUT);
  pinMode(PIN_LED_BLUE, OUTPUT);
  pinMode(PIN_LED_HB,   OUTPUT);
  digitalWrite(PIN_LED_RED,  HIGH); // Off
  digitalWrite(PIN_LED_BLUE, HIGH); // Off
  digitalWrite(PIN_LED_HB,   HIGH); // Off

  // Initialize motor pins and hard-lock to 0.00V GND
  pinMode(PIN_RIGHT_RPWM, OUTPUT);
  pinMode(PIN_RIGHT_LPWM, OUTPUT);
  pinMode(PIN_LEFT_RPWM,  OUTPUT);
  pinMode(PIN_LEFT_LPWM,  OUTPUT);
  writeMotorHardware(0, 0);

  Serial.println();
  Serial.println(F("================================================================================"));
  Serial.println(F("  CYBERROVER X5 — VERSION 3.0: STM32 UNIFIED RECEIVER & DRIVETRAIN SUPERVISOR   "));
  Serial.println(F("  Lead Architect: Veer Pratap Saw | Katras / Ramgarh, Jharkhand                "));
  Serial.println(F("================================================================================"));

  // Initialize NRF24 on SPI1 (PA5=SCK, PA6=MISO, PA7=MOSI, CSN=PA4, CE=PA3)
  pinMode(PIN_NRF_CSN, OUTPUT);
  digitalWrite(PIN_NRF_CSN, HIGH);
  pinMode(PIN_NRF_CE, OUTPUT);
  digitalWrite(PIN_NRF_CE, LOW);
  SPI.begin();
  delay(100);

  // Robust initialization retry loop (absorbs power rail settling delay)
  bool radioInitOk = false;
  for (int attempt = 0; attempt < 5; attempt++) {
    if (radio.begin()) {
      radioInitOk = true;
      break;
    }
    delay(40);
  }

  if (radioInitOk) {
    radio.setChannel(RF_CHANNEL);
    radio.setDataRate(RF24_1MBPS);        // 1 Mbps for high-speed 90 Hz stream
    radio.setPALevel(RF24_PA_LOW);        // PA_LOW for bench testing (prevents LNA saturation)
    radio.setCRCLength(RF24_CRC_16);
    radio.setAutoAck(true);               // Standard bulletproof hardware Auto-ACK (100% clone compatible)
    radio.openReadingPipe(1, RF_PIPE);
    radio.startListening();

    Serial.print(F(">>> NRF24 Receiver Active on Channel: "));
    Serial.print(RF_CHANNEL);
    Serial.println(F(" (2.508 GHz) @ 1 Mbps (PA_LOW, Auto-ACK Enabled)"));
    Serial.println(F(">>> 4-Pin BTS7960 Current Telemetry Active: Left[PA0/PA1] Right[PB0/PB1]."));
    Serial.println(F(">>> Waiting for RF packets from USB Ground Station Dongle..."));
    Serial.println(F("================================================================================"));
  } else {
    Serial.println(F(">>> [FATAL ERROR] NRF24 Silicon Unresponsive on SPI1! Check Wiring!"));
  }
}

void loop() {
  uint32_t now = millis();

  // 1. Process Incoming Radio Packets
  uint8_t rxLimit = 6;
  while (radio.available() && rxLimit-- > 0) {
    GamerControlPacket packet;
    radio.read(&packet, sizeof(GamerControlPacket));

    totalPacketsRx++;
    lastPacketTimestamp = now;

    if (failsafeActive) {
      failsafeActive = false;
      Serial.println(F(">>> [LINK RESTORED] Connected to USB Ground Station Dongle! Motors Armed."));
    }

    // Execute vehicle movement
    executeCommand(packet.cmd_id, packet.speed);

    // Toggle heartbeat LED on each received frame
    digitalWrite(PIN_LED_HB, !digitalRead(PIN_LED_HB));
    digitalWrite(PIN_LED_HB, !digitalRead(PIN_LED_HB));
  }

  // 2. Safety Watchdog Check (500ms timeout)
  if (!failsafeActive && (now - lastPacketTimestamp > FAILSAFE_TIMEOUT_MS)) {
    failsafeActive = true;
    targetSpeedLeft  = 0;
    targetSpeedRight = 0;
    actualSpeedLeft  = 0.0f;
    actualSpeedRight = 0.0f;
    filteredLeftCurrent  = 0.0f;
    filteredRightCurrent = 0.0f;
    writeMotorHardware(0, 0);
    updateOpticalStatusLeds();
    digitalWrite(PIN_LED_HB, HIGH);
    Serial.println(F("⚠️  [FAILSAFE ENGAGED] Signal lost for >500ms! All motors 0.00V GND Locked."));
  }

  // 3. 50 Hz Analog Telemetry Sampling Across All 4 Current Pins (every 20ms)
  if (now - lastAdcTick >= 20) {
    lastAdcTick = now;
    sampleAnalogTelemetry();
  }

  // 4. 100 Hz Motion Ramping Engine (every 10ms)
  if (now - lastLoopTick >= 10) {
    lastLoopTick = now;
    if (!failsafeActive) {
      updateRampingEngine();
    }
  }
}
