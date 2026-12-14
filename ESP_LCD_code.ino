
#include <Arduino.h>

#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

//#include "game.h"

// WiFi credentials
const char* ssid = "ESP32-Access-Point";
const char* password = "123456789";

// Sensor server endpoints
const char* serverNameTemp = "http://192.168.4.1/temperature";
const char* serverNameHumi = "http://192.168.4.1/humidity";
const char* serverNamePres = "http://192.168.4.1/pressure";
const char* serverNameCO2  = "http://192.168.4.1/eco2";
const char* serverNameTVOC = "http://192.168.4.1/tvoc";

// XIAO ESP32C3 I2C pins
#define SDA_PIN 6
#define SCL_PIN 7

// Button pins
#define BTN_UP_PIN   4
#define BTN_DOWN_PIN 5

// OLED display dimensions
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// OLED settings
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ---------- Buttons ----------

const unsigned long DEBOUNCE_MS   = 30;
const unsigned long LONG_PRESS_MS = 1000;

enum ButtonEvent { BTN_NONE, BTN_SHORT, BTN_LONG };

struct Button {
  uint8_t pin;
  bool stableState;
  bool lastReading;
  unsigned long lastChange;
  unsigned long pressStart;
  bool longFired;
};

void initButton(Button &b, uint8_t pin) {
  b.pin = pin;
  pinMode(pin, INPUT_PULLUP);
  b.stableState = b.lastReading = digitalRead(pin);
  b.lastChange = millis();
  b.pressStart = millis();
  b.longFired = (b.stableState == LOW);
}

