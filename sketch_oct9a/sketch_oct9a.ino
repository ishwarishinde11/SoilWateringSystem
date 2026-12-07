#include <Stepper.h>

// ==================================================
// PIN CONFIGURATION
// ==================================================
const int SOIL_PIN = A0;
const int TEMP_PIN = A1;
const int LDR_PIN  = A2;

const int STATUS_LED_PIN = 13;  // Indicator LED stays OFF
const int BUZZER_PIN = 4;

// 28BYJ-48 stepper + ULN2003 driver
const int STEPS_PER_REV = 2048;
Stepper motor(STEPS_PER_REV, 8, 9, 10, 11);

// ==================================================
// CALIBRATION SETTINGS
// ==================================================

// Soil sensor: higher raw reading means drier soil.
// Change these after testing your actual sensor.
const int SOIL_DRY_THRESHOLD = 600;
const int SOIL_WET_THRESHOLD = 500;

// Tank: the beam-blocked LDR reading should be lower
// than the reference reading captured with the tank empty.
const int LDR_BLOCK_DELTA = 100;
const int LDR_CALIBRATION_SAMPLES = 30;

// Temperature safety limit for an LM35 sensor.
const float MAX_TEMP_C = 800.0;

// ==================================================
// SYSTEM VARIABLES
// ==================================================
int ldrReference = 0;
int ldrThreshold = 0;

bool tankFull = false;
bool pumpOn = false;
bool overTemperature = false;

unsigned long lastReport = 0;
const unsigned long REPORT_INTERVAL_MS = 500;

// ==================================================
// RELEASE STEPPER COILS
// ==================================================
void releaseMotor() {
  digitalWrite(8, LOW);
  digitalWrite(9, LOW);
  digitalWrite(10, LOW);
  digitalWrite(11, LOW);
}

// ==================================================
// CALIBRATE LDR WITH TANK EMPTY
// ==================================================
void calibrateLDR() {
  long total = 0;

  Serial.println(
    "LDR calibration: keep tank empty and beam clear."
  );

  for (int i = 0; i < LDR_CALIBRATION_SAMPLES; i++) {
    total += analogRead(LDR_PIN);
    delay(100);
  }

  ldrReference = total / LDR_CALIBRATION_SAMPLES;
  ldrThreshold = ldrReference - LDR_BLOCK_DELTA;

  if (ldrThreshold < 0) {
    ldrThreshold = 0;
  }

  Serial.print("LDR reference X = ");
  Serial.println(ldrReference);
}

// ==================================================
// SETUP
// ==================================================
void setup() {
  Serial.begin(9600);

  pinMode(STATUS_LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(STATUS_LED_PIN, HIGH);
  digitalWrite(BUZZER_PIN, LOW);

  releaseMotor();
  motor.setSpeed(10);

  calibrateLDR();

  Serial.println("System started.");
}

// ==================================================
// MAIN LOOP
// ==================================================
void loop() {
  // Read sensors
  int soilRaw = analogRead(SOIL_PIN);
  int ldrRaw = analogRead(LDR_PIN);
  int tempRaw = analogRead(TEMP_PIN);

  // LM35 temperature conversion for a 5V ADC reference.
  // Change this if your sensor or ADC reference differs.
  float voltage = tempRaw * (5.0 / 1023.0);
  float temperatureC = voltage * 100.0;

  // Keep indicator LED OFF.
  digitalWrite(STATUS_LED_PIN, HIGH);

  // ----------------------------------------------
  // TANK DETECTION
  // X = clear-beam reference
  // Y = current LDR reading
  // Tank full when Y is sufficiently below X.
  // ----------------------------------------------
  ldrThreshold = ldrReference - LDR_BLOCK_DELTA;

  if (ldrThreshold < 0) {
    ldrThreshold = 0;
  }

  tankFull = (ldrRaw < ldrThreshold);

  // Update reference slowly only while the tank is
  // NOT full, to compensate for gradual light changes.
  // Do not update the reference while the beam is blocked.
  if (!tankFull) {
    ldrReference =
      (int)(0.98 * ldrReference + 0.02 * ldrRaw);
  }

  // Recalculate threshold after updating reference.
  ldrThreshold = ldrReference - LDR_BLOCK_DELTA;

  if (ldrThreshold < 0) {
    ldrThreshold = 0;
  }

  // ----------------------------------------------
  // TEMPERATURE SAFETY
  // ----------------------------------------------
  overTemperature = (temperatureC >= MAX_TEMP_C);

  // ----------------------------------------------
  // SOIL-BASED MOTOR CONTROL WITH HYSTERESIS
  // High soilRaw = dry; low soilRaw = wet.
  // ----------------------------------------------
  if (soilRaw >= SOIL_DRY_THRESHOLD) {
    pumpOn = true;
  } else if (soilRaw <= SOIL_WET_THRESHOLD) {
    pumpOn = false;
  }

  // Tank full or high temperature overrides soil control.
  if (tankFull || overTemperature) {
    pumpOn = false;
  }

  // ----------------------------------------------
  // BUZZER CONTROL
  // OFF when tank is not full.
  // ON only when the LDR beam is interrupted enough
  // to make the reading lower than the threshold.
  // ----------------------------------------------
  digitalWrite(
    BUZZER_PIN,
    tankFull ? HIGH : LOW
  );

  // ----------------------------------------------
  // MOTOR CONTROL
  // ----------------------------------------------
  if (pumpOn) {
    motor.step(8);
  } else {
    releaseMotor();
  }

  // ----------------------------------------------
  // SEND JSON TO PYTHON BACKEND
  // All field names match the Flask and frontend code.
  // ----------------------------------------------
  if (millis() - lastReport >= REPORT_INTERVAL_MS) {
    lastReport = millis();

    Serial.print("{\"soil_raw\":");
    Serial.print(soilRaw);

    Serial.print(",\"temperature_c\":");
    Serial.print(temperatureC, 1);

    Serial.print(",\"ldr_raw\":");
    Serial.print(ldrRaw);

    Serial.print(",\"ldr_reference\":");
    Serial.print(ldrReference);

    Serial.print(",\"ldr_threshold\":");
    Serial.print(ldrThreshold);

    Serial.print(",\"tank_full\":");
    Serial.print(tankFull ? "true" : "false");

    Serial.print(",\"over_temperature\":");
    Serial.print(overTemperature ? "true" : "false");

    Serial.print(",\"pump_on\":");
    Serial.print(pumpOn ? "true" : "false");

    Serial.println("}");
  }

  delay(20);
}