// Rozklad z plikow /s_<slupek>.txt w LittleFS (format: tools/build_data.py)

int podziel(char* s, char** pola, int max) {
  int n = 0;
  pola[n++] = s;
  while (*s && n < max) {
    if (*s == ',') {
      *s = 0;
      pola[n++] = s + 1;
    }
    s++;
  }
  return n;
}

int czytajLinie(File& f, char* buf, int rozmiar) {
  int n = f.readBytesUntil('\n', buf, rozmiar - 1);
  if (n > 0 && buf[n - 1] == '\r') n--;
  buf[n] = 0;
  return n;
}

void sciezka(uint8_t s, char* out, size_t n) {
  snprintf(out, n, "/s_%s.txt", cfg.slupki[s]);
}

bool daneSa() {
  char p[32];
  for (uint8_t s = 0; s < cfg.ileSlupkow; s++) {
    sciezka(s, p, sizeof(p));
    if (!LittleFS.exists(p)) return false;
  }
  return true;
}

// polnoc dnia teraz+d wg GTFS ("poludnie minus 12h", poprawne przy zmianie czasu)
time_t polnoc(time_t teraz, int d) {
  struct tm tm;
  localtime_r(&teraz, &tm);
  tm.tm_mday += d;
  tm.tm_hour = 12;
  tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm) - 12 * 3600;
}

void dodajUsluge(char** p, int n) {          // C,id,dni,od,do
  if (n < 5 || ileUslug >= MAX_USLUG) return;
  for (int i = 0; i < ileUslug; i++) if (!strcmp(uslugi[i].id, p[1])) return;
  Usluga& u = uslugi[ileUslug++];
  strlcpy(u.id, p[1], sizeof(u.id));
  u.dni = 0;
  for (int i = 0; i < 7 && p[2][i]; i++) if (p[2][i] == '1') u.dni |= 1 << i;
  u.od = strtoul(p[3], nullptr, 10);
  u.doD = strtoul(p[4], nullptr, 10);
}

void dodajWyjatek(char** p, int n) {         // E,id,data,typ
  if (n < 4 || ileWyj >= MAX_WYJ) return;
  uint32_t data = strtoul(p[2], nullptr, 10);
  for (int i = 0; i < ileWyj; i++) if (wyj[i].data == data && !strcmp(wyj[i].id, p[1])) return;
  Wyjatek& w = wyj[ileWyj++];
  strlcpy(w.id, p[1], sizeof(w.id));
  w.data = data;
  w.typ = atoi(p[3]);
}

bool aktywna(const char* id, time_t pol) {
  time_t poludnie = pol + 12 * 3600;
  struct tm tm;
  localtime_r(&poludnie, &tm);
  uint32_t data = (tm.tm_year + 1900) * 10000UL + (tm.tm_mon + 1) * 100 + tm.tm_mday;
  int dzien = (tm.tm_wday + 6) % 7;          // 0 = poniedzialek
  bool a = false;
  for (int i = 0; i < ileUslug; i++) {
    Usluga& u = uslugi[i];
    if (!strcmp(u.id, id) && data >= u.od && data <= u.doD && (u.dni >> dzien & 1)) a = true;
  }
  for (int i = 0; i < ileWyj; i++) {
    if (wyj[i].data == data && !strcmp(wyj[i].id, id)) a = wyj[i].typ == 1;
  }
  return a;
}

bool pasujeLinia(const char* nr) {
  if (!cfg.linie[0]) return true;
  char kopia[sizeof(cfg.linie)];
  strlcpy(kopia, cfg.linie, sizeof(kopia));
  for (char* t = strtok(kopia, ", ;"); t; t = strtok(nullptr, ", ;")) {
    if (!strcasecmp(t, nr)) return true;
  }
  return false;
}

void dodajKandydata(time_t plan, uint8_t s, uint16_t wz, const char* nr) {
  if (ileKand == MAX_KAND && plan >= kand[MAX_KAND - 1].plan) return;
  int i = ileKand < MAX_KAND ? ileKand++ : MAX_KAND - 1;
  while (i > 0 && kand[i - 1].plan > plan) {
    kand[i] = kand[i - 1];
    i--;
  }
  Kandydat& k = kand[i];
  k.plan = k.pred = plan;
  k.slupek = s;
  k.wzorzec = wz;
  k.eta = -1;
  strlcpy(k.nr, nr, sizeof(k.nr));
}