ButtonEvent updateButton(Button &b) {
  unsigned long now = millis();
  bool reading = digitalRead(b.pin);

  if (reading != b.lastReading) {
    b.lastReading = reading;
    b.lastChange = now;
  }

  if (now - b.lastChange >= DEBOUNCE_MS &&
      reading != b.stableState) {

    b.stableState = reading;

    if (reading == LOW) {
      b.pressStart = now;
      b.longFired = false;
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

// Buttons
Button btnUp;
Button btnDown;

// Screens:
// 0 = Summary
// 1 = Temperature
// 2 = Humidity
// 3 = Pressure
// 4 = eCO2
// 5 = TVOC

const int NUM_SCREENS = 6;
int currentScreen = 0;

// Sensor readings
String temperature = "--";
String humidity = "--";
String pressure = "--";
String eco2 = "--";
String tvoc = "--";

// Timing
unsigned long previousMillis = 0;
const unsigned long interval = 5000;
bool fetchNow = true;

// Function declarations
String httpGETRequest(const char* serverName);
void drawScreen();

void setup() {
  Serial.begin(115200);
  delay(1000);

  initButton(btnUp, BTN_UP_PIN);
  initButton(btnDown, BTN_DOWN_PIN);

  // Initialize I2C
  Wire.begin(SDA_PIN, SCL_PIN);

  // Initialize OLED
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 allocation failed");

    while (1) {
      delay(1000);
    }
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextWrap(false);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.display();

  // Connect to WiFi access point
  WiFi.begin(ssid, password);
  Serial.println("Connecting to WiFi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.print("Connected! IP Address: ");
  Serial.println(WiFi.localIP());

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi Connected!");
  display.display();
}

void loop() {

  // ---------- Button navigation ----------

  ButtonEvent upEvent = updateButton(btnUp);
  ButtonEvent downEvent = updateButton(btnDown);

  if (upEvent == BTN_SHORT) {
    currentScreen =
      (currentScreen + NUM_SCREENS - 1) % NUM_SCREENS;

    drawScreen();
  }

  if (downEvent == BTN_SHORT) {
    currentScreen =
      (currentScreen + 1) % NUM_SCREENS;

    drawScreen();

  } else if (downEvent == BTN_LONG) {

    // Reserved for game functionality
    // runGame(display, BTN_UP_PIN, BTN_DOWN_PIN);
    // fetchNow = true;
    // drawScreen();
  }

  // ---------- Fetch sensor readings ----------

  unsigned long currentMillis = millis();

  if (fetchNow || currentMillis - previousMillis >= interval) {

    previousMillis = currentMillis;
    fetchNow = false;

    if (WiFi.status() == WL_CONNECTED) {

      // BME280 readings
      temperature = httpGETRequest(serverNameTemp);
      humidity = httpGETRequest(serverNameHumi);
      pressure = httpGETRequest(serverNamePres);

      // CCS811 readings
      eco2 = httpGETRequest(serverNameCO2);
      tvoc = httpGETRequest(serverNameTVOC);

      // Serial debugging
      Serial.println("----------------------------");
      Serial.println("Temperature: " + temperature + " C");
      Serial.println("Humidity:    " + humidity + " %");
      Serial.println("Pressure:    " + pressure + " hPa");
      Serial.println("eCO2:        " + eco2 + " ppm");
      Serial.println("TVOC:        " + tvoc + " ppb");

      drawScreen();

    } else {
      Serial.println("WiFi Disconnected");
    }
  }
}

// ---------- Drawing helpers ----------

// Default font is 6 pixels wide per character
int textWidth(const String &text, int size) {
  return text.length() * 6 * size;
}

// Largest text size that fits the screen width
int fitSize(const String &text, int maxSize) {
  for (int s = maxSize; s > 1; s--) {
    if (textWidth(text, s) <= SCREEN_WIDTH) {
      return s;
    }
  }

  return 1;
}

// Draw centered text
void drawCentered(const String &text, int y, int size) {

  display.setTextSize(size);

  int x = (SCREEN_WIDTH - textWidth(text, size)) / 2;

  if (x < 0) {
    x = 0;
  }

  display.setCursor(x, y);
  display.print(text);
}

// Page indicator dots
void drawPageDots() {

  int spacing = 8;
  int startX =
    (SCREEN_WIDTH - (NUM_SCREENS - 1) * spacing) / 2;

  for (int i = 0; i < NUM_SCREENS; i++) {

    int x = startX + i * spacing;

    if (i == currentScreen) {
      display.fillCircle(x, 61, 2, SSD1306_WHITE);
    } else {
      display.drawCircle(x, 61, 2, SSD1306_WHITE);
    }
  }
}

// Draw a summary row with a right-aligned value
void drawSummaryRow(const String &label,
                    const String &value,
                    const String &unit,
                    int y) {

  display.setTextSize(1);

  display.setCursor(0, y);
  display.print(label);

  String reading = value + " " + unit;

  int x = SCREEN_WIDTH - textWidth(reading, 1);

  display.setCursor(x, y);
  display.print(reading);
}

// ---------- Summary screen ----------

void drawSummary() {

  drawSummaryRow("T:",    temperature, "C",   0);
  drawSummaryRow("H:",    humidity,    "%",   11);
  drawSummaryRow("P:",    pressure,    "hPa", 22);
  drawSummaryRow("eCO2:", eco2,        "ppm", 33);
  drawSummaryRow("TVOC:", tvoc,        "ppb", 44);
}

// ---------- Individual reading screens ----------

void drawSingle(const String &label,
                const String &value,
                const String &unit) {

  // Measurement name
  drawCentered(label, 0, fitSize(label, 2));

  // Large measurement value
  int valueSize = fitSize(value, 3);
  int valueY = 20 + (24 - 8 * valueSize) / 2;

  drawCentered(value, valueY, valueSize);

  // Measurement units
  drawCentered(unit, 47, 1);
}

// ---------- Screen selection ----------

void drawScreen() {

  display.clearDisplay();

  switch (currentScreen) {

    case 0:
      drawSummary();
      break;

    case 1:
      drawSingle("Temperature", temperature, "C");
      break;

    case 2:
      drawSingle("Humidity", humidity, "%");
      break;

    case 3:
      drawSingle("Pressure", pressure, "hPa");
      break;

    case 4:
      drawSingle("eCO2", eco2, "ppm");
      break;

    case 5:
      drawSingle("TVOC", tvoc, "ppb");
      break;
  }

  // Display page dots on every screen
  drawPageDots();

  display.display();
}

// ---------- HTTP ----------

String httpGETRequest(const char* serverName) {

  WiFiClient client;
  HTTPClient http;

  http.begin(client, serverName);
  http.setConnectTimeout(1000);
  http.setTimeout(1000);

  int httpResponseCode = http.GET();

  String payload = "--";

  if (httpResponseCode == 200) {

    Serial.print("HTTP Response code: ");
    Serial.println(httpResponseCode);

    payload = http.getString();
    payload.trim();

    if (payload.length() == 0) {
      payload = "--";
    }

  } else {

    Serial.print("HTTP Error code: ");
    Serial.println(httpResponseCode);
  }

  http.end();

  return payload;
}
