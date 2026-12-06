
#include <WiFi.h>
#include <ESPAsyncWebServer.h>

#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>

// WiFi Access Point credentials
const char* ssid = "ESP32-Access-Point";
const char* password = "123456789";

// XIAO ESP32C3 I2C pins
#define SDA_PIN 6
#define SCL_PIN 7

// BME280 sensor (I2C)
Adafruit_BME280 bme;

// Create web server on port 80
AsyncWebServer server(80);

// Read temperature
String readTemp() {
  return String(bme.readTemperature());
}

// Read humidity
String readHumi() {
  return String(bme.readHumidity());
}

// Read pressure
String readPres() {
  return String(bme.readPressure() / 100.0F);
}

void setup() {
  // Serial debugging
  Serial.begin(115200);
  delay(1000);

  Serial.println();
  Serial.println("Starting XIAO ESP32C3...");

  // Initialize I2C
  Wire.begin(SDA_PIN, SCL_PIN);

  // Initialize BME280
  if (!bme.begin(0x76, &Wire)) {
    Serial.println("Could not find BME280!");
    Serial.println("Check wiring and I2C address.");
    while (1) {
      delay(1000);
    }
  }

  Serial.println("BME280 initialized!");

  // Configure WiFi Access Point
  Serial.println("Setting up Access Point...");
  WiFi.softAP(ssid, password);

  IPAddress IP = WiFi.softAPIP();
  Serial.print("AP IP address: ");
  Serial.println(IP);

  // Web server endpoints
  server.on("/temperature", HTTP_GET,
    [](AsyncWebServerRequest *request) {
      request->send(200, "text/plain", readTemp());
    });

  server.on("/humidity", HTTP_GET,
    [](AsyncWebServerRequest *request) {
      request->send(200, "text/plain", readHumi());
    });

  server.on("/pressure", HTTP_GET,
    [](AsyncWebServerRequest *request) {
      request->send(200, "text/plain", readPres());
    });

  // Start server
  server.begin();

  Serial.println("Web server started!");
}

void loop() {
  // AsyncWebServer handles requests in the background
}
