# Hệ thống giám sát môi trường ESP32

Giải pháp giám sát nhiệt độ, độ ẩm, bụi mịn dùng ESP32, cảm biến DHT11, Sharp GP2Y10. Thiết bị cung cấp giao diện web (SPIFFS), điều khiển qua Blynk và màn hình LCD I2C.

## Kiến trúc phần mềm
- `src/main.cpp`: vòng lặp chính, đọc cảm biến, đồng bộ WebSocket/Blynk và triển khai thuật toán so sánh ngưỡng.
- `src/ButtonController.*`: module đọc và xử lý sự kiện nút cứng (debounce, combo MODE+UP, giữ để auto-repeat) và phát sinh hành động điều khiển.
- `src/RelayController.*`: điều khiển relay/thiết bị chấp hành, quản lý trạng thái nguồn & chế độ Manual/Auto, đồng bộ với Blynk và web.
- `src/SharpGP2Y10.*`: driver đo bụi GP2Y10, bọc logic đọc ADC/điều khiển LED.
- `src/LCD_I2c.*`: các hàm hiển thị trạng thái lên LCD 16x2 I2C.
- `data/`: giao diện web (HTML/CSS/JS) phục vụ qua SPIFFS; JS giao tiếp WebSocket `/ws`.
- `.pio/`, `.vscode/`: cấu hình PlatformIO.

### Luồng điều khiển chính
1. **Thu thập cảm biến**: hàm `readSensor()` đọc giá trị, lưu vào biến toàn cục.
2. **State machine nút bấm**: `handleButtons()` debounce > 40 ms, nhận biết nhấn giữ, kết hợp `MODE+UP` để đổi cảm biến đang điều chỉnh. Các sự kiện đưa về hành động (`setPowerState`, `setManualMode`, `adjustThreshold`, v.v.).
3. **Thuật toán Auto**: trong `loop()`, khi ở chế độ Auto sẽ so sánh giá trị đo với ngưỡng và bật/tắt relay tương ứng.
4. **Đồng bộ giao diện**: mỗi chu kỳ gửi JSON qua WebSocket và Blynk; LCD luôn hiển thị trạng thái mới nhất.

## Hướng dẫn biên dịch & nạp
Yêu cầu đã cài [PlatformIO CLI hoặc VS Code extension](https://docs.platformio.org/).

| Mục tiêu | Lệnh PlatformIO | Ghi chú |
| --- | --- | --- |
| Build firmware | `pio run` | Biên dịch code Arduino. |
| Nạp firmware | `pio run -t upload` | Cắm ESP32 qua USB trước khi chạy. |
| Đóng gói SPIFFS | `pio run -t buildfs` | Tạo image cho thư mục `data/`. |
| Nạp SPIFFS | `pio run -t uploadfs` | Dép nội dung web mới lên flash. |
| Serial monitor | `pio device monitor -b 115200` | Xem log (đặc biệt dòng IP Wi-Fi). |

> Nếu dùng VS Code, các tác vụ tương đương có sẵn trong bảng PlatformIO (Build, Upload, Build/Upload Filesystem Image).

## Ghi chú vận hành
- Mỗi relay có ngưỡng điều chỉnh qua web hoặc nút UP/DOWN. Tất cả ngưỡng được lưu trong `Preferences` nên vẫn tồn tại sau khi mất điện.
- Khi chuyển sang Manual, web và Blynk đều phản ánh trạng thái mới (qua `notifyClients()` và `virtualWrite`).
- SPIFFS cần được nạp lại mỗi khi thay đổi file trong `data/`.

## Phát triển thêm
- Để thêm cảm biến mới, tạo driver tương tự `SharpGP2Y10`, cập nhật JSON gửi cho web/Blynk.
- Nếu cần API REST, có thể đăng ký thêm route trong phần `server.on(...)` ngay dưới `initWebSocket()`.
