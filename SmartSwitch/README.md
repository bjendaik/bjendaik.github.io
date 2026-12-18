# Solar Cloud · Smart Switch 0.1.0-dev.7

Firmware mới độc lập dành cho ESP32 Classic (board ESP32 Dev Module, flash 4 MB; không phải ESP32-S3). **DEV.7 đơn giản hóa cấu hình mạng và bổ sung mục Smart Switch riêng trên Cloud; giữ phần GPIO/AP đã được xác nhận ở DEV.6. Chưa xác nhận toàn bộ lịch, MQTT và tải công suất thật của DEV.7.**

## Khả năng

- Mỗi relay có khoảng nghỉ ít nhất 1 giây giữa hai lần đổi trạng thái; áp dụng cả AP, MQTT và lịch. Lệnh tay quá nhanh bị từ chối, lịch đến trong khoảng nghỉ sẽ chờ. Xóa relay hoặc tắt an toàn khi reset được ưu tiên.

- 0–8 relay, mỗi relay có GPIO, tên và mức kích LOW/HIGH do người dùng chọn trên Solar Cloud hoặc web AP.
- 0–8 mốc giờ ON/OFF riêng từng relay, có ngày trong tuần và trạng thái kích hoạt; giờ Việt Nam UTC+7.
- Lịch lưu NVS và thực hiện trên ESP32, không cần tab hoặc MQTT. Sau khi mất nguồn, tất cả relay có cấu hình khởi động OFF; cần NTP hoặc đồng bộ giờ từ điện thoại ở AP để lịch chạy lại. Không chạy bù mốc đã qua. Lệnh tay giữ đến mốc kế tiếp. Chỉnh GPIO/mức kích khi relay đang bật bị từ chối; GPIO mới luôn OFF.
- Công tắc hiện trong bộ chọn thiết bị hiện có qua descriptor `device_type: smart_switch`. Biến tần cũ tiếp tục dùng dashboard cũ.
- MQTT TLS tự xác minh broker bằng bộ CA công cộng của ESP-IDF, topic/nonce/expiry giữ tương thích RPC Solar Cloud. Không thực thi yêu cầu retained, command hết hạn hay lệnh ghi trùng.
- Chỉ hỏi dữ liệu thiết bị đang được xem; không publish toàn bộ trạng thái định kỳ. Chưa hỗ trợ OTA, lịch đếm ngược, web LAN hoặc thay cấu hình Wi-Fi/MQTT qua Internet.

## Arduino IDE

- Chỉ hỗ trợ ESP32 core 3.3.0 và ArduinoJson 7.4.1; đã bỏ nhánh tương thích và build Core cũ.
- Chạy `python export_arduino.py` để tạo thư mục `ArduinoIDE/SmartSwitch`, mở sketch SmartSwitch.ino; không cần CSV hoặc file mã nguồn kèm theo.
- Board ESP32 Dev Module, flash 4MB, DIO, 40MHz, Default Partition Scheme (có sẵn trong ESP32 core), nạp USB, Serial Monitor 115200. Dùng trang AP ở dưới; không đưa mật khẩu vào kho mã.
- DEV.4 dùng Preferences trên NVS mặc định thay vì phân vùng riêng switch_nvs; không cần CSV, không tự xóa flash. Cấu hình đã lưu ở phân vùng riêng DEV.1–3 không tự chuyển sang phân vùng mặc định. DEV.7 không cần nhập/lưu CA PEM; cấu hình cũ vẫn đọc được, CA cũ bị bỏ qua.

## Nạp và dùng AP (không cần Internet)

1. Nạp ESP32 Classic qua Arduino IDE (4 MB, đúng board, phân vùng mặc định), mở Serial Monitor 115200.
2. Lần đầu, hoặc khi mất kết nối Wi-Fi router 30 giây, ESP32 tự phát Wi-Fi `SmartSwitch-xxxxxx`. Mật khẩu WPA2 riêng được tạo và lưu ổn định, in trên Serial Monitor. Nếu đã cấu hình, giữ BOOT 5 giây **khi ESP32 đang chạy** (không giữ lúc reset) hoặc gửi `AP` qua Serial để mở AP. Nếu cần xem lại mật khẩu, vào AP và đọc Serial.
3. Kết nối Wi-Fi đó, truy cập **http://192.168.4.1/** bằng trình duyệt. Nếu điện thoại báo không có Internet, chọn tiếp tục kết nối. Không cần DNS, app hay tài khoản cloud.
4. Thêm relay, chọn GPIO, mức kích, tên; bật/tắt, đặt lịch Bật hoặc Tắt theo giờ và ngày lặp. Bấm **Đồng bộ giờ điện thoại** trước khi dùng lịch nếu chưa đồng bộ NTP. Mốc giờ dùng UTC+7, không chạy bù mốc đã qua. Lịch vẫn chạy khi đóng web hoặc ngắt điện thoại, khi ESP32 còn nguồn.
5. AP và MQTT dùng chung relay/lịch đã lưu, nhưng AP chạy riêng (MQTT tạm ngắt). Có thể dùng AP mãi mà không cấu hình Wi-Fi/MQTT. Lịch lưu bền vững; sau mất nguồn, relay khởi động OFF và nếu không có NTP cần đồng bộ đồng hồ điện thoại lại.

