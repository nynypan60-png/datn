#include <Arduino.h>
#include <WiFi.h>
#include <SPIFFS.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <Arduino_JSON.h>
#include <DHT.h>

#include <Preferences.h>
#include "esp_task_wdt.h"

#include "BlynkConfig.h"
#include "ButtonController.h"
#include "ConfigMenu.h"
#include "LCD_I2c.h"
#include "RelayController.h"
#include "ThresholdTypes.h"

Preferences prefs;
#define WDT_TIMEOUT 15

int errorCount = 0;

String getSliderValues();
void notifyClients(String respone);
extern String sensor1;
extern String sensor2;
extern String sensor3;
// ========= Sensor ============
unsigned long lastSend = 0;
const unsigned long SEND_INTERVAL = 500; // ms
constexpr uint8_t RAIN_DIGITAL_PIN = 32;   // Cổng D0 của module mưa
constexpr bool RAIN_ACTIVE_LOW = true;     // D0 = LOW khi có mưa
float t = -999;
float h = -999;
float soilMoisture = -999;  // Độ ẩm đất %
int rainSensor = 0;         // 1 = mưa, 0 = khô

// Bộ lọc EMA cho tín hiệu analog để tránh nhiễu
static float soilFiltered = 0.0f;
constexpr float SOIL_FILTER_ALPHA = 0.2f; // 0..1, càng nhỏ càng mượt

// Ngưỡng cài đặt
int thresold_NHIETDO = 32;  // độ C (bật quạt)
int thresold_NHIETDO_OFF = 28;  // độ C (tắt quạt - hysteresis)
int thresold_DOAM = 85;     // % độ ẩm không khí (bật quạt)
int thresold_DOAM_OFF = 75; // % độ ẩm không khí (tắt quạt)
int thresold_DOAM_DAT = 50; // % độ ẩm đất (bật bơm)
int thresold_DOAM_DAT_OFF = 80; // % độ ẩm đất (tắt bơm)
int thresold_FAN_SOIL_ON = 40;  // % đất khô để bật quạt
int thresold_FAN_SOIL_OFF = 70; // % đất ẩm để tắt quạt

// Rule enable (0/1) cho menu 2 và WebSocket config
int ruleFanTempEnable = 1;
int ruleFanHumidityEnable = 1;
int ruleFanSoilEnable = 0;
int ruleFanRainOnEnable = 0;
int rulePumpSoilEnable = 1;
int rulePumpRainLockEnable = 1;
int ruleBuzzerRainEnable = 1;
int ruleServoRainCloseEnable = 1;
int servoOpenAngleSetting = 0;
int servoClosedAngleSetting = 90;

// Trạng thái relay - extern từ RelayController.cpp
extern bool relayFanState;
extern bool relayPumpState;
extern bool relayBuzzerState;

// DHT11
#define DHTtype DHT11
#define DHTpin 25  // Relocated to GPIO25 for cleaner routing
DHT dht(DHTpin , DHTtype);

ThresholdTarget currentAdjustTarget = ThresholdTarget::Temperature;

void refreshLCDStatus();
void sendSenSorWeb();
JSONVar makeRuleEntry(const String &text, bool metState);

void readSensor() {
  t = dht.readTemperature();
  h = dht.readHumidity();
  
  // Đọc độ ẩm đất (GPIO 34)
  int soilRaw = analogRead(34);
  soilFiltered = SOIL_FILTER_ALPHA * soilRaw + (1.0f - SOIL_FILTER_ALPHA) * soilFiltered;
  int soilAvg = static_cast<int>(soilFiltered + 0.5f);
  soilAvg = constrain(soilAvg, 0, 4095);
  soilMoisture = map(soilAvg, 0, 4095, 0, 100);
  
  // Đọc cảm biến mưa qua chân digital D0
  int rainDigital = digitalRead(RAIN_DIGITAL_PIN);
  bool rainActive = RAIN_ACTIVE_LOW ? (rainDigital == LOW) : (rainDigital == HIGH);
  rainSensor = rainActive ? 1 : 0;

  Serial.printf("Temp: %.1f | Humi: %.1f | Soil: %.1f%% (raw %d) | Rain: %s (D0=%d)\n",
                t, h, soilMoisture, soilRaw, rainSensor ? "MUA" : "TANH", rainDigital);
}


// =============== Blynk ===============
BlynkTimer timer;

void sendSensorBlynk() {
  if(isnan(t) || isnan(h))
  {
    t = 50;
    h = 50;
  }

  Serial.println("Gia tri doc tu cam bien gui len Blynk: ");
  Serial.println("Temp: " + String(t));
  Serial.println("Hum: " + String(h));
  Serial.println("Soil: " + String(soilMoisture));
  Serial.println("Rain: " + String(rainSensor));

  Blynk.virtualWrite(V0 , t);           // Temperature
  Blynk.virtualWrite(V1 , h);           // Humidity
  Blynk.virtualWrite(V2 , soilMoisture);// Soil Moisture
  Blynk.virtualWrite(V3 , rainSensor);  // Rain Sensor
}

void printValueSenSor() {
  
}

void refreshLCDStatus() {
  displayStatus(t, h, soilMoisture, rainSensor, thresold_NHIETDO, thresold_DOAM, thresold_DOAM_DAT,
                static_cast<uint8_t>(currentAdjustTarget), powerEnabled, manualMode,
                relayFanState, relayPumpState, relayBuzzerState);
}

