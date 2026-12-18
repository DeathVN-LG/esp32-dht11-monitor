/*
 * ===================================================================
 *  GIAM SAT NHIET DO / DO AM - ESP32 + DHT11 -> GitHub (data.json)
 * ===================================================================
 *  - Doc DHT11 (GPIO4) moi READ_INTERVAL_MS, kiem tra loi (NaN).
 *  - Ket noi Wi-Fi, in IP ra Serial, tu dong ket noi lai khi mat mang.
 *  - Dong bo gio qua NTP (UTC+7) de gan timestamp cho du lieu.
 *  - Day du lieu len GitHub bang REST API (PUT /contents) voi noi dung
 *    ma hoa Base64, cap nhat file data.json moi PUSH_INTERVAL_MS.
 *
 *  Thu vien can cai (Library Manager):
 *    1. "DHT sensor library"   (Adafruit)
 *    2. "Adafruit Unified Sensor" (Adafruit)
 *  Board: "ESP32 Dev Module" (esp32 by Espressif, 2.x hoac 3.x)
 *
 *  BAO MAT: WiFi + Token nam trong file secrets.h (da .gitignore).
 *  Copy secrets.example.h -> secrets.h roi dien thong tin that.
 *  XOA/AN token truoc khi nop bai!
 * ===================================================================
 */

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <DHT.h>
#include <time.h>
#include "mbedtls/base64.h"
#include "secrets.h"   // WIFI_SSID, WIFI_PASS, GH_TOKEN, GH_OWNER, GH_REPO, GH_BRANCH, GH_PATH

// ---------------------------- Cau hinh ------------------------------
#define DHT_PIN   4          // GPIO4 <- chan DATA cua DHT11
#define DHT_TYPE  DHT11

const unsigned long READ_INTERVAL_MS = 2000;    // DHT11 doc toi da ~1 Hz -> 2 s la an toan
const unsigned long PUSH_INTERVAL_MS = 10000;   // chu ky day len GitHub (>= 5000 khuyen nghi)
const unsigned long WIFI_RETRY_MS    = 5000;    // thu noi lai Wi-Fi moi 5 s
const long          GMT_OFFSET_SEC   = 7 * 3600; // Viet Nam UTC+7
const char*         DEVICE_NAME      = "ESP32-DHT11";

// ---------------------------- Bien toan cuc -------------------------
DHT dht(DHT_PIN, DHT_TYPE);

float lastTemp = NAN, lastHum = NAN;
bool  haveReading = false;
uint8_t failCount = 0;

String fileSha = "";                 // SHA cua data.json hien tai tren GitHub (de cap nhat)
unsigned long tRead = 0, tPush = 0, tWifi = 0;

// ---------------------------- Wi-Fi ---------------------------------
void connectWiFiBlocking(uint32_t timeoutMs) {
  Serial.printf("[WiFi] Dang ket noi toi \"%s\" ", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < timeoutMs) {
    delay(500);
    Serial.print('.');
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("[WiFi] Da ket noi. IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("[WiFi] Chua ket noi duoc, se thu lai trong loop().");
  }
}

// Goi trong loop(): khong chan chuong trinh, tu noi lai khi mat mang
void maintainWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - tWifi < WIFI_RETRY_MS) return;
  tWifi = millis();
  Serial.println("[WiFi] Mat ket noi -> thu ket noi lai...");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

// ---------------------------- Thoi gian -----------------------------
bool timeValid() { return time(nullptr) > 1700000000; }  // da dong bo NTP

