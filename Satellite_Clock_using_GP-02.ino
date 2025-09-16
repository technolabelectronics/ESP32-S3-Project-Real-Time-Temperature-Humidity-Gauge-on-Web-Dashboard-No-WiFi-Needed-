#include <Wire.h>
#include <TinyGPSPlus.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <HardwareSerial.h>

// ------------ Display ------------
#define I2C_ADDR 0x3C
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ------------ GPS ------------
TinyGPSPlus gps;
#define gpsSerial Serial2
#define GPS_RX 16   // ESP32 RX <-- GP-02 TX
#define GPS_TX 17   // ESP32 TX --> GP-02 RX

// ------------ Button (timezone toggle) ------------
#define BUTTON_PIN 32
bool lastButtonState = HIGH;
unsigned long lastPressMs = 0;
const unsigned long debounceMs = 250;

// ------------ Timezones (fixed UTC offsets, no DST) ------------
struct TimeZone {
  const char* name;   //This struct TimeZone defines a blueprint for each timezone:
  int offsetMin; // minutes from UTC
};

// Edit this list to add/remove zones
const TimeZone ZONES[] = {
  {"IST",  330},  // India Standard Time  UTC+05:30
  {"UTC",    0},  // Coordinated Universal Time
  {"NPT",  345},  // Nepal Time UTC+05:45
  {"BST",  360},  // Bangladesh Standard Time UTC+06:00
  {"JST",  540},  // Japan Standard Time UTC+09:00
  {"EST", -300},  // Eastern Standard Time UTC-05:00 (no DST)
};
const int NUM_ZONES = sizeof(ZONES) / sizeof(ZONES[0]);
int tzIndex = 0;  // start with IST

// ------------ Helpers ------------
bool isLeap(int year) {
  if (year % 400 == 0) return true;
  if (year % 100 == 0) return false;
  return (year % 4 == 0);
}

int daysInMonth(int month, int year) {
  static const int dim[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (month == 2 && isLeap(year)) return 29;
  return dim[month - 1];
}

void addMinutesToUtcDateTime(int &year, int &month, int &day, int &hour, int &minute, int deltaMin) {
  long total = hour * 60L + minute + deltaMin;

  while (total < 0) {
    total += 24 * 60;
    day--;
    if (day < 1) {
      month--;
      if (month < 1) { month = 12; year--; }
      day = daysInMonth(month, year);
    }
  }
  while (total >= 24 * 60) {
    total -= 24 * 60;
    day++;
    if (day > daysInMonth(month, year)) {
      day = 1;
      month++;
      if (month > 12) { month = 1; year++; }
    }
  }
  hour = total / 60;
  minute = total % 60;
}

//formats a number into a 2-digit string (adds leading zero).
String twoD(uint32_t v) {
  char buf[3];
  snprintf(buf, sizeof(buf), "%02u", (unsigned)v);
  return String(buf);
}

void showWelcome() {
  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);
  display.setTextSize(1);
  display.setCursor(6, 8);  display.println("TECHNOLAB ELECTRONICS");
  display.setCursor(6, 24); display.println("GPS CLOCK with Timezones");
  display.setCursor(6, 40); display.print("Start TZ: ");
  display.println(ZONES[tzIndex].name);
  display.display();
  delay(2000);
  display.clearDisplay();
  display.display();
}

void showNoGpsDetected() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);  display.println("GPS not detected!");
  display.setCursor(0, 16); display.println("Check wiring/power");
  display.display();
}

void showSearching() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);  display.println("Searching satellites...");
  display.setCursor(0, 16); display.print("Sats: ");
  display.print(gps.satellites.value());
  display.display();
}

// ------------ Setup ------------
void setup() {
  Serial.begin(115200);
  gpsSerial.begin(9600, SERIAL_8N1, GPS_RX, GPS_TX);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  delay(200);
  display.begin(I2C_ADDR, false); // no Adafruit splash
  showWelcome();
}

// ------------ Loop ------------
void loop() {
  // -- Button edge detect (press = LOW) --
  bool reading = digitalRead(BUTTON_PIN);
  if (lastButtonState == HIGH && reading == LOW && (millis() - lastPressMs) > debounceMs) {
    tzIndex = (tzIndex + 1) % NUM_ZONES;
    lastPressMs = millis();
    Serial.print("Timezone switched to: ");
    Serial.println(ZONES[tzIndex].name);
  }
  lastButtonState = reading;

  // -- GPS feed --
  while (gpsSerial.available()) {
    gps.encode(gpsSerial.read());
  }

  // -- GPS missing --
  if (millis() > 5000 && gps.charsProcessed() < 10) {
    showNoGpsDetected();
    delay(800);
    return;
  }

  // -- No valid date/time yet --
  if (!gps.time.isValid() || !gps.date.isValid()) {
    showSearching();
    delay(500);
    return;
  }

  // --------- UTC from GPS ---------
  int utcHour   = gps.time.hour();
  int utcMinute = gps.time.minute();
  int utcSecond = gps.time.second();
  int utcDay    = gps.date.day();
  int utcMonth  = gps.date.month();
  int utcYear   = gps.date.year();

  // --------- Convert to selected TZ ---------
  int localYear = utcYear;
  int localMonth = utcMonth;
  int localDay = utcDay;
  int localHour = utcHour;
  int localMinute = utcMinute;
  addMinutesToUtcDateTime(localYear, localMonth, localDay, localHour, localMinute, ZONES[tzIndex].offsetMin);
  int localSecond = utcSecond; // minute-level offset only

  // --------- Render ---------
  display.clearDisplay();

  // Big local time
  display.setTextSize(2);
  display.setCursor(0, 0);
  display.print(twoD(localHour)); display.print(":");
  display.print(twoD(localMinute)); display.print(":");
  display.print(twoD(localSecond));

  // TZ label top-right
  display.setTextSize(1);
  int16_t x1, y1; uint16_t w, h;
  String tzName = ZONES[tzIndex].name;
  display.getTextBounds(tzName, 0, 0, &x1, &y1, &w, &h);
  display.setCursor(SCREEN_WIDTH - w - 2, 0);
  display.print(tzName);

  // Date line
  display.setCursor(0, 28);
  display.print("Date: ");
  display.print(twoD(localDay)); display.print("/");
  display.print(twoD(localMonth)); display.print("/");
  display.print(localYear);

  // UTC + satellites
  display.setCursor(0, 44);
  display.print("UTC: ");
  display.print(twoD(utcHour)); display.print(":");
  display.print(twoD(utcMinute)); display.print(":");
  display.print(twoD(utcSecond));

  display.setCursor(0, 56);
  display.print("Satellites: "); display.print(gps.satellites.value());

  display.display();

  delay(200);
}
