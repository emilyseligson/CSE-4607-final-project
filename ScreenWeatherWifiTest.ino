
#include <Arduino.h>
#include <U8g2lib.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>

// Guest Wi-Fi network
const char* ssid = "wustl-guest-2.0";

// OLED GPIO pins
#define OLED_CLK   5
#define OLED_MOSI  10
#define OLED_RST   4
#define OLED_DC    3
#define OLED_CS    6

#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64

// Initialize OLED using software SPI
U8G2_SH1106_128X64_NONAME_F_4W_SW_SPI display(
    U8G2_R0,
    OLED_CLK,
    OLED_MOSI,
    OLED_CS,
    OLED_DC,
    OLED_RST
);

// Time configuration
const char* ntpServer = "pool.ntp.org";
const char* timeZone = "CST6CDT,M3.2.0,M11.1.0";

// Open-Meteo API for St. Louis
const char* weatherURL =
    "https://api.open-meteo.com/v1/forecast"
    "?latitude=38.6270"
    "&longitude=-90.1994"
    "&current=temperature_2m,"
    "relative_humidity_2m,"
    "apparent_temperature,"
    "weather_code,"
    "wind_speed_10m"
    "&daily=temperature_2m_max,"
    "temperature_2m_min"
    "&temperature_unit=fahrenheit"
    "&wind_speed_unit=mph"
    "&timezone=America%2FChicago"
    "&forecast_days=1";

// Timing configuration
const unsigned long scrollInterval = 10;
const unsigned long weatherInterval = 600000;
const unsigned long retryInterval = 30000;

unsigned long lastScrollUpdate = 0;
unsigned long lastWeatherUpdate = 0;

bool weatherLoaded = false;
bool weatherAttempted = false;

// Scrolling text variables
String weatherText = "Waiting for weather data...";
int scrollX = SCREEN_WIDTH;
int textWidth = 0;

// Center text horizontally
void drawCenteredText(const char* text, int y) {
    int width = display.getStrWidth(text);

    display.drawStr(
        (SCREEN_WIDTH - width) / 2,
        y,
        text
    );
}

// Convert weather codes into readable conditions
String weatherDescription(int code) {
    switch (code) {
        case 0:
            return "Clear skies";

        case 1:
            return "Mostly clear";

        case 2:
            return "Partly cloudy";

        case 3:
            return "Overcast";

        case 45:
        case 48:
            return "Foggy";

        case 51:
        case 53:
        case 55:
            return "Drizzle";

        case 56:
        case 57:
            return "Freezing drizzle";

        case 61:
        case 63:
        case 65:
            return "Rain";

        case 66:
        case 67:
            return "Freezing rain";

        case 71:
        case 73:
        case 75:
        case 77:
            return "Snow";

        case 80:
        case 81:
        case 82:
            return "Rain showers";

        case 85:
        case 86:
            return "Snow showers";

        case 95:
        case 96:
        case 99:
            return "Thunderstorms";

        default:
            return "Unknown conditions";
    }
}

// Retrieve current weather
bool fetchWeather() {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }

    Serial.println("Fetching weather...");

    WiFiClientSecure client;

    // Disable certificate verification for prototype
    client.setInsecure();

    HTTPClient http;

    http.setConnectTimeout(10000);
    http.setTimeout(10000);

    if (!http.begin(client, weatherURL)) {
        Serial.println("HTTP initialization failed");
        return false;
    }

    int httpCode = http.GET();

    if (httpCode != HTTP_CODE_OK) {
        Serial.print("HTTP error: ");
        Serial.println(httpCode);

        Serial.println(http.errorToString(httpCode));

        http.end();
        return false;
    }

    String payload = http.getString();

    http.end();

    // Parse JSON response
    JsonDocument doc;

    DeserializationError error =
        deserializeJson(doc, payload);

    if (error) {
        Serial.print("JSON parsing failed: ");
        Serial.println(error.c_str());
        return false;
    }

    // Verify weather data exists
    if (doc["current"]["temperature_2m"].isNull() ||
        doc["current"]["relative_humidity_2m"].isNull() ||
        doc["current"]["apparent_temperature"].isNull() ||
        doc["current"]["weather_code"].isNull() ||
        doc["current"]["wind_speed_10m"].isNull() ||
        doc["daily"]["temperature_2m_max"][0].isNull() ||
        doc["daily"]["temperature_2m_min"][0].isNull()) {

        Serial.println("Incomplete weather data");
        return false;
    }

    // Extract weather readings
    float temperature =
        doc["current"]["temperature_2m"];

    float feelsLike =
        doc["current"]["apparent_temperature"];

    int humidity =
        doc["current"]["relative_humidity_2m"];

    int weatherCode =
        doc["current"]["weather_code"];

    float windSpeed =
        doc["current"]["wind_speed_10m"];

    float highTemp =
        doc["daily"]["temperature_2m_max"][0];

    float lowTemp =
        doc["daily"]["temperature_2m_min"][0];

    // Construct scrolling weather message
    weatherText = "Outside: ";
    weatherText += String(temperature, 1);
    weatherText += " F   |   ";

    weatherText += weatherDescription(weatherCode);
    weatherText += "   |   ";

    weatherText += "Feels like: ";
    weatherText += String(feelsLike, 1);
    weatherText += " F   |   ";

    weatherText += "Humidity: ";
    weatherText += String(humidity);
    weatherText += "%   |   ";

    weatherText += "Wind: ";
    weatherText += String(windSpeed, 1);
    weatherText += " MPH   |   ";

    weatherText += "High: ";
    weatherText += String(highTemp, 1);
    weatherText += " F   |   ";

    weatherText += "Low: ";
    weatherText += String(lowTemp, 1);
    weatherText += " F   |   ";

    // Calculate width of scrolling text
    display.setFont(u8g2_font_9x15_tr);

    textWidth =
        display.getStrWidth(weatherText.c_str());

    scrollX = SCREEN_WIDTH;

    Serial.println("Weather successfully retrieved!");
    Serial.println(weatherText);

    return true;
}

