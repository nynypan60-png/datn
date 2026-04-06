#include "LCD_I2c.h"
#include "ConfigMenu.h"
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// Common I2C addr for many 16x2/20x4 backpacks is 0x27 or 0x3F.
// If 0x27 doesn't work, change to 0x3F.
static const uint8_t LCD_ADDR = 0x27;
// 16 columns x 2 rows typical
static const uint8_t LCD_COLS = 16;
static const uint8_t LCD_ROWS = 2;

// Create LCD object (address, cols, rows)
LiquidCrystal_I2C lcd(LCD_ADDR, LCD_COLS, LCD_ROWS);

// Variables for scrolling
static unsigned long lastScrollTime = 0;
static uint8_t scrollPos = 0;
static const unsigned long SCROLL_INTERVAL = 300; // ms
static String fullLine1 = "";
static bool needsScroll = false;

// Variables for rain sensor throttling
static unsigned long lastRainUpdateTime = 0;
static const unsigned long RAIN_UPDATE_INTERVAL = 1500; // ms - 1.5 seconds
static int cachedRainSensor = 0;
static bool useRainCache = false;

void initLCD() {
  // On ESP32 use Wire.begin(SDA, SCL)
  Wire.begin(21, 22); // SDA = GPIO21, SCL = GPIO22

  // Initialize LCD
  lcd.init();        // initialize the lcd
  lcd.backlight();   // turn on backlight
  lcd.clear();
}

void printMessage() {
    lcd.setCursor(0, 0);
    lcd.print("DO AN TOT NGHIEP");
    lcd.setCursor(0, 1);
    lcd.print("GVHD: NTN BHT TQT");
}

void padTo16(String &s) {
  while (s.length() < 16) s += ' ';
  if (s.length() > 16) s = s.substring(0, 16);
}

void displayStatus(float t, float h, float d, int rainSensor,
                   float th_t, float th_h, float th_s,
                   uint8_t currentTarget,
                   bool powerEnabled, bool manualMode,
                   bool relay1State, bool relay2State, bool relay3State) {
  if (isConfigMenuActive()) {
    String line1;
    String line2;
    getConfigMenuDisplay(line1, line2);
    padTo16(line1);
    padTo16(line2);
    lcd.setCursor(0, 0);
    lcd.print(line1);
    lcd.setCursor(0, 1);
    lcd.print(line2);
    return;
  }

  // Update rain cache every 1.5 seconds
  unsigned long now = millis();
  if (now - lastRainUpdateTime >= RAIN_UPDATE_INTERVAL) {
    lastRainUpdateTime = now;
    cachedRainSensor = rainSensor;
    useRainCache = false;  // Updated, use new value
  } else {
    useRainCache = true;   // Within interval, use cache
  }
  
  // Line 1: Sensors (T:xx.x H:xx% S:xx%) - Scrolling if too long
  String sensorLine = "T:";
  if (isnan(t)) sensorLine += "--"; else sensorLine += String(t, 1);
  sensorLine += " H:";
  if (isnan(h)) sensorLine += "--"; else sensorLine += String(h, 0);
  sensorLine += "% S:";
  if (isnan(d)) sensorLine += "--"; else sensorLine += String(d, 0);
  sensorLine += "%";
  
  fullLine1 = sensorLine;
  needsScroll = (sensorLine.length() > LCD_COLS);
  
  // Handle scrolling if needed
  String displayLine1;
  if (needsScroll) {
    if (millis() - lastScrollTime >= SCROLL_INTERVAL) {
      lastScrollTime = millis();
      scrollPos++;
      if (scrollPos > (fullLine1.length() - LCD_COLS + 1)) {
        scrollPos = 0;
      }
    }
    displayLine1 = fullLine1.substring(scrollPos, scrollPos + LCD_COLS);
    padTo16(displayLine1);
  } else {
    displayLine1 = sensorLine;
    padTo16(displayLine1);
    scrollPos = 0;
  }
  
  // Line 2: Threshold + Relay status + Weather + Mode
  String line2 = "";
  
  // Display current threshold
  switch (currentTarget) {
    case 0: // Temperature
      line2 += "T" + String((int)th_t);
      break;
    case 1: // Humidity
      line2 += "H" + String((int)th_h);
      break;
    case 2: // Soil Moisture
      line2 += "S" + String((int)th_s);
      break;
    default:
      line2 += "-- ";
  }
  
  line2 += " R";
  line2 += relay1State ? "1" : "0";
  line2 += relay2State ? "1" : "0";
  line2 += relay3State ? "1" : "0";
  
  // Display mode + weather: "A MUA" or "M TANH"
  String modeChar = manualMode ? "M" : "A";
  line2 += " " + modeChar + " ";
  
  int rainVal = useRainCache ? cachedRainSensor : rainSensor;
  if (rainVal == 1) {  // 1 = mưa
    line2 += "MUA";
  } else {
    line2 += "TANH";
  }
  
  padTo16(line2);
  
  lcd.setCursor(0, 0);
  lcd.print(displayLine1);
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

