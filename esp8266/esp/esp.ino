#include <ESP8266WiFi.h>
#include <ArduinoOTA.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <SPI.h>

const char* ssid = "";
const char* pass = "";

#define HARDWARE_TYPE MD_MAX72XX::FC16_HW
#define MAX_DEVICES 8   // liczba kwadratow 8x8
#define DIN_PIN D8
#define CS_PIN  D7
#define CLK_PIN D6

MD_Parola display(HARDWARE_TYPE, DIN_PIN, CLK_PIN, CS_PIN, MAX_DEVICES);
char msg[64];

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);

  display.begin();
  display.setIntensity(1);   // 0-15, nisko = maly pobor pradu
  display.displayClear();
  display.print("WiFi");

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

  snprintf(msg, sizeof(msg), "Piwo :D", WiFi.localIP().toString().c_str());
  display.displayScroll(msg, PA_LEFT, PA_SCROLL_LEFT, 60);
}

void loop() {
  ArduinoOTA.handle();

  if (display.displayAnimate()) {
    display.displayReset();   // przewijaj od nowa
  }
}