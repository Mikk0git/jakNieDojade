// Strona konfiguracji: http://tablica.local (lub IP z tablicy)

const char STRONA[] PROGMEM = R"HTML(<!doctype html>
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
<pre id="tab">...</pre>
<div id="st" class="k"></div>
<h3>Wybrane słupki (max 4)</h3>
<div id="wyb"></div>
<p><input id="q" placeholder="Szukaj przystanku, np. Reja" style="width:100%;box-sizing:border-box"></p>
<div id="wyn"></div>
<h3>Ustawienia</h3>
<p>Tylko linie (puste = wszystkie): <input id="linie" placeholder="np. 4,17"></p>
<p><label><input type="checkbox" id="gps"> Opóźnienia na żywo (GPS)</label></p>
<p>Jasność: <input type="range" id="jas" min="0" max="15"></p>
<details><summary class="k">Zaawansowane</summary><p>Adres danych:<br><input id="baza" style="width:100%;box-sizing:border-box"></p></details>
<p><button id="zap">Zapisz</button> <span id="info" class="k"></span></p>
<script>
let stopy=[],wyb=[];
const $=id=>document.getElementById(id);
const norm=s=>s.toLowerCase().replace(/ł/g,'l').normalize('NFD').replace(/[\u0300-\u036f]/g,'');
async function api(){return (await fetch('/api/config')).json()}
function status(s){
 $('tab').textContent=s.komunikat||s.odjazdy.map(o=>o.nr.padEnd(4)+o.kierunek.slice(0,26).padEnd(27)+o.czas).join('\n')||'-';
 $('st').textContent='IP '+s.ip+' · '+s.czas+' · rozkład: '+s.dane+(s.gps?' · GPS: '+s.gps:'')+' · wolny RAM '+s.heap+' B';
}
function opis(id){const s=stopy.find(x=>x.i==id);return s?s.n+(s.c?' ('+s.c+')':'')+' → '+s.k.join(', '):'słupek '+id}
function rysujWyb(){
 $('wyb').innerHTML=wyb.length?'':'<span class="k">Nic nie wybrano</span>';
 wyb.forEach((id,n)=>{const e=document.createElement('span');e.className='w';e.textContent=opis(id)+'  ✕';
  e.title='Usuń';e.onclick=()=>{wyb.splice(n,1);rysujWyb()};$('wyb').appendChild(e)});
}
$('q').oninput=()=>{
 const q=norm($('q').value.trim());$('wyn').innerHTML='';if(q.length<2)return;
 stopy.filter(s=>norm(s.n).includes(q)).slice(0,50).forEach(s=>{
  const e=document.createElement('div');e.className='s';
  e.innerHTML='<b></b> <span class="k"></span><br><span class="l"></span> <span class="k"></span>';
  const c=e.children;c[0].textContent=s.n;c[1].textContent=s.c?'('+s.c+')':'';
  c[3].textContent='linie: '+s.l.join(' ');c[4].textContent='→ '+s.k.join(', ');
  e.onclick=()=>{if(!wyb.includes(s.i)&&wyb.length<4){wyb.push(s.i);rysujWyb()}};
  $('wyn').appendChild(e)});
};
$('zap').onclick=async()=>{
 const b={slupki:wyb,linie:$('linie').value,gps:$('gps').checked,jasnosc:+$('jas').value,baza:$('baza').value};
 const r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});
 $('info').textContent=r.ok?'Zapisano - tablica pobiera rozkład…':'Błąd zapisu';
};
(async()=>{
 const c=await api();
 $('linie').value=c.linie;$('gps').checked=c.gps;$('jas').value=c.jasnosc;$('baza').value=c.baza;
 wyb=c.slupki.slice();status(c.status);rysujWyb();
 try{stopy=await (await fetch(c.baza+'stops.json')).json();rysujWyb()}
 catch(e){$('info').textContent='Nie mogę pobrać listy przystanków z '+c.baza}
 setInterval(async()=>{try{status((await api()).status)}catch(e){}},10000);
})();
</script></body></html>)HTML";

void uruchomWww() {
  www.on("/", HTTP_GET, []() { www.send_P(200, "text/html; charset=utf-8", STRONA); });
  www.on("/api/config", HTTP_GET, wyslijKonfig);
  www.on("/api/config", HTTP_POST, odbierzKonfig);
  www.begin();
}

void wyslijKonfig() {
  JsonDocument d;
  konfigDoJson(d);
  JsonObject st = d["status"].to<JsonObject>();
  st["ip"] = WiFi.localIP().toString();
  time_t t = time(nullptr);
  struct tm tm;
  localtime_r(&t, &tm);
  char cz[24];
  strftime(cz, sizeof(cz), "%Y-%m-%d %H:%M:%S", &tm);
  st["czas"] = cz;
  st["dane"] = statusDanych;
  st["gps"] = cfg.gps ? statusGps : "";
  st["heap"] = ESP.getFreeHeap();
  if (komunikat[0]) st["komunikat"] = komunikat;
  JsonArray o = st["odjazdy"].to<JsonArray>();
  for (int i = 0; i < ile; i++) {
    JsonObject x = o.add<JsonObject>();
    x["nr"] = lista[i].nr;
    x["kierunek"] = lista[i].kierunek;
    x["czas"] = lista[i].czas;
  }
  String out;
  serializeJson(d, out);
  www.send(200, "application/json", out);
}

void odbierzKonfig() {
  JsonDocument d;
  if (deserializeJson(d, www.arg("plain"))) {
    www.send(400, "application/json", "{\"ok\":false}");
    return;
  }
  konfigZJson(d);
  zapiszKonfig();
  mx.control(MD_MAX72XX::INTENSITY, cfg.jasnosc);
  trzebaPobrac = true;
  ileEta = ilePoj = ileKand = 0;
  www.send(200, "application/json", "{\"ok\":true}");
  odswiezTeraz = true;
}
