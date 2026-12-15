#include <Arduino.h>
#include <WiFi.h>
#include <ESPAsyncWebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <Adafruit_CCS811.h>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// Existing display network -- keep these unchanged.
const char* ssid = "ESP32-Access-Point";
const char* password = "123456789";
// Fill these in locally. Use a 2.4 GHz network.
const char* homeSSID = "wustl-2.0";
const char* homePassword = nullptr;
const char* TIME_ZONE = "CST6CDT,M3.2.0,M11.1.0";
const char* WEATHER_URL = "https://api.open-meteo.com/v1/forecast?latitude=38.6270&longitude=-90.1994&current=temperature_2m,apparent_temperature,weather_code,wind_speed_10m&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max&temperature_unit=fahrenheit&wind_speed_unit=mph&timezone=America%2FChicago&forecast_days=1";
const unsigned long WEATHER_INTERVAL = 15UL * 60 * 1000;
const unsigned long RETRY_INTERVAL = 120000;
const unsigned long WIFI_RETRY_INTERVAL = 60000;
const unsigned long WEATHER_MAX_AGE = 45UL * 60 * 1000;

// Trusted roots for HTTPS. Update if the API changes certificate authority.
static const char ROOT_CA[] = R"PEM(
-----BEGIN CERTIFICATE-----
MIIFazCCA1OgAwIBAgIRAIIQz7DSQONZRGPgu2OCiwAwDQYJKoZIhvcNAQELBQAw
TzELMAkGA1UEBhMCVVMxKTAnBgNVBAoTIEludGVybmV0IFNlY3VyaXR5IFJlc2Vh
cmNoIEdyb3VwMRUwEwYDVQQDEwxJU1JHIFJvb3QgWDEwHhcNMTUwNjA0MTEwNDM4
WhcNMzUwNjA0MTEwNDM4WjBPMQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJu
ZXQgU2VjdXJpdHkgUmVzZWFyY2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBY
MTCCAiIwDQYJKoZIhvcNAQEBBQADggIPADCCAgoCggIBAK3oJHP0FDfzm54rVygc
h77ct984kIxuPOZXoHj3dcKi/vVqbvYATyjb3miGbESTtrFj/RQSa78f0uoxmyF+
0TM8ukj13Xnfs7j/EvEhmkvBioZxaUpmZmyPfjxwv60pIgbz5MDmgK7iS4+3mX6U
A5/TR5d8mUgjU+g4rk8Kb4Mu0UlXjIB0ttov0DiNewNwIRt18jA8+o+u3dpjq+sW
T8KOEUt+zwvo/7V3LvSye0rgTBIlDHCNAymg4VMk7BPZ7hm/ELNKjD+Jo2FR3qyH
B5T0Y3HsLuJvW5iB4YlcNHlsdu87kGJ55tukmi8mxdAQ4Q7e2RCOFvu396j3x+UC
B5iPNgiV5+I3lg02dZ77DnKxHZu8A/lJBdiB3QW0KtZB6awBdpUKD9jf1b0SHzUv
KBds0pjBqAlkd25HN7rOrFleaJ1/ctaJxQZBKT5ZPt0m9STJEadao0xAH0ahmbWn
OlFuhjuefXKnEgV4We0+UXgVCwOPjdAvBbI+e0ocS3MFEvzG6uBQE3xDk3SzynTn
jh8BCNAw1FtxNrQHusEwMFxIt4I7mKZ9YIqioymCzLq9gwQbooMDQaHWBfEbwrbw
qHyGO0aoSCqI3Haadr8faqU9GY/rOPNk3sgrDQoo//fb4hVC1CLQJ13hef4Y53CI
rU7m2Ys6xt0nUW7/vGT1M0NPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNV
HRMBAf8EBTADAQH/MB0GA1UdDgQWBBR5tFnme7bl5AFzgAiIyBpY9umbbjANBgkq
hkiG9w0BAQsFAAOCAgEAVR9YqbyyqFDQDLHYGmkgJykIrGF1XIpu+ILlaS/V9lZL
ubhzEFnTIZd+50xx+7LSYK05qAvqFyFWhfFQDlnrzuBZ6brJFe+GnY+EgPbk6ZGQ
3BebYhtF8GaV0nxvwuo77x/Py9auJ/GpsMiu/X1+mvoiBOv/2X/qkSsisRcOj/KK
NFtY2PwByVS5uCbMiogziUwthDyC3+6WVwW6LLv3xLfHTjuCvjHIInNzktHCgKQ5
ORAzI4JMPJ+GslWYHb4phowim57iaztXOoJwTdwJx4nLCgdNbOhdjsnvzqvHu7Ur
TkXWStAmzOVyyghqpZXjFaH3pO3JLF+l+/+sKAIuvtd7u+Nxe5AW0wdeRlN8NwdC
jNPElpzVmbUq4JUagEiuTDkHzsxHpFKVK7q4+63SM1N95R1NbdWhscdCb+ZAJzVc
oyi3B43njTOQ5yOf+1CceWxG1bQVs5ZufpsMljq4Ui0/1lvh+wjChP4kqKOJ2qxq
4RgqsahDYVvTH9w7jXbyLeiNdd8XM2w9U/t7y0Ff/9yi0GE44Za4rF2LN9d11TPA
mRGunUHBcnWEvgJBQl9nJEiU0Zsnvgc/ubhPgXRR4Xq37Z0j4r7g1SgEEzwxA57d
emyPxgcYxn/eR44/KJ4EBs+lVDR3veyJm+kXQ99b21/+jh5Xos1AnX5iItreGCc=
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
)PEM";

