/*
 * ===============================================================================
 * CYBERROVER X5 — BENCH TEST 15: ESP32 (30-PIN) TB6612FNG COMPLETE DIAGNOSTIC
 * ===============================================================================
 * Lead Architect : Veer Pratap Saw (Veer) | Class 10 Student
 * Target Hardware: 30-Pin Micro-USB ESP32 DevKit V1 + TB6612FNG + Multimeter
 * Purpose        : Verify every half-bridge (Forward, Reverse, 50% PWM, Standby)
 *                  on a suspected half-damaged TB6612FNG using ONLY F-F jumpers.
 *
 * 10-WIRE F-F JUMPER WIRING (NO BREADBOARD REQUIRED):
 *   ESP32 30-Pin        --->  TB6612FNG Pin
 *   ----------------------------------------
 *   3V3                 --->  VCC   (3.3V Logic Power)
 *   VIN (~5V USB)       --->  VM    (Safe current-limited test supply!)
 *   GND                 --->  GND   (Common Ground)
 *   GPIO 27 (D27)       --->  STBY  (Standby Control)
 *   GPIO 19 (D19)       --->  PWMA  (Channel A Speed)
 *   GPIO 25 (D25)       --->  AIN1  (Channel A Dir 1)
 *   GPIO 26 (D26)       --->  AIN2  (Channel A Dir 2)
 *   GPIO 18 (D18)       --->  PWMB  (Channel B Speed)
 *   GPIO 32 (D32)       --->  BIN1  (Channel B Dir 1)
 *   GPIO 33 (D33)       --->  BIN2  (Channel B Dir 2)
 *
 * MULTIMETER SETUP:
 *   Set multimeter to DC Volts (20V range). Keep BLACK probe on ESP32's 2nd GND pin.
 *   Use Serial Monitor (115200 baud) to step through tests 0 to 7!
 * ===============================================================================
 */

#include <Arduino.h>

#define PIN_STBY  27
#define PIN_PWMA  19
#define PIN_AIN1  25
#define PIN_AIN2  26

#define PIN_PWMB  18
#define PIN_BIN1  32
#define PIN_BIN2  33

#define PWM_FREQ_HZ 5000
#define PWM_RES_BIT 8

// Core v2.x vs v3.x compatible PWM helpers
void setupPwmPin(uint8_t pin, uint8_t legacyChannel) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcAttach(pin, PWM_FREQ_HZ, PWM_RES_BIT);
#else
  ledcSetup(legacyChannel, PWM_FREQ_HZ, PWM_RES_BIT);
  ledcAttachPin(pin, legacyChannel);
#endif
}

void writePwmPin(uint8_t pin, uint8_t legacyChannel, uint8_t duty) {
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
  ledcWrite(pin, duty);
#else
  ledcWrite(legacyChannel, duty);
#endif
}

void setChannelA(bool in1, bool in2, uint8_t pwm) {
  digitalWrite(PIN_AIN1, in1 ? HIGH : LOW);
  digitalWrite(PIN_AIN2, in2 ? HIGH : LOW);
  writePwmPin(PIN_PWMA, 0, pwm);
}

void setChannelB(bool in1, bool in2, uint8_t pwm) {
  digitalWrite(PIN_BIN1, in1 ? HIGH : LOW);
  digitalWrite(PIN_BIN2, in2 ? HIGH : LOW);
  writePwmPin(PIN_PWMB, 1, pwm);
}

void printMenu() {
  Serial.println("\n=======================================================");
  Serial.println(" TB6612FNG MULTIMETER DIAGNOSTIC MENU (115200 BAUD)");
  Serial.println("=======================================================");
  Serial.println(" [0] ALL OFF / STANDBY (Check for leaking MOSFETs = 0V)");
  Serial.println(" [1] CH-A FORWARD 100% (AIN1=H, AIN2=L) -> AO1=+VM, AO2=0V");
  Serial.println(" [2] CH-A REVERSE 100% (AIN1=L, AIN2=H) -> AO1=0V,  AO2=+VM");
  Serial.println(" [3] CH-A 50% PWM      (AIN1=H, AIN2=L) -> AO1=~half VM");
  Serial.println(" [4] CH-B FORWARD 100% (BIN1=H, BIN2=L) -> BO1=+VM, BO2=0V");
  Serial.println(" [5] CH-B REVERSE 100% (BIN1=L, BIN2=H) -> BO1=0V,  BO2=+VM");
  Serial.println(" [6] CH-B 50% PWM      (BIN1=L, BIN2=H) -> BO2=~half VM");
  Serial.println(" [7] ZERO-PCB COMBO    (Both ON: AO1=+VM AND BO2=+VM)");
  Serial.println(" [m] Print this menu again");
  Serial.println("=======================================================");
  Serial.println("Type a number (0-7) and press Enter:");
}

