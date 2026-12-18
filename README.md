# Giám sát nhiệt độ – độ ẩm: ESP32 + DHT11 → GitHub → App Android

```
DHT11 ──GPIO4──> ESP32 ──HTTPS PUT (Base64)──> GitHub: data.json ──GET──> App (PWA/APK) trên điện thoại
```

## Cấu trúc repo

```
├── data.json                      # dữ liệu mới nhất do ESP32 ghi (ESP32 tự cập nhật)
├── esp32_dht11_github/            # mã nguồn Arduino
│   ├── esp32_dht11_github.ino
│   └── secrets.example.h          # mẫu; copy thành secrets.h (đã .gitignore)
└── docs/                          # ứng dụng web/PWA (bật GitHub Pages từ thư mục /docs)
    ├── index.html  manifest.webmanifest  sw.js  icon-*.png
```

---

## Câu 1 – Sơ đồ nối dây & GPIO

Module DHT11 3 chân (có sẵn điện trở kéo lên):

| DHT11 | ESP32 |
|-------|-------|
| VCC (+) | 3V3 |
| DATA (OUT) | **GPIO4** |
| GND (-) | GND |

```
        ESP32 DevKit                 DHT11 (module 3 chân)
      ┌──────────────┐              ┌───────────┐
      │          3V3 ├──────────────┤ VCC (+)   │
      │        GPIO4 ├──────────────┤ DATA (OUT)│
      │          GND ├──────────────┤ GND (-)   │
      └──────────────┘              └───────────┘
```

Nếu dùng cảm biến DHT11 4 chân rời: chân 1 = VCC, chân 2 = DATA, chân 3 để trống, chân 4 = GND,
và **thêm điện trở 10 kΩ nối giữa DATA và VCC** (kéo lên).

**Lý do chọn GPIO4:** là chân I/O số đa dụng, không phải chân strapping (GPIO0/2/5/12/15) nên không ảnh hưởng quá trình khởi động/nạp code;
không bị giới hạn "chỉ vào" như GPIO34–39; không trùng ADC2 (ADC2 không dùng được khi bật Wi-Fi); đầu ra điện áp 3.3 V tương thích DHT11.

## Câu 2 – Đọc DHT11 & Wi-Fi

Xem `esp32_dht11_github.ino`:
- `readSensor()` đọc nhiệt độ (°C) và độ ẩm (%) mỗi 2 s, kiểm tra `isnan()`, đếm lỗi liên tiếp, không đẩy dữ liệu cũ khi cảm biến hỏng.
- `connectWiFiBlocking()` kết nối và in IP ra Serial Monitor (115200 baud); `maintainWiFi()` trong `loop()` tự kết nối lại mỗi 5 s khi mất mạng (không chặn chương trình).

## Câu 3 – Lưu lên GitHub

### Thiết lập
1. Tạo repo **public** (vd `esp32-dht11-monitor`), upload toàn bộ thư mục này.
2. Tạo token: GitHub → Settings → Developer settings → **Fine-grained tokens** → Generate:
   - Repository access: **Only select repositories** → chọn repo này
   - Permissions: **Contents → Read and write**
   - Đặt thời hạn hết hạn ngắn (vd 30–90 ngày).
3. Copy `secrets.example.h` thành `secrets.h`, điền Wi-Fi, token, owner, repo.
4. Arduino IDE: cài board **esp32 (Espressif)**, thư viện **DHT sensor library** + **Adafruit Unified Sensor**; chọn *ESP32 Dev Module* → Upload.
5. Mở Serial Monitor 115200: thấy IP, `[DHT11] ...`, `[GitHub] Day thanh cong (HTTP 200)`; mở `data.json` trên GitHub thấy giá trị thay đổi.

ESP32 gửi `PUT /repos/{owner}/{repo}/contents/data.json` với JSON `{message, content(Base64), branch, sha}`. `sha` của file được lấy 1 lần rồi dùng lại từ phản hồi của lần PUT trước (gặp lỗi 409/422 thì tự lấy lại).

### Bảo mật Personal Access Token
- Token chỉ nằm trong `secrets.h`, file này nằm trong `.gitignore` → không bị commit; **xoá/ẩn token trước khi nộp bài**.
- Dùng *Fine-grained PAT* giới hạn **một repo** và quyền **Contents** duy nhất, có hạn dùng; nếu lộ thì Revoke ngay.
- Không đăng token lên diễn đàn, ảnh chụp màn hình, video. Nếu lỡ commit token, GitHub sẽ tự vô hiệu hoá, nhưng vẫn phải tạo token mới.
- Trong code, kết nối dùng `setInsecure()` cho đơn giản; sản phẩm thật nên nạp chứng chỉ gốc (root CA) của GitHub để chống tấn công man-in-the-middle.

### Vì sao phải giới hạn chu kỳ gửi
- GitHub API giới hạn tần suất (5000 yêu cầu/giờ cho token, và giới hạn phụ khi ghi quá dồn dập); gửi quá nhanh sẽ bị lỗi 403/429.
- Mỗi lần ghi tạo 1 commit → lịch sử repo phình to rất nhanh.
- DHT11 chỉ đo tối đa ~1 lần/giây và nhiệt độ/độ ẩm thay đổi chậm, gửi dày không thêm thông tin.
- Giảm tải mạng, điện năng ESP32, tránh lỗi timeout.
- Mặc định: đọc 2 s, gửi 10 s (`PUSH_INTERVAL_MS`).

## Câu 4 – Ứng dụng điện thoại (Android)

App là **web app (PWA)** trong thư mục `docs/`, đọc trực tiếp `data.json` qua GitHub API, tự làm mới mỗi 5 s, hiển thị nhiệt độ, độ ẩm, biểu đồ nhỏ, tuổi dữ liệu và trạng thái "Trực tiếp/Chậm/Mất dữ liệu".

### Triển khai
1. Repo → **Settings → Pages** → Source: *Deploy from a branch* → Branch `main`, folder **/docs** → Save.
2. Sau ~1 phút mở `https://<owner>.github.io/<repo>/` trên Chrome Android (app tự nhận owner/repo từ URL).
3. Menu ⋮ → **Cài đặt ứng dụng / Thêm vào màn hình chính** → app có icon riêng, chạy toàn màn hình như app thật.
4. (Khuyến nghị cho độ trễ thấp) bấm ⚙️, dán **token chỉ-đọc** (Fine-grained, chỉ repo này, *Contents: Read-only*).

### Muốn có file .apk?
Vào https://www.pwabuilder.com → dán URL GitHub Pages → *Package for stores* → Android → tải `.apk`/`.aab`.

### Về độ trễ "thời gian thực"
Độ trễ tổng ≈ chu kỳ gửi của ESP32 (10 s) + chu kỳ đọc của app (5 s) + thời gian GitHub xử lý commit (~1 s) ⇒ thường **dưới ~15 s**.
Không có token, GitHub có thể cache phản hồi API ~60 s và chỉ cho 60 yêu cầu/giờ; nên dùng token chỉ-đọc trong app. Muốn nhanh hơn: giảm `PUSH_INTERVAL_MS` (không nên dưới 5 s) và chu kỳ đọc trong app.
App hiển thị "Tuổi dữ liệu" (giây) để bạn thấy đúng độ trễ thật.

## Kiểm thử & minh chứng (Câu 4 – 1,0 điểm)
Quay video 30–60 s gồm: Serial Monitor (giá trị DHT11) → trang `data.json` trên GitHub (có commit mới) → màn hình điện thoại hiển thị cùng giá trị. Có thể hà hơi vào cảm biến để thấy độ ẩm tăng ở cả ba nơi.