## Kết nối Solar Cloud (tùy chọn)

- Từ trang AP, mở **Cài Wi-Fi / MQTT**. Điền Wi-Fi 2,4 GHz, hostname broker, port, username/password MQTT và prefix trùng `config.js`. Mặc định broker `kd11e3a5.ala.asia-southeast1.emqxsl.com`, cổng 8883, prefix `luxpower`. Không cần nhập `mqtts://` hoặc CA; firmware tự xác minh TLS qua bộ chứng chỉ CA công cộng của ESP-IDF (broker tự ký hoặc CA riêng không được hỗ trợ).
- Tạo MQTT user riêng: publish `<prefix>/<device_id>/state`, `.../availability`, `.../rpc/response/+`; subscribe `.../rpc/request`. User web dùng ACL vốn có.
- Lưu cấu hình để khởi động lại sang Wi-Fi router. Nếu đã lưu cấu hình thì có thể chọn **Thoát AP, dùng cấu hình đã lưu**. Khi khởi động lại tất cả relay về OFF. Cấu hình và lịch giữ nguyên. Nếu Wi-Fi không kết nối được trong 30 giây, AP mở lại.
- Đăng nhập website bản tích hợp và mở mục Smart Switch rồi chọn thiết bị công tắc. Chức năng điều khiển từ xa cần Internet và MQTT.
- Tùy chọn dự phòng qua USB: `provision.py` và `provision.example.json` vẫn tương thích; `INFO` xem trạng thái, `RESET_NETWORK` xóa cấu hình mạng và khởi động lại (giữ relay/lịch).

## Kiểm tra đầu ra GPIO (từ DEV.5)

- Cấu hình đầy đủ GPIO bằng gpio_config trên Core 3.3.0, đặt latch OFF trước khi kích hoạt driver. Bật input readback cùng output để đọc lại mức logic của chân.
- NVS mặc định không đổi so với DEV.4: không cần CSV, cấu hình relay/lịch không đổi.
- AP và Solar Cloud hiển thị mức logic đọc lại của GPIO. Serial Monitor 115200 ghi GPIO, ON/OFF, mức mong đợi và mức đọc được; lỗi khởi tạo/đọc lệch không được báo HTTP thành công.
- Đo không tải GPIO23 so với GND. Active HIGH: Bật khoảng 3,3 V/Tắt 0 V; active LOW ngược lại. Readback chỉ là mức logic digital ở chân, không xác nhận điện áp analog chính xác hay tiếp điểm relay.

## GPIO và an toàn

Allowlist: 13,14,18,19,21,22,23,25,26,27,32,33. Không chọn trùng chân. Không cho phép chân flash, GPIO input-only, strapping, UART hoặc GPIO16/17 có khả năng dành cho PSRAM. Danh sách bảo thủ cho ESP32 Classic, vẫn cần kiểm tra pinout chính xác board.

Trước khi thử, ngắt tải công suất; dùng đầu vào relay/driver tương thích mức 3,3 V và thiết kế phần cứng đưa relay về OFF cả khi reset/chưa nạp firmware. GPIO không cấp điện trực tiếp cho cuộn relay, và trạng thái logic trên web là lệnh đầu ra, không phải phản hồi tiếp điểm thực tế. Nếu điều khiển điện lưới, sử dụng phần cứng có định mức phù hợp, cách ly và bảo vệ, do người có chuyên môn thực hiện. Không dùng bản DEV cho tải an toàn quan trọng, tải cần liên động hoặc gia nhiệt không người trông coi.

## Kiểm thử

- `g++ -std=c++11 -Wall -Wextra -Werror test/schedule_test.cpp -o /tmp/switch-test && /tmp/switch-test` kiểm tra GPIO, lịch ngày/giờ, lịch trùng, chống lặp phút.
- `arduino-cli compile` kiểm tra build thật; kiểm thử thêm TLS/ACL, NTP, MQTT reconnect, GPIO thật và mất nguồn. Chỉ phát hành firmware sau khi các kiểm thử này qua.
- Từ thư mục gốc Pages, `python build-cloud.py` xây lại shell/router/Smart Switch, không tái sinh LuxPower dashboard hoặc thay vendor MQTT. `index.html` vẫn là trang độc lập đã nhúng mọi giao diện.

- `python SmartSwitch/test/cloud_mock_test.py` (từ thư mục gốc, cần Playwright + Chromium) kiểm tra bộ chọn thiết bị, cấu hình, bật/tắt, lịch và định tuyến RPC với MQTT giả lập, không liên hệ broker thật.
