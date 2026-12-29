#pragma once
#include <Arduino.h>

// Schedule data source (GitHub Pages built by .github/workflows/build-data.yml)
#define DEFAULT_BASE_URL "https://mikk0git.github.io/jakNieDojade/"
#define HOSTNAME         "tablica"          // http://tablica.local
#define TIMEZONE         "CET-1CEST,M3.5.0,M10.5.0/3"

#ifndef OTA_PASSWORD
#ifdef OTA_HASLO
#define OTA_PASSWORD OTA_HASLO
#else
#define OTA_PASSWORD "set-password"
#endif
#endif

#define MAX_STOPS       8
#define MAX_DEPARTURES  5      // departures shown on the LED board
#define MAX_CANDIDATES  40     // scheduled candidates before GPS matching
#define MAX_SERVICES    24
#define MAX_EXCEPTIONS  64
#define MAX_VEHICLES    80     // live GPS vehicles tracked in RAM
#define MAX_ETAS        64
#define MAX_POINTS      20     // geometry points per trip pattern
#define GPS_INTERVAL_S  20     // seconds between GPS polls

struct Config {
  char stops[MAX_STOPS][12];
  uint8_t stopCount;
  char lines[64];          // optional line filter e.g. "4,17,A"; empty = all lines
  bool gps;
  bool displayOn;
  bool nightMode;
  uint16_t nightStart;     // minutes since midnight (e.g. 23*60 = 23:00)
  uint16_t nightEnd;       // minutes since midnight (e.g. 6*60 = 06:00)
  uint8_t brightness;      // 0..15
  char baseUrl[100];
};

struct Departure {
  char line[8];
  char headsign[48];
  char timeStr[12];
  uint8_t stopIdx;
  uint16_t pattern;
};

struct Candidate {
  time_t scheduled;        // scheduled departure time
  time_t predicted;        // predicted departure time (with GPS if matched)
  uint16_t pattern;
  uint8_t stopIdx;
  int8_t etaIdx;           // matched GPS ETA index or -1
  char line[6];
};

struct Vehicle {
  uint32_t id;
  float lat, lon;          // current position
  float prevLat, prevLon;  // previous position (for direction detection)
  bool hasPrev;
  time_t lastSeen;
  char line[6];
};

struct Eta {
  time_t arrivalTime;      // estimated time when vehicle reaches (or passed) our stop
  uint32_t vehicleId;
  uint16_t pattern;
  uint8_t stopIdx;
  bool passed;
};

struct Service { char id[10]; uint8_t daysMask; uint32_t startDate, endDate; };
struct Exception { char id[10]; uint32_t date; uint8_t type; };
