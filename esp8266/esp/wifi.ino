// Wi-Fi connection with fallback to Captive Portal AP mode ("Tablica-MPK")
// Credentials are stored in /wifi.json (LittleFS), falling back to secrets.h.

#include <DNSServer.h>

#define AP_SSID       "Tablica-MPK"
#define WIFI_TIMEOUT  15000UL    // ms to wait for STA connection before starting AP
#define AP_RETRY_MS   300000UL   // reboot after 5 min with no AP clients (e.g. router outage)

DNSServer dnsServer;
unsigned long apIdleSince = 0;

const char WIFI_PORTAL_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="pl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tablica MPK – Konfiguracja Wi-Fi</title>
<style>
body{font-family:system-ui,sans-serif;max-width:480px;margin:auto;padding:16px;background:#111;color:#eee}
input,button{font:inherit;padding:8px;border-radius:6px;border:1px solid #555;background:#222;color:#eee;width:100%;box-sizing:border-box;margin:6px 0}
button{cursor:pointer;background:#c60;border:0;padding:10px;font-weight:bold}
.n{padding:8px;border-bottom:1px solid #333;cursor:pointer;display:flex;justify-content:space-between}
.n:hover{background:#222}.k{color:#999;font-size:.9em}
</style></head><body>
<h2>Tablica MPK – Wi-Fi</h2>
<p class="k">Wybierz sieć z listy lub wpisz ręcznie:</p>
<div id="nets"><span class="k">Skanowanie sieci…</span></div>
<form id="f">
<input id="s" name="ssid" placeholder="Nazwa sieci (SSID)" required>
<input id="p" name="pass" type="password" placeholder="Hasło Wi-Fi (puste dla otwartej)">
<button type="submit">Połącz i zapisz</button>
</form>
<p id="msg" class="k"></p>
<script>
const $=id=>document.getElementById(id);
async function scan(){
 try{
  const list=await(await fetch('/api/scan')).json();
  $('nets').innerHTML=list.length?'':'<span class="k">Nie znaleziono sieci</span>';
  list.forEach(n=>{
   const d=document.createElement('div');d.className='n';
   d.innerHTML='<span></span><span class="k"></span>';
   d.children[0].textContent=n.ssid+(n.open?'':' 🔒');
   d.children[1].textContent=n.rssi+' dBm';
   d.onclick=()=>{$('s').value=n.ssid;$('p').focus()};
   $('nets').appendChild(d);
  });
 }catch(e){$('nets').innerHTML='<span class="k">Błąd skanowania</span>'}
}
$('f').onsubmit=async e=>{
 e.preventDefault();
 $('msg').textContent='Zapisywanie i restart…';
 const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},
  body:JSON.stringify({ssid:$('s').value,pass:$('p').value})});
 $('msg').textContent=r.ok?'Zapisano! Tablica restartuje się i połączy z nową siecią.':'Błąd zapisu';
};
scan();
</script></body></html>)HTML";

bool loadWifiCreds(String& outSsid, String& outPass) {
  File f = LittleFS.open("/wifi.json", "r");
  if (f) {
    JsonDocument d;
    if (!deserializeJson(d, f)) {
      outSsid = d["ssid"] | "";
      outPass = d["pass"] | "";
    }
    f.close();
  }
  if (!outSsid.length() && ssid && ssid[0]) {
    outSsid = ssid;
    outPass = pass ? pass : "";
  }
  return outSsid.length() > 0;
}

bool saveWifiCreds(const String& newSsid, const String& newPass) {
  JsonDocument d;
  d["ssid"] = newSsid;
  d["pass"] = newPass;
  File f = LittleFS.open("/wifi.json", "w");
  if (!f) return false;
  serializeJson(d, f);
  f.close();
  return true;
}

void handleWifiScan() {
  int n = WiFi.scanNetworks();
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();
  for (int i = 0; i < n && arr.size() < 20; i++) {
    String name = WiFi.SSID(i);
    if (!name.length()) continue;
    bool dup = false;
    for (JsonObject o : arr) if (o["ssid"] == name) dup = true;
    if (dup) continue;
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = name;
    o["rssi"] = WiFi.RSSI(i);
    o["open"] = WiFi.encryptionType(i) == ENC_TYPE_NONE;
  }
  WiFi.scanDelete();
  String out;
  serializeJson(d, out);
  webServer.send(200, "application/json", out);
}

void handleWifiSave() {
  JsonDocument d;
  if (deserializeJson(d, webServer.arg("plain"))) {
    webServer.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  String newSsid = d["ssid"] | "";
  String newPass = d["pass"] | "";
  if (!newSsid.length() || !saveWifiCreds(newSsid, newPass)) {
    webServer.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  webServer.send(200, "application/json", "{\"ok\":true}");
  delay(800);
  ESP.restart();
}

void startApPortal() {
  apMode = true;
  apIdleSince = millis();
  WiFi.disconnect();
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID);
  IPAddress ip = WiFi.softAPIP();
  Serial.print("AP mode: ");
  Serial.println(ip);

  dnsServer.start(53, "*", ip);

  webServer.on("/", HTTP_GET, []() {
    webServer.send_P(200, "text/html; charset=utf-8", WIFI_PORTAL_PAGE);
  });
  webServer.on("/api/scan", HTTP_GET, handleWifiScan);
  webServer.on("/api/wifi", HTTP_POST, handleWifiSave);
  // Captive portal redirect for Android / iOS / macOS / Windows probes
  webServer.onNotFound([]() {
    webServer.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    webServer.send(302, "text/plain", "");
  });
  webServer.begin();

  char msg[64];
  snprintf(msg, sizeof(msg), "WiFi: %s (%s)", AP_SSID, ip.toString().c_str());
  applyDisplayPower();
  showMessage(msg);
}

// Attempts STA connection; returns true if connected, false if switched to AP portal
bool connectWifi() {
  String curSsid, curPass;
  if (!loadWifiCreds(curSsid, curPass)) {
    startApPortal();
    return false;
  }

  showMessage("Laczenie z WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.hostname(HOSTNAME);
  WiFi.begin(curSsid.c_str(), curPass.c_str());

  unsigned long startMs = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - startMs < WIFI_TIMEOUT) {
    delay(250);
    yield();
  }
  if (WiFi.status() != WL_CONNECTED) {
    startApPortal();
    return false;
  }
  Serial.println(WiFi.localIP());
  return true;
}

void loopApPortal() {
  dnsServer.processNextRequest();
  webServer.handleClient();

  // Keep scrolling the AP instructions on the LED matrix
  unsigned long elapsed = millis() - lastStepMs;
  if (maxScroll > 0 && scrollOffset < maxScroll) {
    if (elapsed >= (unsigned long)(scrollOffset == 0 ? PAUSE_START : SCROLL_STEP)) {
      scrollOffset++;
      renderFrame();
      lastStepMs = millis();
    }
  } else if (elapsed >= (unsigned long)(maxScroll > 0 ? PAUSE_END : PAUSE_START + PAUSE_END)) {
    startItem();
  }

  // If no one connects to the AP for 5 min, retry saved Wi-Fi (handles router power cuts)
  if (WiFi.softAPgetStationNum() > 0) {
    apIdleSince = millis();
  } else if (millis() - apIdleSince >= AP_RETRY_MS) {
    String s, p;
    if (loadWifiCreds(s, p)) ESP.restart();
    apIdleSince = millis();
  }
}