const char* thresholdLabel(ThresholdTarget target) {
  switch (target) {
    case ThresholdTarget::Temperature:
      return "nhiệt độ";
    case ThresholdTarget::Humidity:
      return "độ ẩm";
    case ThresholdTarget::Soil:
      return "độ ẩm đất";
    default:
      return "";
  }
}

void syncThresholdStrings() {
  sensor1 = String(thresold_NHIETDO);
  sensor2 = String(thresold_DOAM);
  sensor3 = String(thresold_DOAM_DAT);
}

struct RuleMeta {
  const char *label;
  int *value;
  int minValue;
  int maxValue;
  bool isBool;
};

static RuleMeta fanRules[] = {
    {"FAN_T_EN", &ruleFanTempEnable, 0, 1, true},
    {"FAN_T_ON", &thresold_NHIETDO, 0, 80, false},
    {"FAN_T_OFF", &thresold_NHIETDO_OFF, 0, 80, false},
    {"FAN_H_EN", &ruleFanHumidityEnable, 0, 1, true},
    {"FAN_H_ON", &thresold_DOAM, 0, 100, false},
    {"FAN_H_OFF", &thresold_DOAM_OFF, 0, 100, false},
    {"FAN_SOIL_EN", &ruleFanSoilEnable, 0, 1, true},
    {"FAN_SOIL_ON", &thresold_FAN_SOIL_ON, 0, 100, false},
    {"FAN_SOIL_OFF", &thresold_FAN_SOIL_OFF, 0, 100, false},
    {"FAN_RAIN_ON", &ruleFanRainOnEnable, 0, 1, true},
};

static RuleMeta pumpRules[] = {
    {"PUMP_SOIL_EN", &rulePumpSoilEnable, 0, 1, true},
    {"PUMP_SOIL_ON", &thresold_DOAM_DAT, 0, 100, false},
    {"PUMP_SOIL_OFF", &thresold_DOAM_DAT_OFF, 0, 100, false},
    {"PUMP_RAIN_OFF", &rulePumpRainLockEnable, 0, 1, true},
};

static RuleMeta buzzerRules[] = {
    {"BUZZER_RAIN", &ruleBuzzerRainEnable, 0, 1, true},
};

static RuleMeta servoRules[] = {
    {"SERVO_RAIN", &ruleServoRainCloseEnable, 0, 1, true},
    {"SERVO_OPEN", &servoOpenAngleSetting, 0, 180, false},
    {"SERVO_CLOSE", &servoClosedAngleSetting, 0, 180, false},
};

const char *kDeviceNames[] = {"FAN", "PUMP", "BUZZER", "SERVO"};

enum class ConfigMenuLevel : uint8_t { Device = 0, Rule = 1 };

bool configMenuActive = false;
ConfigMenuLevel configMenuLevel = ConfigMenuLevel::Device;
uint8_t selectedDevice = 0;
uint8_t selectedRule = 0;

struct AutomationSnapshot {
  int tempOn;
  int tempOff;
  int humOn;
  int humOff;
  int soilPumpOn;
  int soilPumpOff;
  int fanSoilOn;
  int fanSoilOff;
  int enFanTemp;
  int enFanHum;
  int enFanSoil;
  int enFanRain;
  int enPumpSoil;
  int enPumpRain;
  int enBuzzerRain;
  int enServoRain;
  int servoOpen;
  int servoClose;
};

AutomationSnapshot configBackup;

size_t getRuleCount(uint8_t deviceIdx) {
  switch (deviceIdx) {
    case 0:
      return sizeof(fanRules) / sizeof(fanRules[0]);
    case 1:
      return sizeof(pumpRules) / sizeof(pumpRules[0]);
    case 2:
      return sizeof(buzzerRules) / sizeof(buzzerRules[0]);
    case 3:
      return sizeof(servoRules) / sizeof(servoRules[0]);
    default:
      return 0;
  }
}

RuleMeta *getRuleMeta(uint8_t deviceIdx, uint8_t ruleIdx) {
  switch (deviceIdx) {
    case 0:
      return (ruleIdx < getRuleCount(0)) ? &fanRules[ruleIdx] : nullptr;
    case 1:
      return (ruleIdx < getRuleCount(1)) ? &pumpRules[ruleIdx] : nullptr;
    case 2:
      return (ruleIdx < getRuleCount(2)) ? &buzzerRules[ruleIdx] : nullptr;
    case 3:
      return (ruleIdx < getRuleCount(3)) ? &servoRules[ruleIdx] : nullptr;
    default:
      return nullptr;
  }
}

AutomationSnapshot captureSnapshot() {
  AutomationSnapshot s;
  s.tempOn = thresold_NHIETDO;
  s.tempOff = thresold_NHIETDO_OFF;
  s.humOn = thresold_DOAM;
  s.humOff = thresold_DOAM_OFF;
  s.soilPumpOn = thresold_DOAM_DAT;
  s.soilPumpOff = thresold_DOAM_DAT_OFF;
  s.fanSoilOn = thresold_FAN_SOIL_ON;
  s.fanSoilOff = thresold_FAN_SOIL_OFF;
  s.enFanTemp = ruleFanTempEnable;
  s.enFanHum = ruleFanHumidityEnable;
  s.enFanSoil = ruleFanSoilEnable;
  s.enFanRain = ruleFanRainOnEnable;
  s.enPumpSoil = rulePumpSoilEnable;
  s.enPumpRain = rulePumpRainLockEnable;
  s.enBuzzerRain = ruleBuzzerRainEnable;
  s.enServoRain = ruleServoRainCloseEnable;
  s.servoOpen = servoOpenAngleSetting;
  s.servoClose = servoClosedAngleSetting;
  return s;
}

