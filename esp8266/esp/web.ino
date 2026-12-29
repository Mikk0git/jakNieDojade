// Configuration web UI: http://tablica.local (or IP shown on the board)
// Note: User-facing labels in the web UI intentionally stay in Polish.

const char WEB_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="pl"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tablica MPK</title>
<style>
body{font-family:system-ui,sans-serif;max-width:640px;margin:auto;padding:12px;background:#111;color:#eee}
input,button{font:inherit;padding:6px;border-radius:6px;border:1px solid #555;background:#222;color:#eee}
button{cursor:pointer;background:#c60;border:0;padding:8px 16px}
.s{padding:6px;border-bottom:1px solid #333;cursor:pointer}.s:hover{background:#222}
.l{color:#fa0}.k{color:#999;font-size:.9em}
.w{display:inline-block;background:#333;padding:4px 10px;border-radius:12px;margin:2px;cursor:pointer}
pre{background:#000;color:#f80;padding:8px;overflow:auto}
</style></head><body>
<h2>Tablica MPK</h2>
<pre id="board">...</pre>
<div id="status" class="k"></div>
<p><button id="toggleDisp" style="background:#444">Wyłącz wyświetlacz</button></p>
<h3>Wybrane słupki (max 8)</h3>
<div id="selected"></div>
<p><input id="q" placeholder="Szukaj przystanku, np. Reja" style="width:100%;box-sizing:border-box"></p>
<div id="results"></div>
<h3>Ustawienia</h3>
<p>Tylko linie (puste = wszystkie): <input id="lines" placeholder="np. 4,17"></p>
<p><label><input type="checkbox" id="gps"> Opóźnienia na żywo (GPS)</label></p>
<p><label><input type="checkbox" id="displayOn"> Wyświetlacz włączony</label></p>
<p><label><input type="checkbox" id="nightMode"> Auto-wyłączanie</label>:
 od <input type="time" id="nightStart"> do <input type="time" id="nightEnd"></p>
<p>Jasność: <input type="range" id="brightness" min="0" max="15"></p>
<details><summary class="k">Zaawansowane</summary><p>Adres danych:<br><input id="baseUrl" style="width:100%;box-sizing:border-box"></p></details>
<p><button id="save">Zapisz</button> <span id="info" class="k"></span></p>
<details><summary class="k">Zmień sieć Wi-Fi</summary>
<p><input id="wSsid" placeholder="Nowa nazwa sieci (SSID)" style="width:100%;box-sizing:border-box"></p>
<p><input id="wPass" type="password" placeholder="Hasło Wi-Fi" style="width:100%;box-sizing:border-box"></p>
<p><button id="saveWifi">Zapisz Wi-Fi i restartuj</button> <span id="wInfo" class="k"></span></p>
</details>
<script>
let allStops=[],selected=[];
const $=id=>document.getElementById(id);
const norm=s=>s.toLowerCase().replace(/ł/g,'l').normalize('NFD').replace(/[\u0300-\u036f]/g,'');
async function fetchConfig(){return (await fetch('/api/config')).json()}
function renderStatus(s){
 $('board').textContent=s.message||s.departures.map(o=>o.line.padEnd(4)+o.headsign.slice(0,26).padEnd(27)+o.time).join('\n')||'-';
 $('status').textContent='IP '+s.ip+' · '+s.time+(s.nightQuiet?' · wygaszony harmonogramem':'')+' · rozkład: '+s.data+(s.gps?' · GPS: '+s.gps:'')+' · wolny RAM '+s.heap+' B';
}
function describeStop(id){const s=allStops.find(x=>x.i==id);return s?s.n+(s.c?' ('+s.c+')':'')+' → '+s.k.join(', '):'słupek '+id}
function renderSelected(){
 $('selected').innerHTML=selected.length?'':'<span class="k">Nic nie wybrano</span>';
 selected.forEach((id,n)=>{const e=document.createElement('span');e.className='w';e.textContent=describeStop(id)+'  ✕';
  e.title='Usuń';e.onclick=()=>{selected.splice(n,1);renderSelected()};$('selected').appendChild(e)});
}
$('q').oninput=()=>{
 const q=norm($('q').value.trim());$('results').innerHTML='';if(q.length<2)return;
 allStops.filter(s=>norm(s.n).includes(q)).slice(0,50).forEach(s=>{
  const e=document.createElement('div');e.className='s';
  e.innerHTML='<b></b> <span class="k"></span><br><span class="l"></span> <span class="k"></span>';
  const c=e.children;c[0].textContent=s.n;c[1].textContent=s.c?'('+s.c+')':'';
  c[3].textContent='linie: '+s.l.join(' ');c[4].textContent='→ '+s.k.join(', ');
  e.onclick=()=>{if(!selected.includes(s.i)&&selected.length<8){selected.push(s.i);renderSelected()}};
  $('results').appendChild(e)});
};
function updateDispBtn(on){
 $('displayOn').checked=on;
 $('toggleDisp').textContent=on?'Wyłącz wyświetlacz':'Włącz wyświetlacz';
 $('toggleDisp').style.background=on?'#444':'#2a6';
}
$('toggleDisp').onclick=async()=>{
 const on=!$('displayOn').checked;
 const r=await fetch('/api/display',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({on})});
 if(r.ok)updateDispBtn(on);
};
$('save').onclick=async()=>{
 const body={stops:selected,lines:$('lines').value,gps:$('gps').checked,displayOn:$('displayOn').checked,nightMode:$('nightMode').checked,nightStart:$('nightStart').value,nightEnd:$('nightEnd').value,brightness:+$('brightness').value,baseUrl:$('baseUrl').value};
 const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});
 if(r.ok)updateDispBtn(body.displayOn);
 $('info').textContent=r.ok?'Zapisano - tablica pobiera rozkład…':'Błąd zapisu';
};
$('saveWifi').onclick=async()=>{
 const ssid=$('wSsid').value.trim();if(!ssid)return;
 $('wInfo').textContent='Zapisywanie i restart…';
 const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,pass:$('wPass').value})});
 $('wInfo').textContent=r.ok?'Zapisano – tablica restartuje się…':'Błąd zapisu';
};
(async()=>{
 const c=await fetchConfig();
 $('lines').value=c.lines;$('gps').checked=c.gps;updateDispBtn(c.displayOn!==false);$('nightMode').checked=!!c.nightMode;$('nightStart').value=c.nightStart||'23:00';$('nightEnd').value=c.nightEnd||'06:00';$('brightness').value=c.brightness;$('baseUrl').value=c.baseUrl;
 selected=c.stops.slice();renderStatus(c.status);renderSelected();
 try{allStops=await (await fetch(c.baseUrl+'stops.json')).json();renderSelected()}
 catch(e){$('info').textContent='Nie mogę pobrać listy przystanków z '+c.baseUrl}
 setInterval$('saveWifi').onclick=async()=>{
 const ssid=$('wSsid').value.trim();if(!ssid)return;
 $('wInfo').textContent='Zapisywanie i restart…';
 const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,pass:$('wPass').value})});
 $('wInfo').textContent=r.ok?'Zapisano – tablica restartuje się…':'Błąd zapisu';
};
(async()=>{try{renderStatus((await fetchConfig()).status)}catch(e){}},10000);
})();
</script></body></html>)HTML";

