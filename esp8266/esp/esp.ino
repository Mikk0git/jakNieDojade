

#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
 
#include "secrets.h"  // defines ssid and pass (gitignored)
 
// adres IP komputera z serwerem
const char* URL = "http://192.168.2.151:8000/odjazdy?przystanek=reja&limit=5";
 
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
 
struct Odjazd {
  char nr[8];
  char kierunek[64];
  char czas[12];
};
 
Odjazd lista[5];
int ile = 0, akt = 0;
char komunikat[40] = "";          // niepusty = pokazujemy blad
 
int przesuniecie = 0, maxPrzes = 0;
unsigned long ostatni = 0;
 
String bezOgonkow(String s) {
  const char* z[]  = {"ą","ć","ę","ł","ń","ó","ś","ź","ż","Ą","Ć","Ę","Ł","Ń","Ó","Ś","Ź","Ż"};
  const char* na[] = {"a","c","e","l","n","o","s","z","z","A","C","E","L","N","O","S","Z","Z"};
  for (int i = 0; i < 18; i++) s.replace(z[i], na[i]);
  return s;
}
 
int szerokosc(const char* s) {
  uint8_t buf[8];
  int w = 0;
  while (*s) w += mx.getChar((uint8_t)*s++, sizeof(buf), buf) + 1;
  return w > 0 ? w - 1 : 0;
}
 
// rysuje tekst od pozycji x (od lewej), widoczny tylko w polu [od, doX)
void rysuj(const char* s, int x, int od, int doX) {
  uint8_t buf[8];
  while (*s) {
    int w = mx.getChar((uint8_t)*s++, sizeof(buf), buf);
    for (int i = 0; i < w; i++, x++) {
      if (x >= od && x < doX) mx.setColumn(SZER - 1 - x, buf[i]);
    }
    x++;   // odstep miedzy znakami
  }
}
 
void klatka() {
  mx.clear();
  if (komunikat[0]) {
    rysuj(komunikat, -przesuniecie, 0, SZER);
  } else {
    Odjazd& d = lista[akt];
    rysuj(d.nr, 0, 0, KIER_X);
    rysuj(d.kierunek, KIER_X - przesuniecie, KIER_X, KIER_X + KIER_SZER);
    rysuj(d.czas, SZER - szerokosc(d.czas), 0, SZER);
  }
  mx.update();
}
 
void start() {
  przesuniecie = 0;
  int nadmiar = komunikat[0] ? szerokosc(komunikat) - SZER
                             : szerokosc(lista[akt].kierunek) - KIER_SZER;
  maxPrzes = nadmiar > 0 ? nadmiar : 0;
  klatka();
  ostatni = millis();
}
 
String pobierz() {
  ile = 0;
  akt = 0;
  if (WiFi.status() != WL_CONNECTED) return "Brak WiFi";
 
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, URL)) return "Zly adres";
 
  int kod = http.GET();
  if (kod != 200) {
    http.end();
    return "Blad serwera " + String(kod);
  }
 
  JsonDocument doc;
  DeserializationError blad = deserializeJson(doc, http.getString());
  http.end();
  if (blad) return "Blad danych";
 
  for (JsonObject o : doc.as<JsonArray>()) {
    if (ile >= 5) break;
    Odjazd& d = lista[ile++];
    strlcpy(d.nr, o["linia"] | "?", sizeof(d.nr));
    strlcpy(d.kierunek, bezOgonkow(o["kierunek"] | "").c_str(), sizeof(d.kierunek));
 
    int za = o["za_minut"] | 0;
    bool zywo = o["na_zywo"] | false;
    if (za > 99)      strlcpy(d.czas, o["przewidywana"] | "?", sizeof(d.czas));
    else if (za <= 0) strlcpy(d.czas, "teraz", sizeof(d.czas));
    else              snprintf(d.czas, sizeof(d.czas), "%s%d min", zywo ? "" : "~", za);
  }
 
  return ile ? "" : "Brak odjazdow";
}
 
void odswiez() {
  String blad = pobierz();
  strlcpy(komunikat, blad.c_str(), sizeof(komunikat));
  start();
}
 
void setup() {
  Serial.begin(115200);
 
  mx.begin();
  mx.control(MD_MAX72XX::INTENSITY, 1);
  mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  mx.clear();
  mx.update();
 
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println(WiFi.localIP());
 
  ArduinoOTA.setHostname("moj-esp");
  ArduinoOTA.setPassword("ustaw-haslo");
  ArduinoOTA.onStart([]() {
    mx.clear();
    mx.update();
  });
  ArduinoOTA.begin();
 
  odswiez();
}
 
void loop() {
  ArduinoOTA.handle();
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
 