void applySnapshot(const AutomationSnapshot &s) {
  thresold_NHIETDO = s.tempOn;
  thresold_NHIETDO_OFF = s.tempOff;
  thresold_DOAM = s.humOn;
  thresold_DOAM_OFF = s.humOff;
  thresold_DOAM_DAT = s.soilPumpOn;
  thresold_DOAM_DAT_OFF = s.soilPumpOff;
  thresold_FAN_SOIL_ON = s.fanSoilOn;
  thresold_FAN_SOIL_OFF = s.fanSoilOff;
  ruleFanTempEnable = s.enFanTemp;
  ruleFanHumidityEnable = s.enFanHum;
  ruleFanSoilEnable = s.enFanSoil;
  ruleFanRainOnEnable = s.enFanRain;
  rulePumpSoilEnable = s.enPumpSoil;
  rulePumpRainLockEnable = s.enPumpRain;
  ruleBuzzerRainEnable = s.enBuzzerRain;
  ruleServoRainCloseEnable = s.enServoRain;
  servoOpenAngleSetting = s.servoOpen;
  servoClosedAngleSetting = s.servoClose;
  setRoofServoAngles(servoOpenAngleSetting, servoClosedAngleSetting);
  syncThresholdStrings();
}


void persistThreshold(ThresholdTarget target, bool syncBlynk = true) {
  switch (target) {
    case ThresholdTarget::Temperature:
      prefs.putInt("NhietDo" , thresold_NHIETDO);
      sensor1 = String(thresold_NHIETDO);
      if (syncBlynk) {
        Blynk.virtualWrite(V10 , thresold_NHIETDO);
      }
      break;
    case ThresholdTarget::Humidity:
      prefs.putInt("DoAm" , thresold_DOAM);
      sensor2 = String(thresold_DOAM);
      if (syncBlynk) {
        Blynk.virtualWrite(V11 , thresold_DOAM);
      }
      break;
    case ThresholdTarget::Soil:
      prefs.putInt("DoAmDat", thresold_DOAM_DAT);
      sensor3 = String(thresold_DOAM_DAT);
      break;
  }

  notifyClients(getSliderValues());
  refreshLCDStatus();
}

void saveAutomationSettings() {
  prefs.putInt("NhietDo", thresold_NHIETDO);
  prefs.putInt("NhietDoOff", thresold_NHIETDO_OFF);
  prefs.putInt("DoAm", thresold_DOAM);
  prefs.putInt("DoAmOff", thresold_DOAM_OFF);
  prefs.putInt("DoAmDat", thresold_DOAM_DAT);
  prefs.putInt("DoAmDatOff", thresold_DOAM_DAT_OFF);
  prefs.putInt("FanSoilOn", thresold_FAN_SOIL_ON);
  prefs.putInt("FanSoilOff", thresold_FAN_SOIL_OFF);
  prefs.putInt("FanTempEn", ruleFanTempEnable);
  prefs.putInt("FanHumEn", ruleFanHumidityEnable);
  prefs.putInt("FanSoilEn", ruleFanSoilEnable);
  prefs.putInt("FanRainEn", ruleFanRainOnEnable);
  prefs.putInt("PumpSoilEn", rulePumpSoilEnable);
  prefs.putInt("PumpRainEn", rulePumpRainLockEnable);
  prefs.putInt("BuzzerRainEn", ruleBuzzerRainEnable);
  prefs.putInt("ServoRainEn", ruleServoRainCloseEnable);
  prefs.putInt("ServoOpen", servoOpenAngleSetting);
  prefs.putInt("ServoClose", servoClosedAngleSetting);
  syncThresholdStrings();
}

void loadAutomationSettings() {
  thresold_NHIETDO = prefs.getInt("NhietDo", 32);
  thresold_NHIETDO_OFF = prefs.getInt("NhietDoOff", 28);
  thresold_DOAM = prefs.getInt("DoAm", 85);
  thresold_DOAM_OFF = prefs.getInt("DoAmOff", 75);
  thresold_DOAM_DAT = prefs.getInt("DoAmDat", 50);
  thresold_DOAM_DAT_OFF = prefs.getInt("DoAmDatOff", 80);
  thresold_FAN_SOIL_ON = prefs.getInt("FanSoilOn", 40);
  thresold_FAN_SOIL_OFF = prefs.getInt("FanSoilOff", 70);
  ruleFanTempEnable = prefs.getInt("FanTempEn", 1);
  ruleFanHumidityEnable = prefs.getInt("FanHumEn", 1);
  ruleFanSoilEnable = prefs.getInt("FanSoilEn", 0);
  ruleFanRainOnEnable = prefs.getInt("FanRainEn", 0);
  rulePumpSoilEnable = prefs.getInt("PumpSoilEn", 1);
  rulePumpRainLockEnable = prefs.getInt("PumpRainEn", 1);
  ruleBuzzerRainEnable = prefs.getInt("BuzzerRainEn", 1);
  ruleServoRainCloseEnable = prefs.getInt("ServoRainEn", 1);
  servoOpenAngleSetting = prefs.getInt("ServoOpen", 0);
  servoClosedAngleSetting = prefs.getInt("ServoClose", 90);
  setRoofServoAngles(servoOpenAngleSetting, servoClosedAngleSetting);
  syncThresholdStrings();
}

