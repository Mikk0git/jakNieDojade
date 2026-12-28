// Konfiguracja (/config.json) i pobieranie plikow rozkladu z GitHub Pages

void domyslnyKonfig() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.gps = true;
  cfg.jasnosc = 1;
  strlcpy(cfg.baza, DOMYSLNA_BAZA, sizeof(cfg.baza));
}

void konfigZJson(JsonDocument& d) {
  cfg.ileSlupkow = 0;
  for (JsonVariant v : d["slupki"].as<JsonArray>()) {
    if (cfg.ileSlupkow >= MAX_SLUPKOW) break;
    String s = v.as<String>();
    bool ok = s.length() > 0 && s.length() < sizeof(cfg.slupki[0]);
    for (char c : s) if (!isalnum(c) && c != '_' && c != '-') ok = false;   // to idzie do nazwy pliku
    if (ok) strlcpy(cfg.slupki[cfg.ileSlupkow++], s.c_str(), sizeof(cfg.slupki[0]));
  }
  strlcpy(cfg.linie, d["linie"] | "", sizeof(cfg.linie));
  cfg.gps = d["gps"] | true;
  cfg.jasnosc = constrain((int)(d["jasnosc"] | 1), 0, 15);
  strlcpy(cfg.baza, d["baza"] | DOMYSLNA_BAZA, sizeof(cfg.baza) - 1);
  if (!cfg.baza[0]) strlcpy(cfg.baza, DOMYSLNA_BAZA, sizeof(cfg.baza));
  size_t n = strlen(cfg.baza);
  if (cfg.baza[n - 1] != '/') strcat(cfg.baza, "/");
}

void konfigDoJson(JsonDocument& d) {
  JsonArray a = d["slupki"].to<JsonArray>();
  for (int i = 0; i < cfg.ileSlupkow; i++) a.add(cfg.slupki[i]);
  d["linie"] = cfg.linie;
  d["gps"] = cfg.gps;
  d["jasnosc"] = cfg.jasnosc;
  d["baza"] = cfg.baza;
}

void wczytajKonfig() {
  domyslnyKonfig();
  File f = LittleFS.open("/config.json", "r");
  if (!f) return;
  JsonDocument d;
  if (!deserializeJson(d, f)) konfigZJson(d);
  f.close();
}

void zapiszKonfig() {
  JsonDocument d;
  konfigDoJson(d);
  File f = LittleFS.open("/config.json", "w");
  if (!f) return;
  serializeJson(d, f);
  f.close();
}

bool pobierzPlik(const String& url, const char* cel) {
  BearSSL::WiFiClientSecure sec;
  sec.setInsecure();
  WiFiClient zwykly;
  bool https = url.startsWith("https");

  HTTPClient http;
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(https ? (WiFiClient&)sec : zwykly, url)) return false;
  int kod = http.GET();
  if (kod != 200) {
    Serial.printf("%s -> %d\n", url.c_str(), kod);
    http.end();
    return false;
  }
  File f = LittleFS.open("/tmp.txt", "w");
  if (!f) {
    http.end();
    return false;
  }
  int n = http.writeToStream(&f);
  f.close();
  http.end();

  // prosta kontrola: plik musi zaczynac sie od "V,1"
  f = LittleFS.open("/tmp.txt", "r");
  bool ok = n > 0 && f && f.read() == 'V';
  f.close();
  if (!ok) {
    LittleFS.remove("/tmp.txt");
    return false;
  }
  LittleFS.remove(cel);
  return LittleFS.rename("/tmp.txt", cel);
}

// usuwa pliki slupkow, ktore nie sa juz wybrane
void usunStare() {
  String doUsuniecia[16];
  int n = 0;
  Dir d = LittleFS.openDir("/");
  while (d.next() && n < 16) {
    String nazwa = d.fileName();
    if (!nazwa.startsWith("s_")) continue;
    bool wybrany = false;
    for (int s = 0; s < cfg.ileSlupkow; s++) {
      if (nazwa == String("s_") + cfg.slupki[s] + ".txt") wybrany = true;
    }
    if (!wybrany) doUsuniecia[n++] = "/" + nazwa;
  }
  for (int i = 0; i < n; i++) LittleFS.remove(doUsuniecia[i]);
}

void pobierzDane(time_t teraz) {
  trzebaPobrac = false;
  napis("Pobieram rozklad");
  usunStare();
  int ok = 0;
  for (uint8_t s = 0; s < cfg.ileSlupkow; s++) {
    char sc[32];
    sciezka(s, sc, sizeof(sc));
    String url = String(cfg.baza) + "s/" + cfg.slupki[s] + ".txt";
    if (pobierzPlik(url, sc)) ok++;
    yield();
  }
  if (ok == cfg.ileSlupkow) {
    struct tm tm;
    localtime_r(&teraz, &tm);
    snprintf(statusDanych, sizeof(statusDanych), "OK, pobrane %02d.%02d %02d:%02d",
             tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
    nastepnePobranie = polnoc(teraz, 1) + 3 * 3600 + 30 * 60;    // jutro 3:30
  } else {
    snprintf(statusDanych, sizeof(statusDanych), "Blad pobierania rozkladu (%d/%d)", ok, cfg.ileSlupkow);
    nastepnePobranie = teraz + 600;                                // ponow za 10 min
  }
  komunikat[0] = 0;
}
