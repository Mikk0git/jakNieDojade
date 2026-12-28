// MPK Wroclaw departure board on ESP8266 - serverless.
//  - schedule: pre-built stop files from GitHub Pages (tools/build_data.py), cached in LittleFS
//  - clock: NTP
//  - live delays: GPS positions from mpk.wroc.pl, matched on ESP
//  - configuration UI (Polish): http://tablica.local (or IP shown on the board)
//
// Arduino IDE: Flash Size "4MB (FS:2MB OTA:~1019KB)"
// Libraries: ArduinoJson 7, MD_MAX72XX

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <WiFiClientSecureBearSSL.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
#include <time.h>

#include "secrets.h"   // ssid, pass, OTA_PASSWORD (gitignored)
#include "board.h"

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES   16   // four 32x8 MAX7219 modules
#define DIN_PIN       D8
#define CS_PIN        D7
#define CLK_PIN       D6

#define SCREEN_WIDTH  128  // display width in pixels
#define HEADSIGN_X    20   // start of headsign column
#define HEADSIGN_W    70   // width of headsign column
#define PAUSE_START   2500 // ms to pause clipped text before scrolling
#define PAUSE_END     2000 // ms to pause at the end of scrolling
#define SCROLL_STEP   60   // ms per scrolled pixel

MD_MAX72XX mx(HARDWARE_TYPE, DIN_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
ESP8266WebServer webServer(80);

Config cfg;

Departure departures[MAX_DEPARTURES];
int depCount = 0, currentIdx = 0;
char message[64] = "";            // non-empty = show status/error message instead of departures
int scrollOffset = 0, maxScroll = 0;
unsigned long lastStepMs = 0;
bool refreshNow = false;

Candidate candidates[MAX_CANDIDATES]; int candidateCount = 0;
Vehicle vehicles[MAX_VEHICLES];       int vehicleCount = 0;
Eta etas[MAX_ETAS];                   int etaCount = 0;
Service services[MAX_SERVICES];       int serviceCount = 0;
Exception exceptions[MAX_EXCEPTIONS]; int exceptionCount = 0;

bool needDownload = true;
time_t nextDownload = 0;
time_t lastGpsFetch = 0, lastGpsOk = 0;
int mfln = -1;                    // whether mpk.wroc.pl supports small TLS buffers (-1 = unknown)
char dataStatus[48] = "Brak danych";
char gpsStatus[48] = "";

void setup() {
  Serial.begin(115200);

  mx.begin();
  mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  LittleFS.begin();
  loadConfig();
  mx.control(MD_MAX72XX::INTENSITY, cfg.brightness);
  showMessage("Laczenie z WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.hostname(HOSTNAME);
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println(WiFi.localIP());

  configTime(TIMEZONE, "pool.ntp.org", "time.google.com");

  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    mx.clear();
    mx.update();
  });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  startWebServer();
  refresh();
}

void loop() {
  ArduinoOTA.handle();
  webServer.handleClient();

  if (refreshNow) {
    refreshNow = false;
    refresh();
    return;
  }

  unsigned long elapsed = millis() - lastStepMs;
  if (maxScroll > 0 && scrollOffset < maxScroll) {
    // pause on the clipped text first, then scroll pixel by pixel
    if (elapsed >= (unsigned long)(scrollOffset == 0 ? PAUSE_START : SCROLL_STEP)) {
      scrollOffset++;
      renderFrame();
      lastStepMs = millis();
    }
  } else if (elapsed >= (unsigned long)(maxScroll > 0 ? PAUSE_END : PAUSE_START + PAUSE_END)) {
    if (!message[0] && currentIdx + 1 < depCount) {
      currentIdx++;
      startItem();
    } else {
      refresh();
    }
  }
}

// Called after cycling through all departures - network I/O happens here
// so it does not stutter text scrolling.
void refresh() {
  message[0] = 0;
  depCount = 0;
  time_t now = time(nullptr);

  if (now < 1700000000) {
    strlcpy(message, "Czekam na czas", sizeof(message));
  } else if (!cfg.stopCount) {
    snprintf(message, sizeof(message), "Wybierz przystanek: %s",
             WiFi.localIP().toString().c_str());
  } else {
    if (needDownload || now >= nextDownload) downloadScheduleData(now);
    if (!hasScheduleData()) {
      strlcpy(message, dataStatus, sizeof(message));
    } else {
      collectCandidates(now);
      if (cfg.gps && candidateCount && now - lastGpsFetch >= GPS_INTERVAL_S) {
        fetchGps(now);
        now = time(nullptr);
      }
      if (!cfg.gps || now - lastGpsOk > 90) etaCount = 0;  // stale GPS -> fall back to schedule
      selectDepartures(now);
      if (!depCount) strlcpy(message, "Brak odjazdow", sizeof(message));
    }
  }
  currentIdx = 0;
  startItem();
}
