# ESP32 IoT Environmental Monitoring System

## Project Overview
This is an ESP32-based IoT project for monitoring environmental conditions (temperature, humidity, and dust) with web interface and Blynk integration.

## Key Architecture Components

### Hardware Integration
- Temperature/Humidity: DHT11 sensor on pin 13
- Dust Sensor: Sharp GP2Y10 sensor (voltage pin 34, LED pin 25)
- Status LEDs: Temperature (pin 22), Humidity (pin 5), Dust (pin 2)

### Software Components
- **Web Interface** (`data/`): Browser-based dashboard with real-time updates
- **Sensor Management** (`src/SharpGP2Y10.*`): Custom implementation for dust sensor
- **Main Controller** (`src/main.cpp`): Core logic and integration

## Critical Workflows

### Development Setup
1. Uses PlatformIO for ESP32 development
2. Required libraries (defined in `platformio.ini`):
   - ESPAsyncWebServer-esphome
   - DHT sensor library
   - Arduino_JSON
   - Blynk
   - Time

### Data Flow
1. Sensors read every 2000ms (`SEND_INTERVAL`)
2. Data sent simultaneously to:
   - Web interface via WebSocket
   - Blynk cloud via virtual pins V0-V2

### State Management
- Uses ESP32 Preferences for persistent threshold storage
- Thresholds for:
  - Temperature: Default 35°C (V10)
  - Humidity: Default 80% (V11)
  - Dust: Default 8.15 µg/m³ (V12)

## Key Integration Points

### Blynk Integration
- Template ID: TMPL6Jz6zCaGZ
- Virtual pins mapping:
  - V0-V2: Sensor readings
  - V3-V5: LED status
  - V6-V8: Manual controls
  - V9: Mode switch (Auto/Manual)
  - V10-V12: Threshold controls

### Web Interface
- Serves static files from SPIFFS
- WebSocket endpoint: `/ws`
- JSON protocol for sensor data and threshold updates

## Project-Specific Patterns

### Error Handling
- Sensor read failures default to value 50
- WiFi auto-reconnect on disconnection
- Watchdog timer (15 seconds) for system stability

### Operating Modes
- Auto mode: LED control based on thresholds
- Manual mode: Direct LED control via Blynk

### File Structure
- `/data`: Web interface files
- `/src`: Core ESP32 code
- `/include`, `/lib`: Extension points for additional modules