#define SDA_PIN 6
#define SCL_PIN 7
#define BME_ADDRESS 0x77
#define CCS_ADDRESS 0x5A
Adafruit_BME280 bme;
Adafruit_CCS811 ccs;
AsyncWebServer server(80);
bool bmeInitialized = false, ccsInitialized = false;
float temperature = NAN, humidity = NAN, pressure = NAN;
uint16_t eco2 = 0, tvoc = 0;
bool airQualityReady = false;
portMUX_TYPE sensorMux = portMUX_INITIALIZER_UNLOCKED;
unsigned long previousMillis = 0;
const unsigned long interval = 1000;

struct WeatherData {
  bool valid;
  float temp, feels, high, low, rain, wind;
  int code;
  unsigned long updated;
};
WeatherData weather = {};
portMUX_TYPE weatherMux = portMUX_INITIALIZER_UNLOCKED;

String readClimate(int index) {
  portENTER_CRITICAL(&sensorMux);
  float value = index == 0 ? temperature : index == 1 ? humidity : pressure;
  portEXIT_CRITICAL(&sensorMux);
  return isfinite(value) ? String(value) : "--";
}
String readAir(bool co2) {
  portENTER_CRITICAL(&sensorMux);
  uint16_t value = co2 ? eco2 : tvoc;
  bool ready = airQualityReady;
  portEXIT_CRITICAL(&sensorMux);
  return ready ? String(value) : "--";
}
void updateSensors() {
  float t = NAN, h = NAN, p = NAN;
  if (bmeInitialized) {
    t = bme.readTemperature();
    h = bme.readHumidity();
    p = bme.readPressure() / 100.0F;
  }
  portENTER_CRITICAL(&sensorMux);
  temperature = t; humidity = h; pressure = p;
  portEXIT_CRITICAL(&sensorMux);
  if (ccsInitialized) {
    if (isfinite(t) && isfinite(h)) ccs.setEnvironmentalData(h, t);
    if (ccs.available()) {
      bool ok = !ccs.readData();
      uint16_t c = ok ? ccs.geteCO2() : 0;
      uint16_t v = ok ? ccs.getTVOC() : 0;
      portENTER_CRITICAL(&sensorMux);
      eco2 = c; tvoc = v; airQualityReady = ok;
      portEXIT_CRITICAL(&sensorMux);
      if (!ok) Serial.println("CCS811 reading error!");
    }
  }
  Serial.println("----------------------------");
  Serial.println("Temperature: " + readClimate(0) + " C");
  Serial.println("Humidity: " + readClimate(1) + " %");
  Serial.println("Pressure: " + readClimate(2) + " hPa");
  Serial.println("eCO2: " + readAir(true) + " ppm");
  Serial.println("TVOC: " + readAir(false) + " ppb");
}
const char* conditionName(int code) {
  switch (code) {
    case 0: return "Clear";
    case 1: return "Mostly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45: case 48: return "Fog";
    case 51: case 53: case 55: return "Drizzle";
    case 56: case 57: return "Freezing drizzle";
    case 61: case 63: case 65: return "Rain";
    case 66: case 67: return "Freezing rain";
    case 71: case 73: case 75: case 77: return "Snow";
    case 80: case 81: case 82: return "Rain showers";
    case 85: case 86: return "Snow showers";
    case 95: case 96: case 99: return "Thunderstorms";
    default: return "Unknown";
  }
}
bool clockReady() { return time(nullptr) >= 1700000000; }

bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED || !clockReady()) return false;
  WiFiClientSecure client;
  client.setInsecure(); // Diagnostic only: restore verified TLS for production.
  client.setHandshakeTimeout(10);
  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(5000);
  if (!http.begin(client, WEATHER_URL)) return false;
  Serial.printf("[Weather] Looking for online weather; heap=%u\n", ESP.getFreeHeap());
  int status = http.GET();
  Serial.printf("[Weather] HTTP status=%d\n", status);
  if (status != 200) {
    Serial.printf("Weather HTTP error: %d (%s)\n", status, HTTPClient::errorToString(status).c_str());
    http.end(); return false;
  }
  JsonDocument doc;
  String payload = http.getString();
  Serial.println(payload);
  DeserializationError error = deserializeJson(doc, payload);
  http.end();
  if (error) { Serial.println(error.c_str()); return false; }
  WeatherData next = {};
  next.temp = doc["current"]["temperature_2m"] | NAN;
  next.feels = doc["current"]["apparent_temperature"] | NAN;
  next.wind = doc["current"]["wind_speed_10m"] | NAN;
  next.code = doc["current"]["weather_code"] | -1;
  next.high = doc["daily"]["temperature_2m_max"][0] | NAN;
  next.low = doc["daily"]["temperature_2m_min"][0] | NAN;
  next.rain = doc["daily"]["precipitation_probability_max"][0] | NAN;
  if (!isfinite(next.temp) || !isfinite(next.feels) || !isfinite(next.wind) ||
      !isfinite(next.high) || !isfinite(next.low) || !isfinite(next.rain) || next.code < 0) { Serial.println("[Weather] Invalid fields"); return false; }
  next.valid = true;
  next.updated = millis();
  portENTER_CRITICAL(&weatherMux);
  weather = next;
  portEXIT_CRITICAL(&weatherMux);
  Serial.println("Online weather updated!");
  return true;
}

void internetTask(void*) {
  bool wasConnected = false, attempted = false, lastSuccess = false;
  unsigned long lastAttempt = 0, lastReconnect = millis();
  for (;;) {
    bool connected = WiFi.status() == WL_CONNECTED;
    unsigned long now = millis();
    if (connected && !wasConnected) {
      Serial.print("Home WiFi IP: "); Serial.println(WiFi.localIP());
      Serial.println("[Time] Starting NTP");
      configTzTime(TIME_ZONE, "pool.ntp.org", "time.nist.gov");
      attempted = false;
    }
    if (!connected && now - lastReconnect >= WIFI_RETRY_INTERVAL) {
      lastReconnect = now;
      Serial.println("[WiFi] Retrying guest connection");
      WiFi.reconnect();
    }
    if (connected && clockReady() && (!attempted || now - lastAttempt >= (lastSuccess ? WEATHER_INTERVAL : RETRY_INTERVAL))) {
      attempted = true;
      lastSuccess = fetchWeather();
      lastAttempt = millis();
      Serial.printf("[Weather] %s; heap=%u\n", lastSuccess ? "Next update in 15 min" : "Retry in 120 s", ESP.getFreeHeap());
    }
    wasConnected = connected;
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}

// Snapshot all readings together; null means the sensor is unavailable.
String sensorsJson() {
  float t, h, p;
  uint16_t c, v;
  bool ready;
  portENTER_CRITICAL(&sensorMux);
  t = temperature; h = humidity; p = pressure;
  c = eco2; v = tvoc; ready = airQualityReady;
  portEXIT_CRITICAL(&sensorMux);
  JsonDocument doc;
  doc["temperature"] = nullptr;
  doc["humidity"] = nullptr;
  doc["pressure"] = nullptr;
  doc["eco2"] = nullptr;
  doc["tvoc"] = nullptr;
  if (isfinite(t)) doc["temperature"] = t;
  if (isfinite(h)) doc["humidity"] = h;
  if (isfinite(p)) doc["pressure"] = p;
  if (ready) { doc["eco2"] = c; doc["tvoc"] = v; }
  String output;
  serializeJson(doc, output);
  return output;
}

void printNetworkStatus() {
  Serial.printf("[Network] AP clients=%u channel=%d STA status=%d heap=%u minHeap=%u\n",
    WiFi.softAPgetStationNum(), WiFi.channel(), WiFi.status(), ESP.getFreeHeap(), ESP.getMinFreeHeap());
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("[Network] Guest RSSI=%d dBm\n", WiFi.RSSI());
    IPAddress ip = WiFi.localIP(), mask = WiFi.subnetMask(), ap = WiFi.softAPIP();
    if ((uint32_t(ip) & uint32_t(mask)) == (uint32_t(ap) & uint32_t(mask)))
      Serial.println("[Network] WARNING: guest and AP subnets overlap");
  }
}