void adjustThreshold(ThresholdTarget target, int delta) {
  bool changed = false;

  switch (target) {
    case ThresholdTarget::Temperature: {
      int newValue = constrain(thresold_NHIETDO + delta, 0, 80);
      if (newValue != thresold_NHIETDO) {
        thresold_NHIETDO = newValue;
        changed = true;
      }
      break;
    }

    case ThresholdTarget::Humidity: {
      int newValue = constrain(thresold_DOAM + delta, 0, 100);
      if (newValue != thresold_DOAM) {
        thresold_DOAM = newValue;
        changed = true;
      }
      break;
    }

    case ThresholdTarget::Soil: {
      int newValue = constrain(thresold_DOAM_DAT + delta, 0, 100);
      if (newValue != thresold_DOAM_DAT) {
        thresold_DOAM_DAT = newValue;
        changed = true;
      }
      break;
    }
  }

  if (changed) {
    persistThreshold(target);
    int displayValue = 0;
    switch (target) {
      case ThresholdTarget::Temperature:
        displayValue = thresold_NHIETDO;
        break;
      case ThresholdTarget::Humidity:
        displayValue = thresold_DOAM;
        break;
      case ThresholdTarget::Soil:
        displayValue = thresold_DOAM_DAT;
        break;
    }
    Serial.printf("Threshold %s -> %d\n", thresholdLabel(target), displayValue);
  }
}

void cycleAdjustTarget() {
  uint8_t idx = static_cast<uint8_t>(currentAdjustTarget);
  idx = (idx + 1) % 3;
  currentAdjustTarget = static_cast<ThresholdTarget>(idx);
  Serial.printf("Điều chỉnh ngưỡng: %s\n", thresholdLabel(currentAdjustTarget));
  refreshLCDStatus();
}

bool isConfigMenuActive() {
  return configMenuActive;
}

void configMenuOpen() {
  configMenuActive = true;
  configMenuLevel = ConfigMenuLevel::Device;
  selectedDevice = 0;
  selectedRule = 0;
  configBackup = captureSnapshot();
  refreshLCDStatus();
}

void configMenuNext() {
  if (!configMenuActive) {
    return;
  }

  if (configMenuLevel == ConfigMenuLevel::Device) {
    selectedDevice = (selectedDevice + 1) % 4;
  } else {
    size_t count = getRuleCount(selectedDevice);
    if (count > 0) {
      selectedRule = (selectedRule + 1) % count;
    }
  }
  refreshLCDStatus();
}

void configMenuSelect() {
  if (!configMenuActive) {
    return;
  }

  if (configMenuLevel == ConfigMenuLevel::Device) {
    configMenuLevel = ConfigMenuLevel::Rule;
    selectedRule = 0;
  } else {
    configMenuLevel = ConfigMenuLevel::Device;
    selectedRule = 0;
  }
  refreshLCDStatus();
}

void configMenuBack() {
  if (!configMenuActive) {
    return;
  }

  if (configMenuLevel == ConfigMenuLevel::Rule) {
    configMenuLevel = ConfigMenuLevel::Device;
    selectedRule = 0;
  } else {
    saveAutomationSettings();
    configMenuActive = false;
    notifyClients(getSliderValues());
    sendSenSorWeb();
  }
  refreshLCDStatus();
}

void configMenuAdjust(int delta) {
  if (!configMenuActive || configMenuLevel != ConfigMenuLevel::Rule) {
    return;
  }

  RuleMeta *rule = getRuleMeta(selectedDevice, selectedRule);
  if (!rule) {
    return;
  }

  int next = *(rule->value);
  if (rule->isBool) {
    next = next == 0 ? 1 : 0;
  } else {
    next += delta;
  }
  next = constrain(next, rule->minValue, rule->maxValue);
  *(rule->value) = next;

  if (thresold_NHIETDO_OFF > thresold_NHIETDO) {
    thresold_NHIETDO_OFF = thresold_NHIETDO;
  }
  if (thresold_DOAM_OFF > thresold_DOAM) {
    thresold_DOAM_OFF = thresold_DOAM;
  }
  if (thresold_DOAM_DAT_OFF < thresold_DOAM_DAT) {
    thresold_DOAM_DAT_OFF = thresold_DOAM_DAT;
  }
  if (thresold_FAN_SOIL_OFF < thresold_FAN_SOIL_ON) {
    thresold_FAN_SOIL_OFF = thresold_FAN_SOIL_ON;
  }

  setRoofServoAngles(servoOpenAngleSetting, servoClosedAngleSetting);
  syncThresholdStrings();
  refreshLCDStatus();
  sendSenSorWeb();
}

