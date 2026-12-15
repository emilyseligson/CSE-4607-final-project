#include <Arduino.h>
#include <math.h>
#include <stdlib.h>

#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include <Wire.h>
#include <Preferences.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// =====================================================================
//  XIAO ESP32C3 sensor display + "Square Run" game
//
//  Button (one):
//    short press  -> switch screen (cycle eight screens)
//    hold 3 s     -> open the game
//
//  In the game:
//    press        -> start / jump / start over
//    hold 3 s     -> exit from any game screen
// =====================================================================

// ---------- WiFi (the sensor ESP32's access point) ----------
const char* ssid = "ESP32-Access-Point";
const char* password = "123456789";

// Sensor server endpoints
const char* serverNameTemp = "http://192.168.4.1/temperature";
const char* serverNameHumi = "http://192.168.4.1/humidity";
const char* serverNamePres = "http://192.168.4.1/pressure";
const char* serverNameCO2  = "http://192.168.4.1/eco2";
const char* serverNameTVOC = "http://192.168.4.1/tvoc";
const char* serverNameWeather = "http://192.168.4.1/weather";
const char* serverNameTime = "http://192.168.4.1/time";

// XIAO ESP32C3 I2C pins
#define SDA_PIN 6
#define SCL_PIN 7

// Button pin (GPIO -> button -> GND)
#define BTN_PIN 5

// OLED
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);


// =====================================================================
//  Button
// =====================================================================

const unsigned long DEBOUNCE_MS   = 30;
const unsigned long LONG_PRESS_MS = 3000;

enum ButtonEvent { BTN_NONE, BTN_SHORT, BTN_LONG };

struct Button {
  uint8_t pin;
  bool stableState;         // debounced state (LOW = pressed)
  bool lastReading;
  unsigned long lastChange;
  unsigned long pressStart;
  bool longFired;           // long press already reported for this press
  bool justPressed;         // true for one update, right when pressed
};

Button btn;

void initButton(Button &b, uint8_t pin) {
  b.pin = pin;
  pinMode(pin, INPUT_PULLUP);
  b.stableState = b.lastReading = digitalRead(pin);
  b.lastChange = millis();
  b.pressStart = millis();
  b.longFired = (b.stableState == LOW);  // ignore a button held at boot
  b.justPressed = false;
}

bool isHeld(const Button &b) {
  return b.stableState == LOW;
}

// Call often. Returns BTN_SHORT on release after a short press,
// or BTN_LONG once, as soon as the button has been held LONG_PRESS_MS.
ButtonEvent updateButton(Button &b) {
  unsigned long now = millis();
  bool reading = digitalRead(b.pin);
  b.justPressed = false;

  if (reading != b.lastReading) {
    b.lastReading = reading;
    b.lastChange = now;
  }

  if (now - b.lastChange >= DEBOUNCE_MS && reading != b.stableState) {
    b.stableState = reading;

    if (reading == LOW) {
      b.pressStart = now;
      b.longFired = false;
      b.justPressed = true;
    } else if (!b.longFired) {
      return BTN_SHORT;
    }
  }

  if (b.stableState == LOW && !b.longFired &&
      now - b.pressStart >= LONG_PRESS_MS) {
    b.longFired = true;
    return BTN_LONG;
  }

  return BTN_NONE;
}




// =====================================================================
//  Sensor screens
// =====================================================================

// Screens: Climate, Air quality, Outside weather, Today's forecast, Clock/date, Diagnostics
const int NUM_SCREENS = 6;
int currentScreen = 0;

// Readings, already formatted for the screen
String temperatureF = "--";
String humidity = "--";
String pressure = "--";
String eco2 = "--";
String tvoc = "--";
String dewPointF = "--";
String heatIndexF = "--";
unsigned long lastGoodFetch = 0;
bool hasGoodFetch = false;
int validReadings = 0;
String outsideTemp = "--", outsideFeels = "--", outsideCondition = "Unavailable";
String dailyHigh = "--", dailyLow = "--", rainChance = "--", windSpeed = "--";
unsigned long weatherLastFetch = 0;
bool onlineFetchStarted = false;
const unsigned long ONLINE_INTERVAL = 60000;
bool clockReady = false;
time_t clockEpoch = 0;
long clockOffset = 0;
unsigned long clockSyncMillis = 0;
unsigned long lastClockDraw = 0;

// Timing
unsigned long previousMillis = 0;
const unsigned long interval = 5000;
bool fetchNow = true;

