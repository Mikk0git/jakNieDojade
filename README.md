# jakNieDojade

Tablica odjazdów MPK Wrocław na ESP8266 i matrycy LED MAX7219 (128×8). Nie potrzebuje własnego serwera.

## Jak to działa

```
GitHub Actions (co noc)                  ESP8266
  tools/build_data.py                      ├─ pobiera plik(i) wybranych słupków (raz na dobę, cache w LittleFS)
  GTFS Otwarty Wrocław ──► GitHub Pages ──►├─ czas z NTP, liczy kalendarz i najbliższe odjazdy
  (stops.json, s/<słupek>.txt)             ├─ co ~20 s pobiera pozycje GPS z mpk.wroc.pl i liczy opóźnienia
                                           └─ strona konfiguracji: http://tablica.local
```

- `tools/build_data.py` wycina z GTFS (68 MB) mały plik dla każdego słupka (~5–50 KB): odjazdy, kalendarz i geometrię kilkunastu przystanków przed słupkiem (do dopasowania GPS).
- `.github/workflows/dane.yml` uruchamia skrypt co noc i publikuje wynik na GitHub Pages.
- `esp8266/esp/` to firmware tablicy.

## Uruchomienie

1. **GitHub Pages:** Settings → Pages → Source: **GitHub Actions**. Potem Actions → „Dane rozkladu” → Run workflow.
   Dane będą pod `https://mikk0git.github.io/jakNieDojade/`.
2. **ESP8266:**
   - skopiuj `esp8266/esp/secrets.h.example` do `secrets.h` i wpisz WiFi;
   - Arduino IDE: płytka ESP8266, *Flash Size*: **4MB (FS:2MB OTA:~1019KB)**;
   - biblioteki: **ArduinoJson 7**, **MD_MAX72XX**;
   - wgraj szkic `esp8266/esp/esp.ino`.
3. **Wybór przystanku:** tablica pokaże swój adres IP. Otwórz go (albo `http://tablica.local`), wyszukaj przystanek, wybierz 1–4 słupki (kierunki), opcjonalnie filtr linii, i zapisz.

## Lokalnie

```sh
python3 tools/build_data.py                # pobiera aktualny GTFS
python3 tools/build_data.py --zip GTFS.zip # z pliku
```

Oznaczenia na tablicy: `5 min` – czas z GPS, `~5 min` – z rozkładu.
