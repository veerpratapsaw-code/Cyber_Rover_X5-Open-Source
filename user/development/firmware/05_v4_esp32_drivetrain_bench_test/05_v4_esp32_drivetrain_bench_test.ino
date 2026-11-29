/*
 * ===============================================================================
 * CYBERROVER X5 — V4 HARDWARE BENCH TEST: 30-PIN ESP32 + DUAL BTS7960 DRIVETRAIN
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 30-Pin Micro-USB ESP32 DevKit V1 + Dual BTS7960 43A Drivers
 * Purpose        : Verify motor wiring, direction polarity, smooth ramp up/down,
 *                  and paralleled R_IS+L_IS current sensing on GPIO 34 & 35.
 *
 * VEER'S VERIFIED ZERO-PCB PINOUT:
 *   [LEFT MOTOR DRIVER (BTS7960 #1)]
 *     - L_RPWM (Forward)  -> GPIO 32
 *     - L_LPWM (Reverse)  -> GPIO 33
 *     - L_IS   (R_IS+L_IS)-> GPIO 34 (ADC1_CH6)
 *
 *   [RIGHT MOTOR DRIVER (BTS7960 #2)]
 *     - R_RPWM (Forward)  -> GPIO 26
 *     - R_LPWM (Reverse)  -> GPIO 25
 *     - R_IS   (R_IS+L_IS)-> GPIO 35 (ADC1_CH7)
 *
 *   [POWER & LOGIC]
 *     - Buck 5V -> ESP32 VIN + BTS7960 VCC/R_EN/L_EN
 *     - Common GND shared across Battery, Buck, BTS7960s, and ESP32
 *
 * SAFETY: Place the rover on a raised stand/box before powering!
 *         Wheels begin a continuous FRONT -> BACK -> LEFT -> RIGHT cycle
 *         after a 3-second startup warning blink.
 * ===============================================================================
 */

#include <Arduino.h>

// --- Verified Soldered Pin Definitions ---
#define PIN_LEFT_IS     34
#define PIN_RIGHT_IS    35

#define PIN_LEFT_RPWM   32
#define PIN_LEFT_LPWM   33

#define PIN_RIGHT_RPWM  26
#define PIN_RIGHT_LPWM  25

#define PIN_STATUS_LED  2

// --- PWM Settings (Compatible with Core v2.x & v3.x) ---
// 10 kHz runs smoothly & reliably even with 5V BTS7960 VCC logic threshold
#define PWM_FREQ_HZ     10000
#define PWM_RES_BITS    8

// Legacy LEDC channels (used only if compiling on Arduino-ESP32 Core v2.x)
#define CH_L_RPWM       0
#define CH_L_LPWM       1
#define CH_R_RPWM       2
#define CH_R_LPWM       3

// --- Motion Tuning ---
#define MAX_TEST_PWM    220   // Peak ramp PWM (0 to 255)
#define RAMP_STEP_PWM   4     // PWM change per step
#define RAMP_STEP_MS    25    // 25ms per step (~1.4s ramp up, ~1.4s ramp down)
#define STOP_PAUSE_MS   1500  // Pause at 0 PWM between directions

// Paralleled R_IS + L_IS (1k || 1k = 500 Ohm -> ~0.0588 V/A -> Amps = V * 17.0)
#define IS_AMPS_PER_VOLT 17.0f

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