// Update OLED
void updateDisplay() {
    struct tm timeinfo;
    char timeString[16];

    display.clearBuffer();

    // Display current time
    display.setFont(u8g2_font_ncenB14_tr);

    time_t now = time(nullptr);

    if (now > 1700000000) {

        localtime_r(&now, &timeinfo);

        strftime(
            timeString,
            sizeof(timeString),
            "%I:%M:%S",
            &timeinfo
        );

        drawCenteredText(timeString, 17);

        display.setFont(u8g2_font_6x10_tr);

        strftime(
            timeString,
            sizeof(timeString),
            "%p",
            &timeinfo
        );

        drawCenteredText(timeString, 28);

    } else {
        drawCenteredText("--:--:--", 17);

        display.setFont(u8g2_font_6x10_tr);
        drawCenteredText("Waiting for time", 28);
    }

    // Horizontal divider
    display.drawHLine(0, 33, SCREEN_WIDTH);

    // Weather ticker label
    display.setFont(u8g2_font_6x10_tr);
    drawCenteredText("ST. LOUIS WEATHER", 44);

    // Draw scrolling weather information
    display.setFont(u8g2_font_9x15_tr);

    display.drawStr(
        scrollX,
        61,
        weatherText.c_str()
    );

    display.sendBuffer();
}

void setup() {
    Serial.begin(115200);

    // Initialize OLED
    display.begin();
    display.setContrast(255);
    display.setPowerSave(0);

    // Calculate initial text width
    display.setFont(u8g2_font_9x15_tr);

    textWidth =
        display.getStrWidth(weatherText.c_str());

    // Connect to open guest Wi-Fi
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid);
    WiFi.setAutoReconnect(true);

    // Configure current time
    configTzTime(timeZone, ntpServer);

    updateDisplay();

    Serial.println("System initialized");
}

void loop() {
    unsigned long currentMillis = millis();

    // Retrieve weather when connected
    if (WiFi.status() == WL_CONNECTED) {

        unsigned long interval = weatherLoaded
            ? weatherInterval
            : retryInterval;

        if (!weatherAttempted ||
            currentMillis - lastWeatherUpdate >= interval) {

            weatherAttempted = true;

            if (fetchWeather()) {
                weatherLoaded = true;
            }

            lastWeatherUpdate = millis();
        }
    }

    // Scroll weather text
    if (millis() - lastScrollUpdate >= scrollInterval) {

        lastScrollUpdate = millis();

        scrollX -= 2;

        // Restart scrolling when text leaves screen
        if (scrollX < -textWidth) {
            scrollX = SCREEN_WIDTH;
        }

        updateDisplay();
    }

    // Report Wi-Fi status changes
    static int previousStatus = -1;
    int currentStatus = WiFi.status();

    if (currentStatus != previousStatus) {

        previousStatus = currentStatus;

        if (currentStatus == WL_CONNECTED) {
            Serial.println("WiFi connected!");

            Serial.print("IP Address: ");
            Serial.println(WiFi.localIP());

            Serial.print("Signal strength: ");
            Serial.println(WiFi.RSSI());

        } else {
            Serial.print("WiFi status: ");
            Serial.println(currentStatus);
        }
    }

    delay(1);
}