void getConfigMenuDisplay(String &line1, String &line2) {
  if (!configMenuActive) {
    line1 = "";
    line2 = "";
    return;
  }

  line1 = "CFG ";
  line1 += kDeviceNames[selectedDevice];

  if (configMenuLevel == ConfigMenuLevel::Device) {
    line2 = "MODE:ENTER B:SV";
    return;
  }

  RuleMeta *rule = getRuleMeta(selectedDevice, selectedRule);
  if (!rule) {
    line2 = "NO RULE";
    return;
  }

  line2 = String(rule->label) + ":" + String(*(rule->value));
  if (rule->isBool) {
    line2 += (*(rule->value) == 0) ? "(OFF)" : "(ON)";
  }
}

JSONVar makeRuleEntry(const String &text, bool metState) {
  JSONVar entry;
  entry["text"] = text;
  entry["met"] = metState;
  return entry;
}

JSONVar buildConfigJson() {
  JSONVar cfg;
  cfg["fan_temp_en"] = ruleFanTempEnable;
  cfg["fan_temp_on"] = thresold_NHIETDO;
  cfg["fan_temp_off"] = thresold_NHIETDO_OFF;
  cfg["fan_humi_en"] = ruleFanHumidityEnable;
  cfg["fan_humi_on"] = thresold_DOAM;
  cfg["fan_humi_off"] = thresold_DOAM_OFF;
  cfg["fan_soil_en"] = ruleFanSoilEnable;
  cfg["fan_soil_on"] = thresold_FAN_SOIL_ON;
  cfg["fan_soil_off"] = thresold_FAN_SOIL_OFF;
  cfg["fan_rain_on"] = ruleFanRainOnEnable;
  cfg["pump_soil_en"] = rulePumpSoilEnable;
  cfg["pump_soil_on"] = thresold_DOAM_DAT;
  cfg["pump_soil_off"] = thresold_DOAM_DAT_OFF;
  cfg["pump_rain_off"] = rulePumpRainLockEnable;
  cfg["buzzer_rain"] = ruleBuzzerRainEnable;
  cfg["servo_rain"] = ruleServoRainCloseEnable;
  cfg["servo_open"] = servoOpenAngleSetting;
  cfg["servo_close"] = servoClosedAngleSetting;
  return cfg;
}

JSONVar buildThresholdNotes() {
  JSONVar notes;
  int idx = 0;
  notes[idx++] = "FAN: T>" + String(thresold_NHIETDO) + " bat, T<" + String(thresold_NHIETDO_OFF) + " tat";
  notes[idx++] = "FAN: H>" + String(thresold_DOAM) + " bat, H<" + String(thresold_DOAM_OFF) + " tat";
  notes[idx++] = "PUMP: Soil<" + String(thresold_DOAM_DAT) + " bat, Soil>" + String(thresold_DOAM_DAT_OFF) + " tat";
  notes[idx++] = "RAIN(1): Pump OFF=" + String(rulePumpRainLockEnable) + ", Buzzer ON=" + String(ruleBuzzerRainEnable) +
                 ", Servo close=" + String(ruleServoRainCloseEnable);
  notes[idx++] = "FAN optional: Soil ON/OFF (" + String(thresold_FAN_SOIL_ON) + "/" + String(thresold_FAN_SOIL_OFF) +
                 "), Rain ON=" + String(ruleFanRainOnEnable);
  return notes;
}

bool applyConfigByKey(const String &key, int value, bool saveNow) {
  bool changed = true;
  if (key == "fan_temp_en") {
    ruleFanTempEnable = constrain(value, 0, 1);
  } else if (key == "fan_temp_on") {
    thresold_NHIETDO = constrain(value, 0, 80);
  } else if (key == "fan_temp_off") {
    thresold_NHIETDO_OFF = constrain(value, 0, 80);
  } else if (key == "fan_humi_en") {
    ruleFanHumidityEnable = constrain(value, 0, 1);
  } else if (key == "fan_humi_on") {
    thresold_DOAM = constrain(value, 0, 100);
  } else if (key == "fan_humi_off") {
    thresold_DOAM_OFF = constrain(value, 0, 100);
  } else if (key == "fan_soil_en") {
    ruleFanSoilEnable = constrain(value, 0, 1);
  } else if (key == "fan_soil_on") {
    thresold_FAN_SOIL_ON = constrain(value, 0, 100);
  } else if (key == "fan_soil_off") {
    thresold_FAN_SOIL_OFF = constrain(value, 0, 100);
  } else if (key == "fan_rain_on") {
    ruleFanRainOnEnable = constrain(value, 0, 1);
  } else if (key == "pump_soil_en") {
    rulePumpSoilEnable = constrain(value, 0, 1);
  } else if (key == "pump_soil_on") {
    thresold_DOAM_DAT = constrain(value, 0, 100);
  } else if (key == "pump_soil_off") {
    thresold_DOAM_DAT_OFF = constrain(value, 0, 100);
  } else if (key == "pump_rain_off") {
    rulePumpRainLockEnable = constrain(value, 0, 1);
  } else if (key == "buzzer_rain") {
    ruleBuzzerRainEnable = constrain(value, 0, 1);
  } else if (key == "servo_rain") {
    ruleServoRainCloseEnable = constrain(value, 0, 1);
  } else if (key == "servo_open") {
    servoOpenAngleSetting = constrain(value, 0, 180);
  } else if (key == "servo_close") {
    servoClosedAngleSetting = constrain(value, 0, 180);
  } else {
    changed = false;
  }

  if (!changed) {
    return false;
  }

  if (thresold_NHIETDO_OFF > thresold_NHIETDO) {
    thresold_NHIETDO_OFF = thresold_NHIETDO;
  }
  if (thresold_DOAM_OFF > thresold_DOAM) {
    thresold_DOAM_OFF = thresold_DOAM;
  }
  if (thresold_DOAM_DAT_OFF < thresold_DOAM_DAT) {
    thresold_DOAM_DAT_OFF = thresold_DOAM_DAT;
  }
  if (thresold_FAN_SOIL_OFF < thresold_FAN_SOIL_ON) {
    thresold_FAN_SOIL_OFF = thresold_FAN_SOIL_ON;
  }

  setRoofServoAngles(servoOpenAngleSetting, servoClosedAngleSetting);
  syncThresholdStrings();

  if (saveNow) {
    saveAutomationSettings();
  }

  notifyClients(getSliderValues());
  refreshLCDStatus();
  sendSenSorWeb();
  return true;
}



