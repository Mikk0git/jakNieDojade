#include <ESP8266WiFi.h>
#include <ArduinoOTA.h>

const char* ssid = "";
const char* pass = "";

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) delay(500);
  Serial.println(WiFi.localIP());

  ArduinoOTA.setHostname("moj-esp");
  ArduinoOTA.setPassword("ustaw-haslo");
  ArduinoOTA.begin();
}

void loop() {
  ArduinoOTA.handle();

}