// Default font is 6 px wide per character at size 1
int textWidth(const String &text, int size) {
  return text.length() * 6 * size;
}

void drawCentered(const String &text, int y, int size) {
  display.setTextSize(size);
  int x = (SCREEN_WIDTH - textWidth(text, size)) / 2;
  if (x < 0) x = 0;
  display.setCursor(x, y);
  display.print(text);
}

void drawPageDots() {
  int spacing = 8;
  int startX = (SCREEN_WIDTH - (NUM_SCREENS - 1) * spacing) / 2;

  for (int i = 0; i < NUM_SCREENS; i++) {
    int x = startX + i * spacing;
    if (i == currentScreen) display.fillCircle(x, 61, 2, SSD1306_WHITE);
    else                    display.drawCircle(x, 61, 2, SSD1306_WHITE);
  }
}

// One row: small label on the left, big value + small unit on the right
void drawRow(const String &label, const String &value,
             const String &unit, int y) {
  display.setTextSize(1);
  display.setCursor(0, y + 4);
  display.print(label);

  int unitW = textWidth(unit, 1);
  int valueW = textWidth(value, 2);

  display.setTextSize(2);
  display.setCursor(SCREEN_WIDTH - unitW - 2 - valueW, y);
  display.print(value);

  display.setTextSize(1);
  display.setCursor(SCREEN_WIDTH - unitW, y + 4);
  display.print(unit);
}

void drawBME280Screen() {
  // Yellow section: y = 0-15
  drawCentered("Climate", 0, 2);

  // Blue section: y = 16-63
  display.setTextSize(1);

  display.setCursor(0, 20);
  display.print("Temp:");
  display.setCursor(62, 20);
  display.print(temperatureF + " F");

  display.setCursor(0, 33);
  display.print("Humid:");
  display.setCursor(62, 33);
  display.print(humidity + " %");

  display.setCursor(0, 46);
  display.print("Press:");
  display.setCursor(62, 46);
  display.print(pressure + " hPa");
}

void drawAirQualityScreen() {
  // Yellow section
  drawCentered("Air Quality", 4, 1);

  // Blue section
  drawRow("eCO2", eco2, "ppm", 19);
  drawRow("TVOC", tvoc, "ppb", 39);
}

void drawDiagnosticsScreen() {
  drawCentered("Diagnostics", 4, 1);
  bool connected = WiFi.status() == WL_CONNECTED;
  unsigned long minutes = millis() / 60000UL;
  String uptime = String(minutes / 60) + "h " + String(minutes % 60) + "m";
  String age = hasGoodFetch ? String((millis() - lastGoodFetch) / 1000UL) + "s" : "--";
  display.setTextSize(1);
  display.setCursor(0, 17);
  display.print(connected ? String("WiFi: ") + String(WiFi.RSSI()) + " dBm" : String("WiFi: Offline"));
  display.setCursor(0, 25);
  display.print("Heap: " + String(ESP.getFreeHeap() / 1024UL) + " KB");
  display.setCursor(0, 33);
  display.print("Uptime: " + uptime);
  display.setCursor(0, 41);
  display.print("Data age: " + age);
  display.setCursor(0, 49);
  display.print("Readings: " + String(connected ? validReadings : 0) + "/5");
}

void drawOutsideScreen() {
  drawCentered("Outside Weather", 4, 1);
  drawCentered(outsideTemp == "--" ? "--" : outsideTemp + " F", 17, 2);
  drawCentered(outsideCondition.substring(0, 21), 35, 1);
  drawCentered("Feels: " + outsideFeels + " F", 46, 1);
}

void drawForecastScreen() {
  drawCentered("Today's Forecast", 4, 1);
  display.setTextSize(1);
  display.setCursor(0, 17); display.print("High: " + dailyHigh + " F");
  display.setCursor(0, 27); display.print("Low:  " + dailyLow + " F");
  display.setCursor(0, 37); display.print("Precip: " + rainChance + "%");
  display.setCursor(0, 47); display.print("Wind: " + windSpeed + " mph");
}

