#pragma once
#include <Arduino.h>

// skad pobierac dane (GitHub Pages z .github/workflows/dane.yml)
#define DOMYSLNA_BAZA "https://mikk0git.github.io/jakNieDojade/"
#define NAZWA_HOSTA   "tablica"          // http://tablica.local
#define STREFA        "CET-1CEST,M3.5.0,M10.5.0/3"

#ifndef OTA_HASLO
#define OTA_HASLO "ustaw-haslo"
#endif

#define MAX_SLUPKOW 4
#define MAX_ODJ     5      // ile odjazdow pokazuje tablica
#define MAX_KAND    40     // kandydaci przed dopasowaniem GPS
#define MAX_USLUG   24
#define MAX_WYJ     64
#define MAX_POJ     80     // pojazdy z GPS
#define MAX_ETA     64
#define MAX_PKT     20     // punktow we wzorcu kursu
#define CO_ILE_GPS  20     // s

struct Konfig {
  char slupki[MAX_SLUPKOW][12];
  uint8_t ileSlupkow;
  char linie[64];          // filtr "4,17,A"; pusty = wszystkie
  bool gps;
  uint8_t jasnosc;         // 0..15
  char baza[100];
};

struct Odjazd {
  char nr[8];
  char kierunek[48];
  char czas[12];
  uint8_t slupek;
  uint16_t wzorzec;
};

struct Kandydat {
  time_t plan;             // planowy odjazd
  time_t pred;             // przewidywany odjazd
  uint16_t wzorzec;
  uint8_t slupek;
  int8_t eta;              // dopasowana pozycja GPS albo -1
  char nr[6];
};

struct Pojazd {
  uint32_t k;
  float lat, lon;          // obecna pozycja
  float plat, plon;        // poprzednia pozycja (do kierunku jazdy)
  bool maPoprz;
  time_t widziany;
  char linia[6];
};

struct Eta {
  time_t kiedy;            // kiedy pojazd bedzie (byl) na naszym slupku
  uint32_t k;
  uint16_t wzorzec;
  uint8_t slupek;
  bool minal;
};

struct Usluga { char id[10]; uint8_t dni; uint32_t od, doD; };
struct Wyjatek { char id[10]; uint32_t data; uint8_t typ; };
