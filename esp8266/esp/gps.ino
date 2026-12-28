// Opoznienia na zywo: pozycje pojazdow z mpk.wroc.pl dopasowane do wzorcow kursow

void pobierzGps(time_t teraz) {
  ostatniGps = teraz;

  // pytamy tylko o linie, ktore sa w najblizszych odjazdach
  String body;
  char byly[16][6];
  int ileL = 0;
  for (int i = 0; i < ileKand && ileL < 16; i++) {
    int j = 0;
    while (j < ileL && strcasecmp(byly[j], kand[i].nr)) j++;
    if (j < ileL) continue;
    strlcpy(byly[ileL++], kand[i].nr, 6);
    if (body.length()) body += '&';
    body += "busList%5B%5D%5B%5D=";
    for (const char* c = kand[i].nr; *c; c++) body += (char)tolower(*c);
  }
  if (!ileL) return;

  BearSSL::WiFiClientSecure cli;
  cli.setInsecure();
  if (mfln < 0) mfln = cli.probeMaxFragmentLength("mpk.wroc.pl", 443, 1024) ? 1 : 0;
  if (mfln) cli.setBufferSizes(1024, 512);

  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(8000);
  if (!http.begin(cli, "https://mpk.wroc.pl/bus_position")) {
    strlcpy(statusGps, "blad polaczenia", sizeof(statusGps));
    return;
  }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  int kod = http.POST(body);
  if (kod != 200) {
    snprintf(statusGps, sizeof(statusGps), "HTTP %d", kod);
    http.end();
    return;
  }

  JsonDocument filtr;
  filtr[0]["name"] = true;
  filtr[0]["x"] = true;
  filtr[0]["y"] = true;
  filtr[0]["k"] = true;
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filtr));
  http.end();
  if (e) {
    snprintf(statusGps, sizeof(statusGps), "JSON: %s", e.c_str());
    return;
  }

  aktualizujPojazdy(doc.as<JsonArray>(), teraz);
  doc.clear();
  policzEta(teraz);
  gpsOk = teraz;
  snprintf(statusGps, sizeof(statusGps), "%d pojazdow, %d dopasowan", ilePoj, ileEta);
}

void aktualizujPojazdy(JsonArray arr, time_t teraz) {
  for (JsonObject v : arr) {
    uint32_t k = v["k"] | 0UL;
    float lat = v["x"] | 0.0f, lon = v["y"] | 0.0f;   // x = szerokosc, y = dlugosc
    char nm[6];
    if (v["name"].is<const char*>()) strlcpy(nm, v["name"].as<const char*>(), sizeof(nm));
    else snprintf(nm, sizeof(nm), "%ld", (long)(v["name"] | 0L));

    int i = 0;
    while (i < ilePoj && poj[i].k != k) i++;
    if (i == ilePoj) {
      if (ilePoj == MAX_POJ) continue;
      ilePoj++;
      poj[i].k = k;
      poj[i].linia[0] = 0;
    }
    Pojazd& p = poj[i];
    if (strcasecmp(p.linia, nm)) {                     // nowy albo zmienil linie
      strlcpy(p.linia, nm, sizeof(p.linia));
      p.lat = lat;
      p.lon = lon;
      p.maPoprz = false;
    } else {
      float dy = (lat - p.lat) * 110540, dx = (lon - p.lon) * 70000;
      if (dx * dx + dy * dy > 30 * 30) {               // ruszyl sie - znamy kierunek
        p.plat = p.lat;
        p.plon = p.lon;
        p.maPoprz = true;
        p.lat = lat;
        p.lon = lon;
      }
    }
    p.widziany = teraz;
  }
  int j = 0;
  for (int i = 0; i < ilePoj; i++) if (teraz - poj[i].widziany <= 60) poj[j++] = poj[i];
  ilePoj = j;
}

// najblizszy punkt lamanej: zwraca odleglosc [m], ustawia odcinek i ulamek
float rzut(float x, float y, int n, const int32_t* px, const int32_t* py, int& seg, float& u) {
  float best = 1e9;
  seg = 0;
  u = 0;
  for (int i = 0; i + 1 < n; i++) {
    float ax = px[i], ay = py[i];
    float dx = px[i + 1] - ax, dy = py[i + 1] - ay;
    float L = dx * dx + dy * dy;
    float t = L > 0 ? ((x - ax) * dx + (y - ay) * dy) / L : 0;
    t = constrain(t, 0.0f, 1.0f);
    float ex = ax + t * dx - x, ey = ay + t * dy - y;
    float d = sqrtf(ex * ex + ey * ey);
    if (d < best) {
      best = d;
      seg = i;
      u = t;
    }
  }
  return best;
}

void policzEta(time_t teraz) {
  ileEta = 0;
  char buf[512];
  char* p[6 + 3 * MAX_PKT];
  int32_t px[MAX_PKT], py[MAX_PKT], dt[MAX_PKT];

  for (uint8_t s = 0; s < cfg.ileSlupkow && ileEta < MAX_ETA; s++) {
    char sc[32];
    sciezka(s, sc, sizeof(sc));
    File f = LittleFS.open(sc, "r");
    if (!f) continue;
    float lat0 = 0, lon0 = 0, kx = 70000, ky = 110540;

    while (f.available() && ileEta < MAX_ETA) {
      czytajLinie(f, buf, sizeof(buf));
      if (buf[0] == 'D') break;
      if (buf[0] == 'O') {
        podziel(buf, p, 3);
        lat0 = atof(p[1]);
        lon0 = atof(p[2]);
        kx = 111320 * cos(lat0 * DEG_TO_RAD);
        continue;
      }
      if (buf[0] != 'P') continue;

      int n = podziel(buf, p, 6 + 3 * MAX_PKT);
      if (n < 6) continue;
      const char* nr = p[2];
      bool ktos = false;                               // czy jest jakis pojazd tej linii
      for (int v = 0; v < ilePoj; v++) if (poj[v].maPoprz && !strcasecmp(poj[v].linia, nr)) ktos = true;
      if (!ktos) continue;

      int wz = atoi(p[1]), nasz = atoi(p[4]), np = atoi(p[5]);
      if (np < 2 || np > MAX_PKT || n < 6 + 3 * np) continue;
      for (int i = 0; i < np; i++) {
        px[i] = atol(p[6 + 3 * i]);
        py[i] = atol(p[7 + 3 * i]);
        dt[i] = atol(p[8 + 3 * i]);
      }

      for (int v = 0; v < ilePoj && ileEta < MAX_ETA; v++) {
        Pojazd& q = poj[v];
        if (!q.maPoprz || strcasecmp(q.linia, nr)) continue;
        int seg, seg0;
        float u, u0;
        float d = rzut((q.lon - lon0) * kx, (q.lat - lat0) * ky, np, px, py, seg, u);
        if (d > 150) continue;                         // poza trasa
        rzut((q.plon - lon0) * kx, (q.plat - lat0) * ky, np, px, py, seg0, u0);
        if (seg + u <= seg0 + u0) continue;            // jedzie w druga strone
        float dtTeraz = dt[seg] + u * (dt[seg + 1] - dt[seg]);
        Eta& e = eta[ileEta++];
        e.kiedy = teraz - (time_t)dtTeraz;
        e.k = q.k;
        e.slupek = s;
        e.wzorzec = wz;
        e.minal = seg + u > nasz + 0.05f;
      }
    }
    f.close();
  }
}