void drawClockScreen() {
  drawCentered("Clock / Date", 4, 1);
  if (!clockReady || millis() - clockSyncMillis > 86400000UL) {
    drawCentered("Waiting for time", 25, 1);
    drawCentered("Sensor internet", 43, 1);
    return;
  }
  time_t local = clockEpoch + clockOffset + (millis() - clockSyncMillis) / 1000UL;
  struct tm tmLocal;
  if (!gmtime_r(&local, &tmLocal)) return;
  char clockText[16], dayText[16], dateText[20];
  strftime(clockText, sizeof(clockText), "%I:%M %p", &tmLocal);
  strftime(dayText, sizeof(dayText), "%A", &tmLocal);
  strftime(dateText, sizeof(dateText), "%b %d, %Y", &tmLocal);
  drawCentered(clockText[0] == '0' ? clockText + 1 : clockText, 17, 2);
  drawCentered(dayText, 35, 1);
  drawCentered(dateText, 46, 1);
}

void drawScreen() {
  display.clearDisplay();
  switch (currentScreen) {
    case 0: drawBME280Screen(); break;
    case 1: drawAirQualityScreen(); break;
    case 2: drawOutsideScreen(); break;
    case 3: drawForecastScreen(); break;
    case 4: drawClockScreen(); break;
    case 5: drawDiagnosticsScreen(); break;
  }
  drawPageDots();
  display.display();
}

// Reject missing, malformed and nonfinite HTTP readings.
bool parseReading(const String &raw, float &value) {
  const char *start = raw.c_str();
  char *end;
  value = strtof(start, &end);
  return end != start && *end == '\0' && isfinite(value);
}

String formatNumber(const String &raw, int decimals) {
  float value;
  return parseReading(raw, value) ? String(value, decimals) : "--";
}

String celsiusToF(const String &raw) {
  float value;
  return parseReading(raw, value) ? String(value * 1.8f + 32.0f, 1) : "--";
}

void updateDerivedReadings(const String &rawTemp, const String &rawHumidity) {
  dewPointF = heatIndexF = "--";
  float t, rh;
  if (!parseReading(rawTemp, t) || !parseReading(rawHumidity, rh) ||
      rh < 0 || rh > 100 || t < -40 || t > 85) return;

  // Magnus approximation, temperature in Celsius, RH in percent.
  if (rh > 0) {
    float gamma = logf(rh / 100.0f) + 17.62f * t / (243.12f + t);
    float dewC = 243.12f * gamma / (17.62f - gamma);
    if (isfinite(dewC)) dewPointF = String(dewC * 1.8f + 32.0f, 1);
  }

  // NOAA/NWS heat index: simple estimate first, then Rothfusz
  // regression and humidity adjustments for hot conditions.
  float f = t * 1.8f + 32.0f;
  float hi = 0.5f * (f + 61.0f + (f - 68.0f) * 1.2f + rh * 0.094f);
  hi = (hi + f) / 2.0f;
  if (hi >= 80.0f) {
    hi = -42.379f + 2.04901523f*f + 10.14333127f*rh
       - 0.22475541f*f*rh - 0.00683783f*f*f - 0.05481717f*rh*rh
       + 0.00122874f*f*f*rh + 0.00085282f*f*rh*rh
       - 0.00000199f*f*f*rh*rh;
    if (rh < 13 && f >= 80 && f <= 112)
      hi -= ((13-rh)/4) * sqrtf((17-fabsf(f-95))/17);
    else if (rh > 85 && f >= 80 && f <= 87)
      hi += ((rh-85)/10) * ((87-f)/5);
  } else {
    // In cool conditions, show actual temperature, not a cold-weather index.
    hi = f;
  }
  if (isfinite(hi)) heatIndexF = String(hi, 1);
}


// =====================================================================
//  HTTP (sensor ESP32)
// =====================================================================

String httpGETRequest(const char* serverName) {
  WiFiClient client;
  HTTPClient http;

  http.begin(client, serverName);
  http.setConnectTimeout(1000);
  http.setTimeout(1000);

  int httpResponseCode = http.GET();
  String payload = "--";

  if (httpResponseCode == 200) {
    payload = http.getString();
    payload.trim();
    if (payload.length() == 0) payload = "--";
  } else {
    Serial.print("HTTP Error code: ");
    Serial.println(httpResponseCode);
  }

  http.end();
  return payload;
}

// JSON contract: /weather uses Fahrenheit, mph and percent.
// /time returns UTC Unix seconds and the current local UTC offset in seconds.
String weatherNumber(JsonVariantConst v) {
  if (!v.is<float>()) return "--";
  float n = v.as<float>();
  return isfinite(n) ? String(n, 0) : "--";
}