void runTestState(char cmd) {
  switch (cmd) {
    case '0':
      digitalWrite(PIN_STBY, LOW);
      setChannelA(false, false, 0);
      setChannelB(false, false, 0);
      Serial.println("\n>>> [TEST 0] STANDBY OFF");
      Serial.println("    EXPECTED: AO1=0.0V, AO2=0.0V, BO1=0.0V, BO2=0.0V");
      break;

    case '1':
      digitalWrite(PIN_STBY, HIGH);
      setChannelB(false, false, 0);
      setChannelA(true, false, 255);
      Serial.println("\n>>> [TEST 1] CH-A FORWARD 100% (AIN1=3.3V, AIN2=GND, PWMA=100%)");
      Serial.println("    EXPECTED: AO1 = +4.7V (or +12V), AO2 = 0.0V | Diff(AO1-AO2) = +VM");
      break;

    case '2':
      digitalWrite(PIN_STBY, HIGH);
      setChannelB(false, false, 0);
      setChannelA(false, true, 255);
      Serial.println("\n>>> [TEST 2] CH-A REVERSE 100% (AIN1=GND, AIN2=3.3V, PWMA=100%)");
      Serial.println("    EXPECTED: AO1 = 0.0V, AO2 = +4.7V (or +12V) | Diff(AO1-AO2) = -VM");
      break;

    case '3':
      digitalWrite(PIN_STBY, HIGH);
      setChannelB(false, false, 0);
      setChannelA(true, false, 128);
      Serial.println("\n>>> [TEST 3] CH-A 50% PWM TEST (AIN1=3.3V, AIN2=GND, PWMA=50%)");
      Serial.println("    EXPECTED: AO1 = ~2.3V (on USB) or ~6.0V (on 12V), AO2 = 0.0V");
      break;

    case '4':
      digitalWrite(PIN_STBY, HIGH);
      setChannelA(false, false, 0);
      setChannelB(true, false, 255);
      Serial.println("\n>>> [TEST 4] CH-B FORWARD 100% (BIN1=3.3V, BIN2=GND, PWMB=100%)");
      Serial.println("    EXPECTED: BO1 = +4.7V (or +12V), BO2 = 0.0V | Diff(BO1-BO2) = +VM");
      break;

    case '5':
      digitalWrite(PIN_STBY, HIGH);
      setChannelA(false, false, 0);
      setChannelB(false, true, 255);
      Serial.println("\n>>> [TEST 5] CH-B REVERSE 100% (BIN1=GND, BIN2=3.3V, PWMB=100%)");
      Serial.println("    EXPECTED: BO1 = 0.0V, BO2 = +4.7V (or +12V) | Diff(BO2-BO1) = +VM");
      break;

    case '6':
      digitalWrite(PIN_STBY, HIGH);
      setChannelA(false, false, 0);
      setChannelB(false, true, 128);
      Serial.println("\n>>> [TEST 6] CH-B 50% PWM TEST (BIN1=GND, BIN2=3.3V, PWMB=50%)");
      Serial.println("    EXPECTED: BO1 = 0.0V, BO2 = ~2.3V (on USB) or ~6.0V (on 12V)");
      break;

    case '7':
      digitalWrite(PIN_STBY, HIGH);
      setChannelA(true, false, 255);  // Your Zero-PCB Channel A (LED: AO1+, AO2-)
      setChannelB(false, true, 255);  // Your Zero-PCB Channel B (Buzzer: BO2+, BO1-)
      Serial.println("\n>>> [TEST 7] ZERO-PCB SIMULTANEOUS TEST (BOTH CHANNELS ON)");
      Serial.println("    EXPECTED CH-A (LED):    AO1 = +VM, AO2 = 0.0V");
      Serial.println("    EXPECTED CH-B (Buzzer): BO2 = +VM, BO1 = 0.0V");
      break;

    case 'm':
    case 'M':
      printMenu();
      break;

    default:
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(800);

  pinMode(PIN_STBY, OUTPUT);
  pinMode(PIN_AIN1, OUTPUT);
  pinMode(PIN_AIN2, OUTPUT);
  pinMode(PIN_BIN1, OUTPUT);
  pinMode(PIN_BIN2, OUTPUT);

  setupPwmPin(PIN_PWMA, 0);
  setupPwmPin(PIN_PWMB, 1);

  runTestState('0');
  printMenu();
}

void loop() {
  if (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c != '\n' && c != '\r' && c != ' ') {
      runTestState(c);
    }
  }
}
