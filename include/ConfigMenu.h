#pragma once

#include <Arduino.h>

bool isConfigMenuActive();
void configMenuOpen();
void configMenuNext();
void configMenuSelect();
void configMenuBack();
void configMenuAdjust(int delta);
void getConfigMenuDisplay(String &line1, String &line2);

void loadAutomationSettings();
void saveAutomationSettings();