void syncTime() {
  configTime(GMT_OFFSET_SEC, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  Serial.print("[NTP] Dong bo gio ");
  uint32_t start = millis();
  while (!timeValid() && millis() - start < 15000) {
    delay(500);
    Serial.print('.');
  }
  Serial.println(timeValid() ? " OK" : " that bai (se thu lai sau)");
}

String isoTime() {
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S+07:00", &t);
  return String(buf);
}

// ---------------------------- DHT11 ---------------------------------
void readSensor() {
  float h = dht.readHumidity();
  float t = dht.readTemperature();   // do C
  if (isnan(h) || isnan(t)) {
    failCount++;
    Serial.printf("[DHT11] Loi doc cam bien (lan %u) - kiem tra day DATA/nguon\n", failCount);
    if (failCount >= 5) haveReading = false;   // qua nhieu loi -> khong day du lieu cu
    return;
  }
  failCount = 0;
  lastTemp = t;
  lastHum = h;
  haveReading = true;
  Serial.printf("[DHT11] Nhiet do: %.1f C | Do am: %.0f %%\n", t, h);
}

// ---------------------------- GitHub API ----------------------------
String apiUrl() {
  return String("https://api.github.com/repos/") + GH_OWNER + "/" + GH_REPO + "/contents/" + GH_PATH;
}

void addHeaders(HTTPClient& http) {
  http.addHeader("Authorization", String("Bearer ") + GH_TOKEN);
  http.addHeader("Accept", "application/vnd.github+json");
  http.addHeader("X-GitHub-Api-Version", "2022-11-28");
  http.addHeader("User-Agent", "esp32-dht11");
}

// Lay "sha" dau tien trong chuoi JSON tra ve (chinh la sha cua file)
String extractSha(const String& body) {
  int i = body.indexOf("\"sha\":\"");
  if (i < 0) return "";
  i += 7;
  int j = body.indexOf('"', i);
  if (j < 0) return "";
  return body.substring(i, j);
}

// Lay SHA hien tai cua data.json (404 = file chua ton tai -> se duoc tao moi)
bool fetchSha() {
  WiFiClientSecure client;
  client.setInsecure();   // don gian hoa cho bai thuc hanh (xem README muc bao mat)
  HTTPClient http;
  http.setTimeout(10000);
  String url = apiUrl() + "?ref=" + GH_BRANCH;
  if (!http.begin(client, url)) return false;
  addHeaders(http);
  int code = http.GET();
  if (code == 200) {
    fileSha = extractSha(http.getString());
    Serial.println("[GitHub] SHA hien tai: " + fileSha);
  } else if (code == 404) {
    fileSha = "";
    Serial.println("[GitHub] data.json chua co -> se tao moi");
  } else {
    Serial.printf("[GitHub] GET sha loi, HTTP %d\n", code);
    http.end();
    return false;
  }
  http.end();
  return true;
}

// Day du lieu len GitHub. Tra ve true neu thanh cong.
bool pushToGitHub(float temp, float hum) {
  if (fileSha.length() == 0 && !fetchSha()) return false;

  String ts = isoTime();
  String json = "{\"device\":\"" + String(DEVICE_NAME) + "\","
                "\"time\":\"" + ts + "\","
                "\"epoch\":" + String((unsigned long)time(nullptr)) + ","
                "\"temperature\":" + String(temp, 1) + ","
                "\"humidity\":" + String(hum, 0) + "}\n";

  // Ma hoa Base64 (GitHub yeu cau noi dung file o dang Base64)
  size_t b64Len = 0;
  size_t cap = ((json.length() + 2) / 3) * 4 + 4;
  unsigned char* b64 = (unsigned char*)malloc(cap);
  if (!b64) { Serial.println("[GitHub] Het bo nho"); return false; }
  mbedtls_base64_encode(b64, cap, &b64Len, (const unsigned char*)json.c_str(), json.length());
  String content = String((char*)b64).substring(0, b64Len);
  free(b64);

  String body = "{\"message\":\"data " + ts + "\","
                "\"content\":\"" + content + "\","
                "\"branch\":\"" + String(GH_BRANCH) + "\"";
  if (fileSha.length() > 0) body += ",\"sha\":\"" + fileSha + "\"";
  body += "}";

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, apiUrl())) return false;
  addHeaders(http);
  http.addHeader("Content-Type", "application/json");

  int code = http.PUT(body);
  bool ok = false;
  if (code == 200 || code == 201) {
    String resp = http.getString();
    fileSha = extractSha(resp);          // sha moi cua file cho lan cap nhat ke tiep
    Serial.printf("[GitHub] Day thanh cong (HTTP %d): %s\n", code, json.c_str());
    ok = true;
  } else {
    Serial.printf("[GitHub] Day that bai, HTTP %d\n", code);
    if (code == 409 || code == 422) fileSha = "";   // sha cu -> lay lai o lan sau
    if (code == 401 || code == 403) Serial.println("  -> Kiem tra token / quyen Contents: Read & Write / rate limit");
    if (code > 0) Serial.println(http.getString());
  }
  http.end();
  return ok;
}

// ---------------------------- setup / loop --------------------------
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n=== ESP32 + DHT11 -> GitHub ===");
  dht.begin();
  connectWiFiBlocking(20000);
  if (WiFi.status() == WL_CONNECTED) syncTime();
  tRead = millis() - READ_INTERVAL_MS;   // doc ngay lan dau
  tPush = millis() - PUSH_INTERVAL_MS;   // day ngay lan dau
}

void loop() {
  maintainWiFi();

  unsigned long now = millis();

  if (now - tRead >= READ_INTERVAL_MS) {
    tRead = now;
    readSensor();
  }

  if (now - tPush >= PUSH_INTERVAL_MS) {
    if (WiFi.status() == WL_CONNECTED) {
      if (!timeValid()) syncTime();
      if (haveReading && timeValid()) {
        tPush = millis();
        pushToGitHub(lastTemp, lastHum);
      } else if (!haveReading) {
        tPush = millis();
        Serial.println("[GitHub] Bo qua: chua co du lieu cam bien hop le");
      }
    }
    // mat mang: giu nguyen tPush de day ngay khi co mang lai
  }
}
