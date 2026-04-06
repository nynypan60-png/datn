#ifndef LCD_I2C_H
#define LCD_I2C_H

#include <Arduino.h>

// Initialize the I2C bus (SDA=21, SCL=23) and the LCD.
// Provide two small helpers used by main.cpp:
//   initLCD() - initialize Wire and LCD hardware
//   printMessage() - write the required message to the LCD

void initLCD();
void printMessage();
// Hiển thị trạng thái lên LCD:
// - t, h, d, rainSensor: giá trị cảm biến (Temperature, Humidity, soilMoisture, Rain)
//   rainSensor: 1 = mưa, 0 = khô (từ chân D0)
// - th_t, th_h, th_s: ngưỡng hiện tại (Temperature, Humidity, Soil)
// - relay1/2/3State: trạng thái relay (true = ON)
// - currentTarget: 0=Temperature, 1=Humidity, 2=Soil
// - powerEnabled: nguồn chính
// - manualMode: chế độ manual
void displayStatus(float t, float h, float d, int rainSensor,
                   float th_t, float th_h, float th_s,
                   uint8_t currentTarget,
                   bool powerEnabled, bool manualMode,
                   bool relay1State, bool relay2State, bool relay3State);

#endif // LCD_I2C_

