#pragma once

#include <Arduino.h>

extern bool manualMode;
extern bool powerEnabled;
extern bool relayFanState;
extern bool relayPumpState;
extern bool relayBuzzerState;

void initRelayPins();
void applyTemperatureRelay(bool on);
void applyHumidityRelay(bool on);
void applyBuzzerRelay(bool on);
void ensureRelaysOff();
void toggleRelayState(uint8_t relayIndex);
void handleRelayToggleRequest(uint8_t relayIndex);
void setManualMode(bool enableManual, bool syncToBlynk = true);
void setPowerState(bool enabled);
void handleAutoMode();
bool isRoofClosed();
void setRoofServoAngles(uint8_t openAngle, uint8_t closedAngle);