void fetchOnlineData() {
  JsonDocument weather;
  String raw = httpGETRequest(serverNameWeather);
  if (!deserializeJson(weather, raw) && weather["valid"].as<bool>()) {
    outsideTemp = weatherNumber(weather["temperature_f"]);
    outsideFeels = weatherNumber(weather["feels_like_f"]);
    outsideCondition = weather["condition"] | "Unknown";
    dailyHigh = weatherNumber(weather["high_f"]);
    dailyLow = weatherNumber(weather["low_f"]);
    rainChance = weatherNumber(weather["precip_probability"]);
    windSpeed = weatherNumber(weather["wind_mph"]);
  } else {
    outsideTemp = outsideFeels = dailyHigh = dailyLow = rainChance = windSpeed = "--";
    outsideCondition = "Unavailable";
  }
  JsonDocument timeDoc;
  raw = httpGETRequest(serverNameTime);
  if (!deserializeJson(timeDoc, raw) && timeDoc["valid"].as<bool>() &&
      timeDoc["epoch"].is<long>() && timeDoc["utc_offset_seconds"].is<long>()) {
    long epoch = timeDoc["epoch"].as<long>();
    long offset = timeDoc["utc_offset_seconds"].as<long>();
    if (epoch >= 1700000000L && offset >= -43200 && offset <= 50400) {
      clockEpoch = epoch;
      clockOffset = offset;
      clockSyncMillis = millis();
      clockReady = true;
    }
  }
}

void fetchReadings() {
  // BME280
  String rawTemp = httpGETRequest(serverNameTemp);
  String rawHumidity = httpGETRequest(serverNameHumi);
  temperatureF = celsiusToF(rawTemp);
  humidity = formatNumber(rawHumidity, 1);
  updateDerivedReadings(rawTemp, rawHumidity);
  pressure     = formatNumber(httpGETRequest(serverNamePres), 1);

  // CCS811
  eco2 = formatNumber(httpGETRequest(serverNameCO2), 0);
  tvoc = formatNumber(httpGETRequest(serverNameTVOC), 0);

  validReadings = (temperatureF != "--") + (humidity != "--") +
                  (pressure != "--") + (eco2 != "--") + (tvoc != "--");
  if (validReadings == 5) {
    lastGoodFetch = millis();
    hasGoodFetch = true;
  }
  Serial.println("Dew point: " + dewPointF + " F");
  Serial.println("Heat index: " + heatIndexF + " F");
  Serial.println("----------------------------");
  Serial.println("Temperature: " + temperatureF + " F");
  Serial.println("Humidity:    " + humidity + " %");
  Serial.println("Pressure:    " + pressure + " hPa");
  Serial.println("eCO2:        " + eco2 + " ppm");
  Serial.println("TVOC:        " + tvoc + " ppb");
}


// =====================================================================
//  Game: Square Run (Chrome-dino style, one button)
// =====================================================================

// ---------- Tuning ----------
const int   GROUND_Y      = 56;     // y of the ground line
const int   PLAYER_X      = 12;
const int   PLAYER_SIZE   = 12;

const float JUMP_VELOCITY = -4.2f;  // pixels per frame (up is negative)
const float GRAVITY       = 0.35f;

const float START_SPEED   = 2.0f;   // obstacle speed, pixels per frame
const float MAX_SPEED     = 5.0f;
const float SPEED_UP      = 0.0015f;

const unsigned long FRAME_MS = 33;  // ~30 fps

// ---------- State ----------
struct Obstacle {
  bool  active;
  float x;      // left edge
  int   w, h;
};

const int MAX_OBSTACLES = 4;

enum GameState { STATE_START, STATE_PLAYING, STATE_GAME_OVER };

GameState gameState;
float playerY;              // top edge of the player
float velocityY;
bool  onGround;
bool  jumpQueued;
float gameSpeed;
float distanceToNext;       // pixels until the next triangle spawns
unsigned long frameCount;
unsigned long score;
unsigned long highScore = 0;
unsigned long gameOverAt;
Obstacle obstacles[MAX_OBSTACLES];

// ---------- Drawing ----------

void drawPlayer(int x, int y) {
  display.drawRect(x, y, PLAYER_SIZE, PLAYER_SIZE, SSD1306_WHITE);
  display.fillRect(x + 3, y + 3, 2, 2, SSD1306_WHITE);   // left eye
  display.fillRect(x + 7, y + 3, 2, 2, SSD1306_WHITE);   // right eye
  display.drawPixel(x + 3, y + 7, SSD1306_WHITE);        // smile
  display.drawLine(x + 4, y + 8, x + 7, y + 8, SSD1306_WHITE);
  display.drawPixel(x + 8, y + 7, SSD1306_WHITE);
}

