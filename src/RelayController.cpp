#include "RelayController.h"

#include "BlynkConfig.h"
#include <Arduino.h>

namespace {
constexpr uint8_t BUZZER_PIN = 27;  // Buzzer trên GPIO27
constexpr uint8_t PUMP_PIN = 14;    // Bơm nước trên GPIO14
constexpr uint8_t FAN_PIN = 13;     // Quạt trên GPIO13
constexpr uint8_t SERVO_PIN = 23;   // Servo điều khiển mái che trên GPIO23
constexpr uint8_t SERVO_PWM_CHANNEL = 4;
constexpr uint16_t SERVO_PWM_FREQ = 50;      // 50Hz cho servo
constexpr uint8_t SERVO_PWM_RES_BITS = 12;   // 12-bit resolution
constexpr uint16_t SERVO_MIN_US = 500;       // xấp xỉ 0°
constexpr uint16_t SERVO_MAX_US = 2400;      // xấp xỉ 180°

bool servoAttached = false;
bool roofClosedState = false;
uint8_t servoOpenAngle = 0;
uint8_t servoClosedAngle = 90;

void attachRoofServoIfNeeded() {
  if (!servoAttached) {
    ledcSetup(SERVO_PWM_CHANNEL, SERVO_PWM_FREQ, SERVO_PWM_RES_BITS);
    ledcAttachPin(SERVO_PIN, SERVO_PWM_CHANNEL);
    servoAttached = true;
  }
}

uint32_t angleToDuty(uint8_t angle) {
  angle = constrain(angle, 0, 180);
  uint16_t pulseWidth = map(angle, 0, 180, SERVO_MIN_US, SERVO_MAX_US);
  const uint32_t maxDuty = (1u << SERVO_PWM_RES_BITS) - 1;
  return (pulseWidth * SERVO_PWM_FREQ * maxDuty) / 1000000UL;
}

void driveRoofServo(uint8_t angle) {
  attachRoofServoIfNeeded();
  ledcWrite(SERVO_PWM_CHANNEL, angleToDuty(angle));
}

void setRoofClosedInternal(bool closed) {
  if (roofClosedState == closed && servoAttached) {
    return;
  }

  roofClosedState = closed;
  const uint8_t targetAngle = closed ? servoClosedAngle : servoOpenAngle;
  driveRoofServo(targetAngle);
  Serial.printf("Mái che -> %s (%d°)\n", closed ? "ĐÓNG" : "MỞ", targetAngle);
}
}

bool manualMode = false;  // false = Auto, true = Manual
bool powerEnabled = true;
bool relayFanState = false;      // Trạng thái quạt
bool relayPumpState = false;     // Trạng thái bơm
bool relayBuzzerState = false;   // Trạng thái còi

extern void refreshLCDStatus();
extern void sendSenSorWeb();
extern float t, h, soilMoisture;
extern int rainSensor;
extern int thresold_NHIETDO, thresold_NHIETDO_OFF, thresold_DOAM, thresold_DOAM_DAT, thresold_DOAM_DAT_OFF;
extern int thresold_DOAM_OFF, thresold_FAN_SOIL_ON, thresold_FAN_SOIL_OFF;
extern int ruleFanTempEnable, ruleFanHumidityEnable, ruleFanSoilEnable, ruleFanRainOnEnable;
extern int rulePumpSoilEnable, rulePumpRainLockEnable, ruleBuzzerRainEnable, ruleServoRainCloseEnable;

void initRelayPins() {
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(PUMP_PIN, OUTPUT);
  pinMode(FAN_PIN, OUTPUT);
  pinMode(SERVO_PIN, OUTPUT);
  attachRoofServoIfNeeded();
  setRoofClosedInternal(false);
  ensureRelaysOff();
}

void applyTemperatureRelay(bool on) {  // Điều khiển Quạt
  relayFanState = on;
  digitalWrite(FAN_PIN, on ? HIGH : LOW);
  Blynk.virtualWrite(V3, on ? HIGH : LOW);
  Blynk.virtualWrite(V6, on ? HIGH : LOW);
  refreshLCDStatus();
}

void applyHumidityRelay(bool on) {  // Điều khiển Bơm
  relayPumpState = on;
  digitalWrite(PUMP_PIN, on ? HIGH : LOW);
  Blynk.virtualWrite(V4, on ? HIGH : LOW);
  Blynk.virtualWrite(V7, on ? HIGH : LOW);
  refreshLCDStatus();
}