String weatherJson() {
  WeatherData copy;
  portENTER_CRITICAL(&weatherMux);
  copy = weather;
  portEXIT_CRITICAL(&weatherMux);
  JsonDocument doc;
  bool valid = copy.valid && millis() - copy.updated <= WEATHER_MAX_AGE;
  doc["valid"] = valid;
  if (valid) {
    doc["temperature_f"] = copy.temp;
    doc["feels_like_f"] = copy.feels;
    doc["condition"] = conditionName(copy.code);
    doc["high_f"] = copy.high;
    doc["low_f"] = copy.low;
    doc["precip_probability"] = copy.rain;
    doc["wind_mph"] = copy.wind;
  }
  String output; serializeJson(doc, output); return output;
}
String timeJson() {
  JsonDocument doc;
  time_t now = time(nullptr);
  struct tm local = {};
  bool valid = now >= 1700000000 && localtime_r(&now, &local) != nullptr;
  doc["valid"] = valid;
  if (valid) {
    doc["epoch"] = static_cast<int64_t>(now);
    // Central Time: UTC-5 during daylight saving, UTC-6 otherwise.
    doc["utc_offset_seconds"] = local.tm_isdst > 0 ? -18000 : -21600;
  }
  String output; serializeJson(doc, output); return output;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Wire.begin(SDA_PIN, SCL_PIN);
  Wire.setClock(100000);
  bmeInitialized = bme.begin(BME_ADDRESS, &Wire);
  Serial.println(bmeInitialized ? "BME280 initialized!" : "Could not find BME280!");
  ccsInitialized = ccs.begin(CCS_ADDRESS, &Wire);
  if (ccsInitialized) ccs.setDriveMode(CCS811_DRIVE_MODE_1SEC);
  Serial.println(ccsInitialized ? "CCS811 initialized!" : "Could not find CCS811!");
  updateSensors();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(false);
  if (!homePassword || !*homePassword) WiFi.setMinSecurity(WIFI_AUTH_OPEN);
  Serial.printf("[WiFi] Connecting to %s\n", homeSSID);
  WiFi.begin(homeSSID, homePassword);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000UL) delay(100);
  int channel = WiFi.status() == WL_CONNECTED ? WiFi.channel() : 1;
  Serial.printf("[WiFi] Initial status=%d; AP channel=%d\n", WiFi.status(), channel);
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(false);
  if (!WiFi.softAPConfig(IPAddress(192,168,4,1), IPAddress(192,168,4,1), IPAddress(255,255,255,0)))
    Serial.println("[WiFi] AP configuration failed!");
  if (!WiFi.softAP(ssid, password, channel)) Serial.println("AP startup failed!");
  Serial.print("AP IP address: "); Serial.println(WiFi.softAPIP());
  server.on("/sensors", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"application/json",sensorsJson()); });
  server.on("/temperature", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"text/plain",readClimate(0)); });
  server.on("/humidity", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"text/plain",readClimate(1)); });
  server.on("/pressure", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"text/plain",readClimate(2)); });
  server.on("/eco2", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"text/plain",readAir(true)); });
  server.on("/tvoc", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"text/plain",readAir(false)); });
  server.on("/weather", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"application/json",weatherJson()); });
  server.on("/time", HTTP_GET, [](AsyncWebServerRequest* r){ r->send(200,"application/json",timeJson()); });
  server.begin();
  Serial.println("Web server started!");
  if (xTaskCreate(internetTask, "Internet", 12288, nullptr, 1, nullptr) != pdPASS)
    Serial.println("Could not start internet task!");
}
void loop() {
  unsigned long now = millis();
  if (now - previousMillis >= interval) {
    previousMillis = now;
    updateSensors();
  }
  static unsigned long lastDiag = 0;
  if (now - lastDiag >= 5000UL) { lastDiag = now; printNetworkStatus(); }
  delay(10);
}