void startWebServer() {
  webServer.on("/", HTTP_GET, []() { webServer.send_P(200, "text/html; charset=utf-8", WEB_PAGE); });
  webServer.on("/api/config", HTTP_GET, handleGetConfig);
  webServer.on("/api/config", HTTP_POST, handlePostConfig);
  webServer.on("/api/display", HTTP_POST, handleDisplayToggle);
  webServer.on("/api/wifi", HTTP_POST, handleWifiSave);
  webServer.begin();
}

void handleGetConfig() {
  JsonDocument d;
  configToJson(d);
  JsonObject st = d["status"].to<JsonObject>();
  st["ip"] = WiFi.localIP().toString();
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  char timeBuf[24];
  strftime(timeBuf, sizeof(timeBuf), "%Y-%m-%d %H:%M:%S", &tm);
  st["time"] = timeBuf;
  st["data"] = dataStatus;
  st["gps"] = cfg.gps ? gpsStatus : "";
  st["heap"] = ESP.getFreeHeap();
  st["nightQuiet"] = isNightQuiet(t);
  if (message[0]) st["message"] = message;
  JsonArray deps = st["departures"].to<JsonArray>();
  for (int i = 0; i < depCount; i++) {
    JsonObject x = deps.add<JsonObject>();
    x["line"] = departures[i].line;
    x["headsign"] = departures[i].headsign;
    x["time"] = departures[i].timeStr;
  }
  String out;
  serializeJson(d, out);
  webServer.send(200, "application/json", out);
}

void handlePostConfig() {
  JsonDocument d;
  if (deserializeJson(d, webServer.arg("plain"))) {
    webServer.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  configFromJson(d);
  saveConfig();
  applyDisplayPower();
  needDownload = true;
  etaCount = vehicleCount = candidateCount = 0;
  webServer.send(200, "application/json", "{\"ok\":true}");
  refreshNow = true;
}

void handleDisplayToggle() {
  JsonDocument d;
  if (deserializeJson(d, webServer.arg("plain"))) {
    webServer.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  cfg.displayOn = d["on"] | false;
  saveConfig();
  applyDisplayPower();
  webServer.send(200, "application/json", cfg.displayOn ? "{\"ok\":true,\"displayOn\":true}"
                                                        : "{\"ok\":true,\"displayOn\":false}");
}