// =========== Wifi ====================
const char* ssid = "SN441";
const char* password = "mothaiba";

void wifiEvent(WiFiEvent_t event) {
  switch (event)
  {
    case SYSTEM_EVENT_STA_DISCONNECTED:
      Serial.println("Wifi disconnect");
      WiFi.reconnect();
      break;
    
    case SYSTEM_EVENT_STA_GOT_IP:
      Serial.print("Wifi connected , IP: ");
      Serial.println(WiFi.localIP());
      break;

    default:
      break;
  }
}

void initWifi() {
  WiFi.mode(WIFI_STA);            
  WiFi.begin(ssid , password);
  Serial.println("Connecting to Wifi ...");
  WiFi.onEvent(wifiEvent);
}


// ================= SPIFFS ==================
void initSPIFFS() {
  if(!SPIFFS.begin()) {
    Serial.println("An error has occurred while mounting SPIFFS!");
  } 
  else {
    Serial.println("SPIFFS mounted successfully.");
  }
}


// ========= Server , WebSocket ==========
AsyncWebServer server(80);
AsyncWebSocket ws("/ws");

// ============= WebSocket ===============
JSONVar responeSensor;                           
String message = "";
String sensor1 = "0";
String sensor2 = "0";
String sensor3 = "0";

String getSliderValues() {
  responeSensor["sensor1"] = String(sensor1);
  responeSensor["sensor2"] = String(sensor2);
  responeSensor["sensor3"] = String(sensor3);

  String jsonString = JSON.stringify(responeSensor);
  return jsonString;
}

void notifyClients(String respone) {
  ws.textAll(respone);
}

void handleWebSocketRequest(void * arg, uint8_t *data, size_t len) {
  AwsFrameInfo *info = (AwsFrameInfo*) arg;

  if(info->final && info->index == 0 && info->len == len && info->opcode == WS_TEXT) {
    char msg[len + 1];        
    memcpy(msg, data, len);   
    msg[len] = '\0';          
    message = String(msg);    

    if (message.equalsIgnoreCase("modeAuto")) {
      setManualMode(false);
      return;
    }

    if (message.equalsIgnoreCase("modeManual")) {
      if (!powerEnabled) {
        setPowerState(true);
      }
      setManualMode(true);
      return;
    }

    if (message.startsWith("relay")) {
      int relayIndex = message.substring(5).toInt();
      handleRelayToggleRequest(relayIndex);
      return;
    }

    if (message.startsWith("cfg:")) {
      int first = message.indexOf(':', 4);
      if (first > 4) {
        String key = message.substring(4, first);
        int value = message.substring(first + 1).toInt();
        if (applyConfigByKey(key, value, true)) {
          Serial.printf("CFG %s -> %d\n", key.c_str(), value);
        }
      }
      return;
    }

    if(message.indexOf("1s") >= 0) {
      thresold_NHIETDO = message.substring(2).toInt();
      currentAdjustTarget = ThresholdTarget::Temperature;
      persistThreshold(ThresholdTarget::Temperature);
      Serial.printf("Giá trị 1: %d\n" , thresold_NHIETDO);
    }

    if(message.indexOf("2s") >= 0) {
      thresold_DOAM = message.substring(2).toInt();
      currentAdjustTarget = ThresholdTarget::Humidity;
      persistThreshold(ThresholdTarget::Humidity);
      Serial.printf("Giá trị 2: %d\n" , thresold_DOAM);
    }

    if(message.indexOf("3s") >= 0) {
      thresold_DOAM_DAT = message.substring(2).toInt();
      currentAdjustTarget = ThresholdTarget::Soil;
      persistThreshold(ThresholdTarget::Soil);
      Serial.printf("Giá trị 3 (Soil Moisture): %d\n" , thresold_DOAM_DAT);
    }

    if(strcmp((char *)data , "getValues") == 0) {
      Serial.printf("Gia tri ban dau %s\n" , getSliderValues());
      notifyClients(getSliderValues());
      sendSenSorWeb();
    }
  }

}

