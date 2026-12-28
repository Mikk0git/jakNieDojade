#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>   // wersja 7.x
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>
 
const char* ssid = "";
const char* pass = "";
 
// adres IP komputera z serwerem w sieci lokalnej (NIE 127.0.0.1)
const char* URL = "http://192.168.2.151:8000/odjazdy?przystanek=reja&limit=5";
 
#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 20   // 5 modulow 32x8 = 20 kwadratow 8x8
#define DIN_PIN D8
#define CS_PIN  D7
#define CLK_PIN D6
#define SPEED   40       // ms na kolumne, mniej = szybciej
 
MD_Parola display(HARDWARE_TYPE, DIN_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
char msg[600];
 
// domyslna czcionka nie ma polskich znakow
String bezOgonkow(String s) {
  const char* z[]  = {"ą","ć","ę","ł","ń","ó","ś","ź","ż","Ą","Ć","Ę","Ł","Ń","Ó","Ś","Ź","Ż"};
  const char* na[] = {"a","c","e","l","n","o","s","z","z","A","C","E","L","N","O","S","Z","Z"};
  for (int i = 0; i < 18; i++) s.replace(z[i], na[i]);
  return s;
}
 
String pobierzOdjazdy() {
  if (WiFi.status() != WL_CONNECTED) return "Brak WiFi";
 
  WiFiClient client;
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(client, URL)) return "Zly adres serwera";
 
  int kod = http.GET();
  if (kod != 200) {
    http.end();
    Serial.printf("HTTP: %d\n", kod);
    return "Blad serwera " + String(kod);
  }
 
  JsonDocument doc;
  DeserializationError blad = deserializeJson(doc, http.getString());
  http.end();
  if (blad) return "Blad danych";
 
  String tekst;
  for (JsonObject o : doc.as<JsonArray>()) {
    if (tekst.length()) tekst += "   |   ";
 
    tekst += String(o["linia"] | "?") + " " + String(o["kierunek"] | "") + " - ";
 
    if (o["na_zywo"] | false) {
      int za = o["za_minut"] | 0;
      tekst += za <= 0 ? String("teraz") : String(za) + " min";
      int op = o["opoznienie_min"] | 0;
      if (op > 0) tekst += " (+" + String(op) + ")";
      if (op < 0) tekst += " (" + String(op) + ")";
    } else {
      tekst += String(o["rozklad"] | "?");   // brak GPS: godzina z rozkladu
    }
  }
 
  if (!tekst.length()) return "Reja: brak odjazdow";
  return "REJA:  " + bezOgonkow(tekst);
}
 
void pokaz(const String& tekst) {
  tekst.toCharArray(msg, sizeof(msg));
  display.displayClear();
  display.displayScroll(msg, PA_LEFT, PA_SCROLL_LEFT, SPEED);
}
 
void setup() {
  Serial.begin(115200);
 
  display.begin();
  display.setIntensity(1);   // 0-15, nisko = maly pobor pradu
  display.displayClear();
  display.print("WiFi...");
 
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println(WiFi.localIP());
 
  ArduinoOTA.setHostname("moj-esp");
  ArduinoOTA.setPassword("ustaw-haslo");
  ArduinoOTA.onStart([]() {
    display.displayClear();
    display.print("OTA");
  });
  ArduinoOTA.begin();
 
  pokaz(pobierzOdjazdy());
}
 
void loop() {
  ArduinoOTA.handle();
 
  // po kazdym pelnym przewinieciu pobierz swieze dane
  if (display.displayAnimate()) {
    pokaz(pobierzOdjazdy());
  }
}
 