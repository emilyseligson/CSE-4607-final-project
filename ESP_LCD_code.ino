#include <WiFi.h>
#include <HTTPClient.h>
#include <Wire.h>

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

//#include "game.h"

// WiFi credentials (must match the other ESP32)
const char* ssid = "ESP32-Access-Point";
const char* password = "123456789";

// IP addresses of the other ESP32 (access point)
const char* serverNameTemp = "http://192.168.4.1/temperature";
const char* serverNameHumi = "http://192.168.4.1/humidity";
const char* serverNamePres = "http://192.168.4.1/pressure";

// XIAO ESP32C3 I2C pins
#define SDA_PIN 6
#define SCL_PIN 7

// Button pins -- change these to the GPIOs you actually used.
// Avoid GPIO2, GPIO8 and GPIO9: they are boot strapping pins on the C3.
#define BTN_UP_PIN   3   // D1 (top button)
#define BTN_DOWN_PIN 4   // D2 (bottom button)

// OLED display dimensions
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

// OLED settings
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ---------- Buttons ----------
// Wired GPIO -> button -> GND with INPUT_PULLUP, so LOW = pressed.

const unsigned long DEBOUNCE_MS   = 30;
const unsigned long LONG_PRESS_MS = 1000;

enum ButtonEvent { BTN_NONE, BTN_SHORT, BTN_LONG };

struct Button {
  uint8_t pin;
  bool stableState;        // debounced state (LOW = pressed)
  bool lastReading;        // raw reading from last poll
  unsigned long lastChange;
  unsigned long pressStart;
  bool longFired;          // long press already reported for this press
};

void initButton(Button &b, uint8_t pin) {
  b.pin = pin;
  pinMode(pin, INPUT_PULLUP);
  b.stableState = b.lastReading = digitalRead(pin);
  b.lastChange = millis();
  b.pressStart = millis();
  b.longFired = (b.stableState == LOW);  // ignore a button held at boot
}

// Call every loop. Returns BTN_SHORT on release after a short press,
// or BTN_LONG once, as soon as the button has been held LONG_PRESS_MS.
ButtonEvent updateButton(Button &b) {
  unsigned long now = millis();
  bool reading = digitalRead(b.pin);

  if (reading != b.lastReading) {
    b.lastReading = reading;
    b.lastChange = now;
  }

  if (now - b.lastChange >= DEBOUNCE_MS && reading != b.stableState) {
    b.stableState = reading;
    if (reading == LOW) {               // just pressed
      b.pressStart = now;
      b.longFired = false;
    } else if (!b.longFired) {          // released after a short press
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

// Screens: 0 = summary, 1 = temperature, 2 = humidity, 3 = pressure
const int NUM_SCREENS = 4;
int currentScreen = 0;

// Sensor readings
String temperature = "--";
String humidity = "--";
String pressure = "--";

// Timing
unsigned long previousMillis = 0;
const long interval = 5000;
bool fetchNow = true;  // fetch immediately on startup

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
  // ---- Buttons (polled every loop) ----
  ButtonEvent upEvent = updateButton(btnUp);
  ButtonEvent downEvent = updateButton(btnDown);

  if (upEvent == BTN_SHORT) {
    currentScreen = (currentScreen + NUM_SCREENS - 1) % NUM_SCREENS;  // up
    drawScreen();
  }

  if (downEvent == BTN_SHORT) {
    currentScreen = (currentScreen + 1) % NUM_SCREENS;                // down
    drawScreen();
  } else if (downEvent == BTN_LONG) {
 //   runGame(display, BTN_UP_PIN, BTN_DOWN_PIN);  // blocks until the game returns
   // fetchNow = true;                             // refresh data when we come back
  //  drawScreen();
  }

  // ---- Sensor fetch every 'interval' ms ----
  unsigned long currentMillis = millis();
  if (fetchNow || currentMillis - previousMillis >= interval) {
    previousMillis = currentMillis;
    fetchNow = false;

    if (WiFi.status() == WL_CONNECTED) {
      temperature = httpGETRequest(serverNameTemp);
      humidity = httpGETRequest(serverNameHumi);
      pressure = httpGETRequest(serverNamePres);

      Serial.println("Temperature: " + temperature +
                     " *C - Humidity: " + humidity +
                     " % - Pressure: " + pressure + " hPa");

      drawScreen();
    } else {
      Serial.println("WiFi Disconnected");
    }
  }
}

// ---------- Drawing helpers ----------

// Default font is 6 px wide per character at size 1
int textWidth(const String &text, int size) {
  return text.length() * 6 * size;
}

// Largest text size (<= maxSize) that fits the screen width
int fitSize(const String &text, int maxSize) {
  for (int s = maxSize; s > 1; s--) {
    if (textWidth(text, s) <= SCREEN_WIDTH) return s;
  }
  return 1;
}

void drawCentered(const String &text, int y, int size) {
  display.setTextSize(size);
  int x = (SCREEN_WIDTH - textWidth(text, size)) / 2;
  if (x < 0) x = 0;
  display.setCursor(x, y);
  display.print(text);
}

// Small dots at the bottom showing which screen you're on
void drawPageDots() {
  int spacing = 8;
  int startX = (SCREEN_WIDTH - (NUM_SCREENS - 1) * spacing) / 2;
  for (int i = 0; i < NUM_SCREENS; i++) {
    int x = startX + i * spacing;
    if (i == currentScreen) display.fillCircle(x, 61, 2, SSD1306_WHITE);
    else                    display.drawCircle(x, 61, 2, SSD1306_WHITE);
  }
}

void drawSummary() {
  display.setTextSize(2);

  display.setCursor(0, 0);
  display.print("T: ");
  display.print(temperature);
  display.print(" C");

  display.setCursor(0, 22);
  display.print("H: ");
  display.print(humidity);
  display.print(" %");

  display.setCursor(0, 44);   // was y=50, which clipped the bottom of the text
  display.print("P:");
  display.print(pressure);

  display.setTextSize(1);
  display.setCursor(110, 52);
  display.print("hPa");
}

void drawSingle(const String &label, const String &value, const String &unit) {
  // Name of the reading (size 2 if it fits, otherwise size 1)
  drawCentered(label, 0, fitSize(label, 2));

  // Value as large as will fit, vertically centered in a 24 px band
  int valueSize = fitSize(value, 3);
  int valueY = 20 + (24 - 8 * valueSize) / 2;
  drawCentered(value, valueY, valueSize);

  // Unit
  drawCentered(unit, 47, 1);

  drawPageDots();
}

void drawScreen() {
  display.clearDisplay();

  switch (currentScreen) {
    case 0: drawSummary(); break;
    case 1: drawSingle("Temperature", temperature, "C");   break;
    case 2: drawSingle("Humidity",    humidity,    "%");   break;
    case 3: drawSingle("Pressure",    pressure,    "hPa"); break;
  }

  display.display();
}

// ---------- HTTP ----------

String httpGETRequest(const char* serverName) {
  WiFiClient client;
  HTTPClient http;

  http.begin(client, serverName);
  http.setConnectTimeout(1000);  // keep the loop (and buttons) responsive
  http.setTimeout(1000);         // if the other ESP32 stops answering

  int httpResponseCode = http.GET();

  String payload = "--";

  if (httpResponseCode > 0) {
    Serial.print("HTTP Response code: ");
    Serial.println(httpResponseCode);
    payload = http.getString();
    payload.trim();
  } else {
    Serial.print("Error code: ");
    Serial.println(httpResponseCode);
  }

  http.end();

  return payload;
}