void drawObstacle(const Obstacle &o) {
  int x = (int)o.x;
  display.fillTriangle(x, GROUND_Y - 1, x + o.w - 1, GROUND_Y - 1,
                       x + o.w / 2, GROUND_Y - o.h, SSD1306_WHITE);
}

void drawStartScreen() {
  display.clearDisplay();

  // Yellow section
  drawCentered("SQUARE RUN", 0, 2);

  // Blue section
  drawPlayer(58, 23);
  display.drawLine(0, 38, 127, 38, SSD1306_WHITE);
  drawCentered("Press: start", 44, 1);
  drawCentered("Hold 3s: exit", 55, 1);
  display.display();
}

void drawGameOverScreen() {
  display.clearDisplay();

  // Yellow section
  drawCentered("GAME OVER", 0, 2);

  // Blue section
  drawCentered("Score: " + String(score), 22, 1);
  drawCentered("Best:  " + String(highScore), 32, 1);
  drawCentered("Press: start over", 45, 1);
  drawCentered("Hold 3s: exit", 55, 1);
  display.display();
}

void drawGameFrame() {
  display.clearDisplay();

  // Ground with scrolling marks
  display.drawLine(0, GROUND_Y, 127, GROUND_Y, SSD1306_WHITE);
  int offset = (int)(frameCount * gameSpeed) % 16;
  for (int x = -offset; x < 128; x += 16) {
    display.drawPixel(x + 4, GROUND_Y + 3, SSD1306_WHITE);
    display.drawLine(x + 10, GROUND_Y + 5, x + 12, GROUND_Y + 5, SSD1306_WHITE);
  }

  for (int i = 0; i < MAX_OBSTACLES; i++) {
    if (obstacles[i].active) drawObstacle(obstacles[i]);
  }

  drawPlayer(PLAYER_X, (int)playerY);

  char buf[12];
  snprintf(buf, sizeof(buf), "%05lu", score);
  display.setTextSize(1);
  display.setCursor(128 - 30, 0);
  display.print(buf);

  display.display();
}

// ---------- Logic ----------

// Does the player's square touch this triangle? Checks the triangle's
// height at the overlapping point closest to its tip, so slopes count.
bool hitsObstacle(const Obstacle &o) {
  int px1 = PLAYER_X;
  int px2 = PLAYER_X + PLAYER_SIZE - 1;
  int py2 = (int)playerY + PLAYER_SIZE - 1;   // player's bottom edge

  int ox1 = (int)o.x;
  int ox2 = ox1 + o.w - 1;

  int left  = max(px1, ox1);
  int right = min(px2, ox2);
  if (left > right) return false;

  float cx = ox1 + (o.w - 1) / 2.0f;
  float nearest = constrain(cx, (float)left, (float)right);
  float frac = 1.0f - fabsf(nearest - cx) / ((o.w - 1) / 2.0f);
  int heightThere = (int)(o.h * frac);

  return py2 >= GROUND_Y - heightThere;
}

void spawnObstacle() {
  for (int i = 0; i < MAX_OBSTACLES; i++) {
    if (!obstacles[i].active) {
      obstacles[i].active = true;
      obstacles[i].x = 128;
      obstacles[i].w = random(6, 12);
      obstacles[i].h = random(8, 15);
      return;
    }
  }
}

void resetGame() {
  playerY = GROUND_Y - PLAYER_SIZE;
  velocityY = 0;
  onGround = true;
  jumpQueued = false;
  gameSpeed = START_SPEED;
  distanceToNext = 60;
  frameCount = 0;
  score = 0;
  for (int i = 0; i < MAX_OBSTACLES; i++) obstacles[i].active = false;
}

void endGame() {
  gameState = STATE_GAME_OVER;
  gameOverAt = millis();

  if (score > highScore) {
    highScore = score;
    Preferences prefs;                 // save best score to flash
    prefs.begin("squarerun", false);
    prefs.putULong("high", highScore);
    prefs.end();
  }
}