// planowe odjazdy z okna [teraz-20 min, teraz+3 h] ze wszystkich wybranych slupkow
void zbierzKandydatow(time_t teraz) {
  ileKand = ileUslug = ileWyj = 0;
  time_t pol[3];
  for (int d = 0; d < 3; d++) pol[d] = polnoc(teraz, d - 1);   // wczoraj (kursy 24:00+), dzis, jutro

  char buf[512];
  char* p[8];
  for (uint8_t s = 0; s < cfg.ileSlupkow; s++) {
    char sc[32];
    sciezka(s, sc, sizeof(sc));
    File f = LittleFS.open(sc, "r");
    if (!f) continue;

    char cId[MAX_USLUG][10];     // pamiec podreczna: usluga -> maska aktywnych dni
    uint8_t cMaska[MAX_USLUG];
    int ileC = 0;

    while (f.available()) {
      czytajLinie(f, buf, sizeof(buf));
      char typ = buf[0];
      if (typ == 'P') continue;
      int n = podziel(buf, p, 8);
      if (typ == 'C') dodajUsluge(p, n);
      else if (typ == 'E') dodajWyjatek(p, n);
      else if (typ == 'D' && n >= 5) {
        if (!pasujeLinia(p[4])) continue;
        int c = 0;
        while (c < ileC && strcmp(cId[c], p[2])) c++;
        if (c == ileC) {
          if (ileC == MAX_USLUG) continue;
          strlcpy(cId[c], p[2], sizeof(cId[c]));
          cMaska[c] = 0;
          for (int d = 0; d < 3; d++) if (aktywna(p[2], pol[d])) cMaska[c] |= 1 << d;
          ileC++;
        }
        long sek = atol(p[1]);
        for (int d = 0; d < 3; d++) {
          if (!(cMaska[c] >> d & 1)) continue;
          time_t plan = pol[d] + sek;
          if (plan >= teraz - 1200 && plan <= teraz + 3 * 3600) dodajKandydata(plan, s, atoi(p[3]), p[4]);
        }
      }
    }
    f.close();
  }
}

// laczy planowe odjazdy z pozycjami GPS i wybiera MAX_ODJ najblizszych
void wybierzOdjazdy(time_t teraz) {
  // zachlannie: najpierw pary o najmniejszej roznicy plan <-> GPS
  bool zajety[MAX_ETA] = {false};
  for (;;) {
    int bi = -1, bj = -1;
    long best = 1L << 30;
    for (int i = 0; i < ileKand; i++) {
      if (kand[i].eta >= 0) continue;
      for (int j = 0; j < ileEta; j++) {
        if (zajety[j] || eta[j].slupek != kand[i].slupek || eta[j].wzorzec != kand[i].wzorzec) continue;
        long r = (long)(eta[j].kiedy - kand[i].plan);
        if (r < -300 || r > 1200) continue;     // od 5 min przed do 20 min opoznienia
        if (labs(r) < best) {
          best = labs(r);
          bi = i;
          bj = j;
        }
      }
    }
    if (bi < 0) break;
    kand[bi].eta = bj;
    for (int j = 0; j < ileEta; j++) {          // jeden pojazd = jeden kurs na slupku
      if (eta[j].k == eta[bj].k && eta[j].slupek == eta[bj].slupek) zajety[j] = true;
    }
  }

  bool uzyty[MAX_KAND];
  for (int i = 0; i < ileKand; i++) {
    Kandydat& k = kand[i];
    uzyty[i] = true;                            // true = odrzucony / juz wybrany
    if (k.eta >= 0) {
      if (eta[k.eta].minal) continue;           // pojazd juz minal przystanek
      k.pred = eta[k.eta].kiedy;
      if (k.pred < teraz) k.pred = teraz;
    } else {
      k.pred = k.plan;
      if (k.pred < teraz) continue;
    }
    uzyty[i] = false;
  }

  ile = 0;
  while (ile < MAX_ODJ) {
    int b = -1;
    for (int i = 0; i < ileKand; i++) {
      if (!uzyty[i] && (b < 0 || kand[i].pred < kand[b].pred)) b = i;
    }
    if (b < 0) break;
    uzyty[b] = true;
    Kandydat& k = kand[b];
    Odjazd& d = lista[ile++];
    strlcpy(d.nr, k.nr, sizeof(d.nr));
    d.kierunek[0] = 0;
    d.slupek = k.slupek;
    d.wzorzec = k.wzorzec;

    bool zywo = k.eta >= 0;
    long za = (long)(k.pred - teraz) / 60;
    if (za > 99) {
      struct tm tm;
      localtime_r(&k.pred, &tm);
      strftime(d.czas, sizeof(d.czas), "%H:%M", &tm);
    } else if (za <= 0) {
      strlcpy(d.czas, "teraz", sizeof(d.czas));
    } else {
      snprintf(d.czas, sizeof(d.czas), "%s%ld min", zywo ? "" : "~", za);
    }
  }
  uzupelnijKierunki();
}

// kierunki bierzemy z linii P dopiero dla wybranych odjazdow (oszczednosc RAM)
void uzupelnijKierunki() {
  char buf[512];
  char* p[8];
  for (uint8_t s = 0; s < cfg.ileSlupkow; s++) {
    bool potrzebny = false;
    for (int i = 0; i < ile; i++) if (lista[i].slupek == s) potrzebny = true;
    if (!potrzebny) continue;

    char sc[32];
    sciezka(s, sc, sizeof(sc));
    File f = LittleFS.open(sc, "r");
    if (!f) continue;
    while (f.available()) {
      czytajLinie(f, buf, sizeof(buf));
      if (buf[0] == 'D') break;
      if (buf[0] != 'P') continue;
      if (podziel(buf, p, 5) < 5) continue;
      int wz = atoi(p[1]);
      for (int i = 0; i < ile; i++) {
        if (lista[i].slupek == s && lista[i].wzorzec == wz) strlcpy(lista[i].kierunek, p[3], sizeof(lista[i].kierunek));
      }
    }
    f.close();
  }
}