void onEvent(AsyncWebSocket * server, AsyncWebSocketClient * client, AwsEventType type, void * arg, uint8_t *data, size_t len) {
  switch (type)
  {
  case WS_EVT_CONNECT:
    Serial.printf("WebSocket client #%u connected from %s" , client->id() , client->remoteIP().toString().c_str());
    sensor1 = String(thresold_NHIETDO);
    sensor2 = String(thresold_DOAM);
    sensor3 = String(thresold_DOAM_DAT);
    notifyClients(getSliderValues());
    break;
    
  case WS_EVT_DISCONNECT:
    Serial.printf("WebSocket client #%u disconnected\n", client->id());
    break;

  case WS_EVT_DATA:
    handleWebSocketRequest(arg , data , len);
    break;
  
  default:
    break;
  }
}

void initWebSocket() {
  ws.onEvent(onEvent);
  server.addHandler(&ws);
}

void sendSenSorWeb() {
    JSONVar data;
    data["temperature"] = t;
    data["humidity"] = h;
    data["soilMoisture"] = soilMoisture;
    data["rainSensor"] = rainSensor;
    data["relay1"] = relayFanState;       // Quạt
    data["relay2"] = relayPumpState;      // Bơm
    data["relay3"] = relayBuzzerState;    // Còi
    data["manualMode"] = manualMode;
    data["powerEnabled"] = powerEnabled;
    data["target"] = static_cast<int>(currentAdjustTarget);
    data["config"] = buildConfigJson();
    data["notes"] = buildThresholdNotes();

    bool isRaining = (rainSensor == 1);
    bool soilDry = soilMoisture < thresold_DOAM_DAT;
    bool soilMoistEnough = soilMoisture > thresold_DOAM_DAT_OFF;
    bool fanTempHigh = t > thresold_NHIETDO;
    bool fanTempLow = t < thresold_NHIETDO_OFF;
    bool fanHumidityHigh = h > thresold_DOAM;
    bool fanHumidityLow = h < thresold_DOAM_OFF;
    bool fanSoilDry = soilMoisture < thresold_FAN_SOIL_ON;
    bool fanSoilWet = soilMoisture > thresold_FAN_SOIL_OFF;

    JSONVar logic;

    JSONVar fanInfo;
    JSONVar fanRules;
    int fanIdx = 0;
    fanRules[fanIdx++] = makeRuleEntry("FAN_T_EN=" + String(ruleFanTempEnable) + ", T>" + String(thresold_NHIETDO) + " ➜ bật", ruleFanTempEnable && fanTempHigh);
    fanRules[fanIdx++] = makeRuleEntry("FAN_T_EN=" + String(ruleFanTempEnable) + ", T<" + String(thresold_NHIETDO_OFF) + " ➜ tắt", ruleFanTempEnable && fanTempLow);
    fanRules[fanIdx++] = makeRuleEntry("FAN_H_EN=" + String(ruleFanHumidityEnable) + ", H>" + String(thresold_DOAM) + " ➜ bật", ruleFanHumidityEnable && fanHumidityHigh);
    fanRules[fanIdx++] = makeRuleEntry("FAN_H_EN=" + String(ruleFanHumidityEnable) + ", H<" + String(thresold_DOAM_OFF) + " ➜ tắt", ruleFanHumidityEnable && fanHumidityLow);
    fanRules[fanIdx++] = makeRuleEntry("FAN_SOIL_EN=" + String(ruleFanSoilEnable) + ", Soil<" + String(thresold_FAN_SOIL_ON) + " ➜ bật", ruleFanSoilEnable && fanSoilDry);
    fanRules[fanIdx++] = makeRuleEntry("FAN_SOIL_EN=" + String(ruleFanSoilEnable) + ", Soil>" + String(thresold_FAN_SOIL_OFF) + " ➜ tắt", ruleFanSoilEnable && fanSoilWet);
    fanRules[fanIdx++] = makeRuleEntry("FAN_RAIN_ON=" + String(ruleFanRainOnEnable) + ", Rain=1 ➜ bật", ruleFanRainOnEnable && isRaining);
    fanInfo["rules"] = fanRules;
    logic["fan"] = fanInfo;

    JSONVar pumpInfo;
    JSONVar pumpRules;
    int pumpIdx = 0;
    pumpRules[pumpIdx++] = makeRuleEntry("PUMP_RAIN_OFF=" + String(rulePumpRainLockEnable) + ", Rain=1 ➜ tắt bơm", rulePumpRainLockEnable && isRaining);
    pumpRules[pumpIdx++] = makeRuleEntry("PUMP_SOIL_EN=" + String(rulePumpSoilEnable) + ", Soil<" + String(thresold_DOAM_DAT) + " ➜ bật", rulePumpSoilEnable && soilDry);
    pumpRules[pumpIdx++] = makeRuleEntry("PUMP_SOIL_EN=" + String(rulePumpSoilEnable) + ", Soil>" + String(thresold_DOAM_DAT_OFF) + " ➜ tắt", rulePumpSoilEnable && soilMoistEnough);
    pumpInfo["rules"] = pumpRules;
    logic["pump"] = pumpInfo;

    JSONVar buzzerInfo;
    JSONVar buzzerRules;
    int buzzerIdx = 0;
    buzzerRules[buzzerIdx++] = makeRuleEntry("BUZZER_RAIN=" + String(ruleBuzzerRainEnable) + ", Rain=1 ➜ bật còi", ruleBuzzerRainEnable && isRaining);
    buzzerRules[buzzerIdx++] = makeRuleEntry("Rain=0 hoặc BUZZER_RAIN=0 ➜ tắt còi", !isRaining || !ruleBuzzerRainEnable);
    buzzerInfo["rules"] = buzzerRules;
    logic["buzzer"] = buzzerInfo;

    JSONVar domeInfo;
    JSONVar domeRules;
    int domeIdx = 0;
    bool servoClosed = isRoofClosed();
    bool domeOpen = !servoClosed;
    domeRules[domeIdx++] = makeRuleEntry("SERVO_RAIN=" + String(ruleServoRainCloseEnable) + ", Rain=1 ➜ đóng mái", ruleServoRainCloseEnable && isRaining && servoClosed);
    domeRules[domeIdx++] = makeRuleEntry("Rain=0 hoặc SERVO_RAIN=0 ➜ mở mái", (!isRaining || !ruleServoRainCloseEnable) && domeOpen);
    domeInfo["open"] = domeOpen;
    domeInfo["openAngle"] = servoOpenAngleSetting;
    domeInfo["closeAngle"] = servoClosedAngleSetting;
    domeInfo["rules"] = domeRules;
    logic["dome"] = domeInfo;

    data["logic"] = logic;

    String payload = JSON.stringify(data);

    Serial.println("gia tri doc len Web: ");
    ws.textAll(payload);
    Serial.println(payload);
    ws.cleanupClients();
}


