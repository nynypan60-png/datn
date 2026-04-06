#include "ButtonController.h"

#include <Arduino.h>

#include "ConfigMenu.h"
#include "RelayController.h"
#include "ThresholdTypes.h"

namespace {
constexpr uint8_t BTN_MODE = 15;   // BTN_MODE (Mode/Auto-Manual)
constexpr uint8_t BTN_REL1 = 19;    // BTN_REL1 (Relay 1) = D2 / GPIO2
constexpr uint8_t BTN_REL2 = 4;    // BTN_REL2 (Relay 2)
constexpr uint8_t BTN_REL3 = 16;   // BTN_REL3 (Relay 3)
constexpr uint8_t BTN_NGUONG = 17; // BTN_NGUONG (Threshold selection - cycles T, H, S)
constexpr uint8_t BTN_UP = 5;      // BTN_UP (Increase value)
constexpr uint8_t BTN_DOWN = 18;   // BTN_DOWN (Decrease value)

constexpr unsigned long BUTTON_DEBOUNCE_MS = 40;
constexpr unsigned long HOLD_REPEAT_START_MS = 350;
constexpr unsigned long HOLD_REPEAT_SLOW_MS = 180;
constexpr unsigned long HOLD_REPEAT_MEDIUM_MS = 90;
constexpr unsigned long HOLD_REPEAT_FAST_MS = 45;

struct ButtonState {
  uint8_t pin;
  bool stableState;
  bool lastReading;
  unsigned long lastChange;
  bool pressedEvent;
  bool releasedEvent;

  ButtonState(uint8_t pinNumber)
      : pin(pinNumber),
        stableState(HIGH),
        lastReading(HIGH),
        lastChange(0),
        pressedEvent(false),
        releasedEvent(false) {}
};

ButtonState btnMode(BTN_MODE);
ButtonState btnRel1(BTN_REL1);
ButtonState btnRel2(BTN_REL2);
ButtonState btnRel3(BTN_REL3);
ButtonState btnNguong(BTN_NGUONG);
ButtonState btnUp(BTN_UP);
ButtonState btnDown(BTN_DOWN);

unsigned long upHoldStart = 0;
unsigned long upLastRepeat = 0;
unsigned long downHoldStart = 0;
unsigned long downLastRepeat = 0;
}  // namespace

extern void adjustThreshold(ThresholdTarget target, int delta);

namespace {
void initButton(ButtonState &btn) {
  pinMode(btn.pin, INPUT_PULLUP);
  btn.stableState = digitalRead(btn.pin);
  btn.lastReading = btn.stableState;
  btn.lastChange = millis();
  btn.pressedEvent = false;
  btn.releasedEvent = false;
}

void refreshButton(ButtonState &btn, unsigned long now) {
  bool reading = digitalRead(btn.pin);
  if (reading != btn.lastReading) {
    btn.lastChange = now;
    btn.lastReading = reading;
  }

  if ((now - btn.lastChange) > BUTTON_DEBOUNCE_MS && reading != btn.stableState) {
    btn.stableState = reading;
    if (btn.stableState == LOW) {
      btn.pressedEvent = true;
    } else {
      btn.releasedEvent = true;
    }
  }
}

void clearButtonEvents(ButtonState &btn) {
  btn.pressedEvent = false;
  btn.releasedEvent = false;
}

unsigned long computeRepeatInterval(unsigned long holdMs) {
  if (holdMs >= 3500) {
    return HOLD_REPEAT_FAST_MS;
  }
  if (holdMs >= 1500) {
    return HOLD_REPEAT_MEDIUM_MS;
  }
  return HOLD_REPEAT_SLOW_MS;
}

void applyThresholdDelta(int delta) {
  if (isConfigMenuActive()) {
    configMenuAdjust(delta);
    return;
  }
  if (powerEnabled) {
    adjustThreshold(currentAdjustTarget, delta);
  }
}

void processAcceleratedHold(ButtonState &btn, unsigned long &holdStart, unsigned long &lastRepeat,
                            unsigned long now, int delta) {
  if (btn.stableState != LOW) {
    holdStart = 0;
    lastRepeat = 0;
    return;
  }

  if (holdStart == 0) {
    holdStart = now;
    lastRepeat = now;
    return;
  }

  unsigned long heldMs = now - holdStart;
  if (heldMs < HOLD_REPEAT_START_MS) {
    return;
  }

  unsigned long interval = computeRepeatInterval(heldMs);
  if ((now - lastRepeat) >= interval) {
    applyThresholdDelta(delta);
    lastRepeat = now;
  }
}
}  // namespace

void initButtons() {
  initButton(btnMode);
  initButton(btnRel1);
  initButton(btnRel2);
  initButton(btnRel3);
  initButton(btnNguong);
  initButton(btnUp);
  initButton(btnDown);
}

// State machine xử lý phím cứng:
// - Menu chính: relay/mode như cũ
// - Menu 2 (Config): điều hướng + chỉnh ngưỡng/rule bằng nhấn ngắn
void handleButtons() {
  unsigned long now = millis();
  refreshButton(btnMode, now);
  refreshButton(btnRel1, now);
  refreshButton(btnRel2, now);
  refreshButton(btnRel3, now);
  refreshButton(btnNguong, now);
  refreshButton(btnUp, now);
  refreshButton(btnDown, now);

  if (isConfigMenuActive()) {
    if (btnNguong.pressedEvent) {
      configMenuNext();
    }
    if (btnMode.pressedEvent) {
      configMenuSelect();
    }
    if (btnRel3.pressedEvent) {
      configMenuBack();
    }
    if (btnUp.pressedEvent) {
      applyThresholdDelta(1);
    }
    if (btnDown.pressedEvent) {
      applyThresholdDelta(-1);
    }
  } else {
    if (btnMode.pressedEvent && powerEnabled) {
      setManualMode(!manualMode);
    }
    if (btnRel1.pressedEvent) {
      handleRelayToggleRequest(1);
    }
    if (btnRel2.pressedEvent) {
      handleRelayToggleRequest(2);
    }
    if (btnRel3.pressedEvent) {
      handleRelayToggleRequest(3);
    }
    if (btnNguong.pressedEvent) {
      configMenuOpen();
    }
    if (btnUp.pressedEvent && powerEnabled) {
      applyThresholdDelta(1);
    }
    if (btnDown.pressedEvent && powerEnabled) {
      applyThresholdDelta(-1);
    }
  }

  processAcceleratedHold(btnUp, upHoldStart, upLastRepeat, now, 1);
  processAcceleratedHold(btnDown, downHoldStart, downLastRepeat, now, -1);

  clearButtonEvents(btnMode);
  clearButtonEvents(btnRel1);
  clearButtonEvents(btnRel2);
  clearButtonEvents(btnRel3);
  clearButtonEvents(btnNguong);
  clearButtonEvents(btnUp);
  clearButtonEvents(btnDown);
}
