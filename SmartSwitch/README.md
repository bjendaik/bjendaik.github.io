# Solar Cloud · Smart Switch 0.1.0-dev.2

Firmware mới độc lập dành cho ESP32 Classic (board PlatformIO esp32dev, flash 4 MB; không phải ESP32-S3). **Bản thử nghiệm, chưa kiểm chứng trên phần cứng.**

## Khả năng

- 0–8 relay, mỗi relay có GPIO, tên và mức kích LOW/HIGH do người dùng chọn trên Solar Cloud.
- 0–8 mốc giờ ON/OFF riêng từng relay, có ngày trong tuần và trạng thái kích hoạt; giờ Việt Nam UTC+7.
- Lịch lưu NVS và thực hiện trên ESP32, không cần tab hoặc MQTT. Sau khi mất nguồn, tất cả relay có cấu hình khởi động OFF; cần NTP để lịch chạy lại. Không chạy bù mốc đã qua. Lệnh tay giữ đến mốc kế tiếp. Chỉnh GPIO/mức kích khi relay đang bật bị từ chối; GPIO mới luôn OFF.
- Công tắc hiện trong bộ chọn thiết bị hiện có qua descriptor `device_type: smart_switch`. Biến tần cũ tiếp tục dùng dashboard cũ.
- MQTT TLS bắt buộc xác minh CA, topic/nonce/expiry giữ tương thích RPC Solar Cloud. Không thực thi yêu cầu retained, command hết hạn hay lệnh ghi trùng.
- Chỉ hỏi dữ liệu thiết bị đang được xem; không publish toàn bộ trạng thái định kỳ. Chưa hỗ trợ OTA, lịch đếm ngược, web LAN hoặc thay cấu hình Wi-Fi/MQTT qua Internet.

## Arduino IDE

- ESP32 core 3.3.0 và ArduinoJson 7.4.1; cũng duy trì hỗ trợ 2.0.17 + 6.21.5.
- Chạy `python export_arduino.py` để tạo thư mục `ArduinoIDE/SmartSwitch`, mở sketch SmartSwitch.ino và giữ partitions.csv cùng thư mục.
- Board ESP32 Dev Module, flash 4MB, DIO, 40MHz, Default Partition Scheme (CSV đi kèm), nạp USB, Serial Monitor 115200. Dùng provisioning USB ở dưới; không đưa mật khẩu vào kho mã.
- DEV.2 cập nhật API MQTT ESP-IDF5 và ArduinoJson 7, giữ nguyên giao thức Solar Cloud, phân vùng NVS, lịch và cấu hình relay.

## Nạp và kết nối

1. Dùng ESP32 Classic phổ biến có 4 MB flash, cài PlatformIO. Từ thư mục SmartSwitch chạy `pio run`, sau đó `pio run -t upload` (đúng cổng USB). Đây là project mới có layout flash riêng, **không dùng firmware này cho ESP32-S3**.
2. Dùng `pio device monitor -b 115200` để đọc Device ID `switch_...`. Đóng serial monitor trước khi provision.
3. Tạo user MQTT riêng dành cho thiết bị. Cho publish `<prefix>/<device_id>/state`, `.../availability`, `.../rpc/response/+`, subscribe `.../rpc/request`. User web dùng ACL vốn có. Prefix phải trùng `config.js`. Dùng hostname broker TLS, không dùng địa chỉ WSS. Lấy CA root thích hợp từ tài liệu/bộ chứng chỉ chính thức của broker; không tắt kiểm tra TLS.
4. Sao chép `provision.example.json` ra ngoài repo, điền Wi-Fi, broker, MQTT user/password, CA PEM, prefix và tên thiết bị. Không commit file chứa thông tin thật. Cài pyserial (`python -m pip install pyserial`) và chạy `python provision.py COM5 đường-dẫn-file-riêng.json`. Đổi COM5 theo máy.
5. Đăng nhập website bản tích hợp. Chọn thiết bị “Công tắc · tên thiết bị”. Thêm relay, chọn GPIO/mức kích rồi tạo mốc Bật hoặc Tắt, các ngày lặp. Kiểm tra trạng thái ON/OFF trước khi nối tải thật.
6. Đổi mạng/broker bằng cổng USB: gửi dòng `RESET_NETWORK` (có thể dùng monitor), sau đó provisioning lại. Lệnh này đặt relay OFF rồi khởi động lại; cấu hình relay/lịch vẫn giữ. Gửi `INFO` để xem trạng thái mà không lộ thông tin đăng nhập.

## GPIO và an toàn

Allowlist: 13,14,18,19,21,22,23,25,26,27,32,33. Không chọn trùng chân. Không cho phép chân flash, GPIO input-only, strapping, UART hoặc GPIO16/17 có khả năng dành cho PSRAM. Danh sách bảo thủ cho ESP32 Classic, vẫn cần kiểm tra pinout chính xác board.

Trước khi thử, ngắt tải công suất; dùng đầu vào relay/driver tương thích mức 3,3 V và thiết kế phần cứng đưa relay về OFF cả khi reset/chưa nạp firmware. GPIO không cấp điện trực tiếp cho cuộn relay, và trạng thái logic trên web là lệnh đầu ra, không phải phản hồi tiếp điểm thực tế. Nếu điều khiển điện lưới, sử dụng phần cứng có định mức phù hợp, cách ly và bảo vệ, do người có chuyên môn thực hiện. Không dùng bản DEV cho tải an toàn quan trọng, tải cần liên động hoặc gia nhiệt không người trông coi.

## Kiểm thử

- `g++ -std=c++11 -Wall -Wextra -Werror test/schedule_test.cpp -o /tmp/switch-test && /tmp/switch-test` kiểm tra GPIO, lịch ngày/giờ, lịch trùng, chống lặp phút.
- `pio run` kiểm tra build thật; kiểm thử thêm TLS/ACL, NTP, MQTT reconnect, GPIO thật và mất nguồn. Chỉ phát hành firmware sau khi các kiểm thử này qua.
- Từ thư mục gốc Pages, `python build-cloud.py` xây lại shell/router/Smart Switch, không tái sinh LuxPower dashboard hoặc thay vendor MQTT. `index.html` vẫn là trang độc lập đã nhúng mọi giao diện.