void setup() {
  Serial.begin(115200);
  dht.begin();
  
  // Khởi tạo các pin cảm biến
  pinMode(34, INPUT);               // Soil moisture sensor (analog)
  pinMode(RAIN_DIGITAL_PIN, INPUT); // Rain sensor (D0 digital output)

  // Initialize I2C LCD (SDA=21, SCL=23) and print the required message
  initLCD();
  printMessage();

  delay(1000);
  esp_task_wdt_init(WDT_TIMEOUT , true);
  esp_task_wdt_add(NULL);

  initRelayPins();
  initButtons();

  prefs.begin("Gia tri nguong" ,false);
  loadAutomationSettings();

  initWifi();
  initSPIFFS();

  initWebSocket();

  // Hiển thị trạng thái ban đầu lên LCD
  displayStatus(t, h, soilMoisture, rainSensor, thresold_NHIETDO, thresold_DOAM, thresold_DOAM_DAT,
                static_cast<uint8_t>(currentAdjustTarget), powerEnabled, manualMode,
                relayFanState, relayPumpState, relayBuzzerState);
  
  // ========== render web ===========
  server.on("/" ,HTTP_GET , [](AsyncWebServerRequest *request) {
    if(SPIFFS.exists("/index.html")) {
      AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/index.html", "text/html");
      response->addHeader("Cache-Control", "no-store, no-cache, must-revalidate, max-age=0");
      response->addHeader("Pragma", "no-cache");
      response->addHeader("Expires", "0");
      request->send(response);
    } else {
      request->send(200 , "text/html" , "<h1>No index.html found</h1>");
    }
  });
  server.serveStatic("/" , SPIFFS , "/").setCacheControl("no-store, no-cache, must-revalidate, max-age=0");
  server.begin();

  // ======== Blynk ==========
  Blynk.begin(BLYNK_AUTH_TOKEN , ssid , password);
}

void loop() {
  // Vòng lặp chính gồm 3 trạng thái: chạy Blynk + giao diện,
  // dừng sớm nếu người dùng tắt nguồn, và ở chế độ Auto thì kiểm tra
  // ngưỡng để bật/tắt relay.
  Blynk.run();
  handleButtons();

  if (!powerEnabled) {
    esp_task_wdt_reset();
    return;
  }

  unsigned long now = millis();
  readSensor();

  if(now - lastSend >= SEND_INTERVAL) {
    lastSend = now;

    sendSenSorWeb();
    sendSensorBlynk();
    refreshLCDStatus();
  }

  // Relay on/off - Chế độ Auto với logic phức tạp (Pump, Fan, Buzzer, Hysteresis)
  handleAutoMode();

  esp_task_wdt_reset();
}

BLYNK_WRITE(V6) {
  if (!powerEnabled) {
    setPowerState(true);
  }

  setManualMode(true);
  int pinValue = param.asInt();
  applyTemperatureRelay(pinValue == 1);
}

BLYNK_WRITE(V7) {
  if (!powerEnabled) {
    setPowerState(true);
  }

  setManualMode(true);
  int pinValue = param.asInt();
  applyHumidityRelay(pinValue == 1);
}

BLYNK_WRITE(V9) {
  int mode = param.asInt();
  bool manual = mode != 1;
  setManualMode(manual, false);
}

BLYNK_WRITE(V10) {
  thresold_NHIETDO = param.asInt();
  persistThreshold(ThresholdTarget::Temperature, false);
  currentAdjustTarget = ThresholdTarget::Temperature;
  Serial.printf("Slider V10 set threshold: %d\n", thresold_NHIETDO);
}

BLYNK_WRITE(V11) {
  thresold_DOAM = param.asInt();
  persistThreshold(ThresholdTarget::Humidity, false);
  currentAdjustTarget = ThresholdTarget::Humidity;
  Serial.printf("Slider V11 set threshold: %d\n", thresold_DOAM);
}