void setMotors(int16_t leftPwm, int16_t rightPwm) {
  leftPwm  = constrain(leftPwm, -255, 255);
  rightPwm = constrain(rightPwm, -255, 255);

  // Left BTS7960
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

  // Right BTS7960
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

float readCurrentAmps(uint8_t pin) {
  uint32_t mv = analogReadMilliVolts(pin);
  float amps = (mv / 1000.0f) * IS_AMPS_PER_VOLT;
  return (amps < 0.25f) ? 0.0f : amps; // Ignore bottom ADC noise floor
}

void runSmoothMove(const char *label, int8_t leftDir, int8_t rightDir) {
  Serial.println("\n-------------------------------------------------------");
  Serial.print(">>> STARTING MOVE: ");
  Serial.println(label);
  Serial.println("-------------------------------------------------------");

  uint32_t lastLog = 0;

  // Ramp UP: 0 -> MAX_TEST_PWM
  for (int pwm = 0; pwm <= MAX_TEST_PWM; pwm += RAMP_STEP_PWM) {
    int16_t lOut = leftDir * pwm;
    int16_t rOut = rightDir * pwm;
    setMotors(lOut, rOut);

    if (millis() - lastLog >= 200) {
      lastLog = millis();
      Serial.printf("[%s | UP]   L_PWM:%+4d  R_PWM:%+4d | L_IS:%.2fA  R_IS:%.2fA\n",
                    label, lOut, rOut, readCurrentAmps(PIN_LEFT_IS), readCurrentAmps(PIN_RIGHT_IS));
    }
    delay(RAMP_STEP_MS);
  }

  // Brief hold at peak
  delay(400);

  // Ramp DOWN: MAX_TEST_PWM -> 0
  for (int pwm = MAX_TEST_PWM; pwm >= 0; pwm -= RAMP_STEP_PWM) {
    int16_t lOut = leftDir * pwm;
    int16_t rOut = rightDir * pwm;
    setMotors(lOut, rOut);

    if (millis() - lastLog >= 200) {
      lastLog = millis();
      Serial.printf("[%s | DOWN] L_PWM:%+4d  R_PWM:%+4d | L_IS:%.2fA  R_IS:%.2fA\n",
                    label, lOut, rOut, readCurrentAmps(PIN_LEFT_IS), readCurrentAmps(PIN_RIGHT_IS));
    }
    delay(RAMP_STEP_MS);
  }

  // Hard Stop & Pause before next direction
  setMotors(0, 0);
  digitalWrite(PIN_STATUS_LED, LOW);
  Serial.printf("[%s] STOPPED (0V Active Brake). Resting %d ms...\n", label, STOP_PAUSE_MS);
  delay(STOP_PAUSE_MS);
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_STATUS_LED, OUTPUT);
  pinMode(PIN_LEFT_IS, INPUT);
  pinMode(PIN_RIGHT_IS, INPUT);

  // Lock all 4 PWM pins LOW immediately before attaching LEDC
  pinMode(PIN_LEFT_RPWM, OUTPUT);  digitalWrite(PIN_LEFT_RPWM, LOW);
  pinMode(PIN_LEFT_LPWM, OUTPUT);  digitalWrite(PIN_LEFT_LPWM, LOW);
  pinMode(PIN_RIGHT_RPWM, OUTPUT); digitalWrite(PIN_RIGHT_RPWM, LOW);
  pinMode(PIN_RIGHT_LPWM, OUTPUT); digitalWrite(PIN_RIGHT_LPWM, LOW);

  attachPwm(PIN_LEFT_RPWM, CH_L_RPWM);
  attachPwm(PIN_LEFT_LPWM, CH_L_LPWM);
  attachPwm(PIN_RIGHT_RPWM, CH_R_RPWM);
  attachPwm(PIN_RIGHT_LPWM, CH_R_LPWM);
  setMotors(0, 0);

  analogReadResolution(12);
  analogSetAttenuation(ADC_11db); // Full 0 - 3.3V range on GPIO 34 & 35

  Serial.println("\n=======================================================");
  Serial.println(" CYBERROVER X5 — V4 ESP32 + BTS7960 DRIVETRAIN TEST");
  Serial.println("=======================================================");
  Serial.println(" SAFETY DELAY: Lift wheels off ground! Starting in 3s...");

  for (int i = 0; i < 6; i++) {
    digitalWrite(PIN_STATUS_LED, HIGH); delay(250);
    digitalWrite(PIN_STATUS_LED, LOW);  delay(250);
  }
}

void loop() {
  digitalWrite(PIN_STATUS_LED, HIGH);
  runSmoothMove("FRONT (FWD)", +1, +1);

  digitalWrite(PIN_STATUS_LED, HIGH);
  runSmoothMove("BACK  (REV)", -1, -1);

  digitalWrite(PIN_STATUS_LED, HIGH);
  runSmoothMove("LEFT  TURN",  -1, +1);

  digitalWrite(PIN_STATUS_LED, HIGH);
  runSmoothMove("RIGHT TURN",  +1, -1);
}