void applyBuzzerRelay(bool on) {  // Điều khiển Còi
  relayBuzzerState = on;
  digitalWrite(BUZZER_PIN, on ? HIGH : LOW);
  Blynk.virtualWrite(V5, on ? HIGH : LOW);
  Blynk.virtualWrite(V8, on ? HIGH : LOW);
}

void ensureRelaysOff() {
  applyTemperatureRelay(false);
  applyHumidityRelay(false);
  applyBuzzerRelay(false);
}

void setManualMode(bool enableManual, bool syncToBlynk) {
  if (manualMode == enableManual) {
    return;
  }

  manualMode = enableManual;
  if (syncToBlynk) {
    Blynk.virtualWrite(V9, manualMode ? 0 : 1);
  }
  Serial.printf("Manual mode %s\n", manualMode ? "ON" : "AUTO");
  refreshLCDStatus();
  sendSenSorWeb();
}

void setPowerState(bool enabled) {
  if (powerEnabled == enabled) {
    return;
  }

  powerEnabled = enabled;
  Serial.printf("Power button -> %s\n", powerEnabled ? "ON" : "OFF");

  if (!powerEnabled) {
    setManualMode(false);
    ensureRelaysOff();
  }
  refreshLCDStatus();
}

// ========= AUTO MODE CONTROL LOGIC =========
void handleAutoMode() {
  if (manualMode || !powerEnabled) {
    return;
  }

  const bool isRaining = (rainSensor == 1);  // 1 = mưa (D0 kích hoạt)
  if (ruleServoRainCloseEnable != 0 && isRaining) {
    setRoofClosedInternal(true);
  } else {
    setRoofClosedInternal(false);
  }

  if (ruleBuzzerRainEnable != 0) {
    applyBuzzerRelay(isRaining);
  } else {
    applyBuzzerRelay(false);
  }

  if (rulePumpRainLockEnable != 0 && isRaining) {
    applyHumidityRelay(false);
  } else if (rulePumpSoilEnable != 0) {
    if (soilMoisture < thresold_DOAM_DAT && !relayPumpState) {
      applyHumidityRelay(true);
    } else if (soilMoisture > thresold_DOAM_DAT_OFF && relayPumpState) {
      applyHumidityRelay(false);
    }
  }

  bool fanDecisionTaken = false;
  if (ruleFanRainOnEnable != 0 && isRaining) {
    applyTemperatureRelay(true);
    fanDecisionTaken = true;
  }

  if (!fanDecisionTaken && ruleFanTempEnable != 0) {
    if (t > thresold_NHIETDO) {
      applyTemperatureRelay(true);
      fanDecisionTaken = true;
    } else if (t < thresold_NHIETDO_OFF) {
      applyTemperatureRelay(false);
      fanDecisionTaken = true;
    }
  }

  if (!fanDecisionTaken && ruleFanHumidityEnable != 0) {
    if (h > thresold_DOAM) {
      applyTemperatureRelay(true);
      fanDecisionTaken = true;
    } else if (h < thresold_DOAM_OFF) {
      applyTemperatureRelay(false);
      fanDecisionTaken = true;
    }
  }

  if (!fanDecisionTaken && ruleFanSoilEnable != 0) {
    if (soilMoisture < thresold_FAN_SOIL_ON) {
      applyTemperatureRelay(true);
    } else if (soilMoisture > thresold_FAN_SOIL_OFF) {
      applyTemperatureRelay(false);
    }
  }
}

void toggleRelayState(uint8_t relayIndex) {
  switch (relayIndex) {
    case 1:  // Quạt
      applyTemperatureRelay(!relayFanState);
      break;
    case 2:  // Bơm
      applyHumidityRelay(!relayPumpState);
      break;
    case 3:  // Còi
      applyBuzzerRelay(!relayBuzzerState);
      break;
    default:
      break;
  }
}

void handleRelayToggleRequest(uint8_t relayIndex) {
  if (relayIndex < 1 || relayIndex > 3) {
    return;
  }

  if (!powerEnabled) {
    setPowerState(true);
  }
  setManualMode(true);
  toggleRelayState(relayIndex);
  sendSenSorWeb();
}

bool isRoofClosed() {
  return roofClosedState;
}

void setRoofServoAngles(uint8_t openAngle, uint8_t closedAngle) {
  servoOpenAngle = constrain(openAngle, 0, 180);
  servoClosedAngle = constrain(closedAngle, 0, 180);
  setRoofClosedInternal(roofClosedState);
}
