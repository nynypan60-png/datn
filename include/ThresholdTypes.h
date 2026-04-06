#pragma once

#include <Arduino.h>

enum class ThresholdTarget : uint8_t {
  Temperature = 0,
  Humidity,
  Soil
};

extern ThresholdTarget currentAdjustTarget;