void updateGame() {
  // Jump
  if (jumpQueued && onGround) {
    velocityY = JUMP_VELOCITY;
    onGround = false;
  }
  jumpQueued = false;

  // Gravity
  if (!onGround) {
    velocityY += GRAVITY;
    playerY += velocityY;
    if (playerY >= GROUND_Y - PLAYER_SIZE) {
      playerY = GROUND_Y - PLAYER_SIZE;
      velocityY = 0;
      onGround = true;
    }
  }

  // Move triangles, check for hits
  for (int i = 0; i < MAX_OBSTACLES; i++) {
    Obstacle &o = obstacles[i];
    if (!o.active) continue;

    o.x -= gameSpeed;
    if (o.x + o.w < 0) {
      o.active = false;
      continue;
    }

    if (hitsObstacle(o)) {
      endGame();
      return;
    }
  }

  // Spawn; gaps grow with speed so jumps stay possible
  distanceToNext -= gameSpeed;
  if (distanceToNext <= 0) {
    spawnObstacle();
    distanceToNext = random(45, 95) + gameSpeed * 12;
  }

  frameCount++;
  gameSpeed = min(MAX_SPEED, gameSpeed + SPEED_UP);
  score = frameCount / 3;
}

// Runs until the player exits, then returns to the sensor screens
void runGame() {
  Preferences prefs;
  prefs.begin("squarerun", true);
  highScore = prefs.getULong("high", 0);
  prefs.end();

  randomSeed(micros());
  resetGame();
  gameState = STATE_START;

  drawStartScreen();

  unsigned long lastFrame = millis();

  while (true) {
    ButtonEvent event = updateButton(btn);

    // The debouncer keeps longFired set until a new press.
    if (event == BTN_LONG) break;

    if (gameState == STATE_START) {
      if (event == BTN_SHORT) {
        resetGame();
        gameState = STATE_PLAYING;
      }
    }
    else if (gameState == STATE_GAME_OVER) {
      // Ignore presses right at the crash so a jump doesn't restart
      if (event == BTN_SHORT && millis() - gameOverAt > 500) {
        resetGame();
        gameState = STATE_PLAYING;
      }
    }
    else {
      // Button is checked every ~1 ms but the game moves every 33 ms,
      // so remember a press until the next frame uses it
      if (btn.justPressed) jumpQueued = true;
    }

    if (gameState == STATE_PLAYING && millis() - lastFrame >= FRAME_MS) {
      lastFrame = millis();
      updateGame();
      drawGameFrame();

      if (gameState == STATE_GAME_OVER) {
        drawGameOverScreen();
      }
    }

    delay(1);  // lets WiFi run in the background
  }

}


// =====================================================================
//  setup / loop
// =====================================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  initButton(btn, BTN_PIN);

  Wire.begin(SDA_PIN, SCL_PIN);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 allocation failed");
    while (1) delay(1000);
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.display();

  WiFi.begin(ssid, password);
  Serial.println("Connecting to WiFi");

  WiFi.setAutoReconnect(true);
  unsigned long connectStart = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - connectStart < 5000) {
    delay(100);
  }

  Serial.println();
  Serial.print("Connected! IP Address: ");
  Serial.println(WiFi.localIP());

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println(WiFi.status() == WL_CONNECTED ? "WiFi Connected!" : "WiFi Offline");
  display.display();
}

void loop() {
  ButtonEvent event = updateButton(btn);

  if (event == BTN_SHORT) {
    currentScreen = (currentScreen + 1) % NUM_SCREENS;
    drawScreen();
  } else if (event == BTN_LONG) {
    runGame();
    fetchNow = true;
    drawScreen();
  }

  unsigned long currentMillis = millis();

  if (fetchNow || currentMillis - previousMillis >= interval) {
    previousMillis = currentMillis;
    fetchNow = false;

    if (WiFi.status() == WL_CONNECTED) {
      fetchReadings();
      if (!onlineFetchStarted || millis() - weatherLastFetch >= ONLINE_INTERVAL) {
        onlineFetchStarted = true;
        weatherLastFetch = millis();
        fetchOnlineData();
      }
      drawScreen();
    } else {
      Serial.println("WiFi Disconnected");
      temperatureF = humidity = pressure = eco2 = tvoc = "--";
      dewPointF = heatIndexF = "--";
      validReadings = 0;
      onlineFetchStarted = false;
      outsideTemp = outsideFeels = dailyHigh = dailyLow = rainChance = windSpeed = "--";
      outsideCondition = "WiFi offline";
        drawScreen();
    }
  }
  if (currentScreen == 4 && millis() - lastClockDraw >= 1000) {
    lastClockDraw = millis();
    drawScreen();
  }

}