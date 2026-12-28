// Tablica odjazdow MPK Wroclaw na ESP8266 - bez wlasnego serwera.
//  - rozklad: pliki z GitHub Pages (tools/build_data.py), cache w LittleFS
//  - czas: NTP
//  - opoznienia: pozycje GPS z mpk.wroc.pl, dopasowanie liczone na ESP
//  - wybor przystanku: http://tablica.local (albo IP pokazywane na tablicy)
//
// Arduino IDE: Flash Size "4MB (FS:2MB OTA:~1019KB)"
// Biblioteki: ArduinoJson 7, MD_MAX72XX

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

#include "secrets.h"   // ssid, pass, OTA_HASLO (gitignored)
#include "tablica.h"

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 16   // 4 moduly 32x8
#define DIN_PIN D8
#define CS_PIN  D7
#define CLK_PIN D6

#define SZER      128    // szerokosc ekranu w pikselach
#define KIER_X    20     // poczatek pola kierunku
#define KIER_SZER 70     // szerokosc pola kierunku
#define POSTOJ    2500   // ile ms stoi uciety napis przed przewijaniem
#define KONIEC    2000   // ile ms stoi koncowka po przewinieciu
#define KROK      60     // ms na piksel przewijania

MD_MAX72XX mx(HARDWARE_TYPE, DIN_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
ESP8266WebServer www(80);

Konfig cfg;

Odjazd lista[MAX_ODJ];
int ile = 0, akt = 0;
char komunikat[64] = "";          // niepusty = pokazujemy komunikat zamiast odjazdow
int przesuniecie = 0, maxPrzes = 0;
unsigned long ostatni = 0;
bool odswiezTeraz = false;

Kandydat kand[MAX_KAND];  int ileKand = 0;
Pojazd poj[MAX_POJ];      int ilePoj = 0;
Eta eta[MAX_ETA];         int ileEta = 0;
Usluga uslugi[MAX_USLUG]; int ileUslug = 0;
Wyjatek wyj[MAX_WYJ];     int ileWyj = 0;

bool trzebaPobrac = true;
time_t nastepnePobranie = 0;
time_t ostatniGps = 0, gpsOk = 0;
int mfln = -1;                    // czy mpk.wroc.pl obsluguje male bufory TLS (-1 = nie wiadomo)
char statusDanych[48] = "Brak danych";
char statusGps[48] = "";

void setup() {
  Serial.begin(115200);

  mx.begin();
  mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  LittleFS.begin();
  wczytajKonfig();
  mx.control(MD_MAX72XX::INTENSITY, cfg.jasnosc);
  napis("Laczenie z WiFi");

  WiFi.mode(WIFI_STA);
  WiFi.hostname(NAZWA_HOSTA);
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println(WiFi.localIP());

  configTime(STREFA, "pool.ntp.org", "time.google.com");

  ArduinoOTA.setHostname(NAZWA_HOSTA);
  ArduinoOTA.setPassword(OTA_HASLO);
  ArduinoOTA.onStart([]() {
    mx.clear();
    mx.update();
  });
  ArduinoOTA.begin();
  MDNS.addService("http", "tcp", 80);

  uruchomWww();
  odswiez();
}

void loop() {
  ArduinoOTA.handle();
  www.handleClient();

  if (odswiezTeraz) {
    odswiezTeraz = false;
    odswiez();
    return;
  }

  unsigned long minelo = millis() - ostatni;
  if (maxPrzes > 0 && przesuniecie < maxPrzes) {
    // najpierw postoj z ucietym tylem, potem przewijanie
    if (minelo >= (unsigned long)(przesuniecie == 0 ? POSTOJ : KROK)) {
      przesuniecie++;
      klatka();
      ostatni = millis();
    }
  } else if (minelo >= (unsigned long)(maxPrzes > 0 ? KONIEC : POSTOJ + KONIEC)) {
    if (!komunikat[0] && akt + 1 < ile) {
      akt++;
      start();
    } else {
      odswiez();
    }
  }
}

// wywolywane po pokazaniu wszystkich odjazdow - tu robimy cala ciezka prace,
// zeby siec nie przerywala przewijania
void odswiez() {
  komunikat[0] = 0;
  ile = 0;
  time_t teraz = time(nullptr);

  if (teraz < 1700000000) {
    strlcpy(komunikat, "Czekam na czas", sizeof(komunikat));
  } else if (!cfg.ileSlupkow) {
    snprintf(komunikat, sizeof(komunikat), "Wybierz przystanek: %s",
             WiFi.localIP().toString().c_str());
  } else {
    if (trzebaPobrac || teraz >= nastepnePobranie) pobierzDane(teraz);
    if (!daneSa()) {
      strlcpy(komunikat, statusDanych, sizeof(komunikat));
    } else {
      zbierzKandydatow(teraz);
      if (cfg.gps && ileKand && teraz - ostatniGps >= CO_ILE_GPS) {
        pobierzGps(teraz);
        teraz = time(nullptr);
      }
      if (!cfg.gps || teraz - gpsOk > 90) ileEta = 0;   // stare pozycje = tylko rozklad
      wybierzOdjazdy(teraz);
      if (!ile) strlcpy(komunikat, "Brak odjazdow", sizeof(komunikat));
    }
  }
  akt = 0;
  start();
}
