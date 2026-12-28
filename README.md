# jakNieDojade

Serverless MPK Wrocław departure board running on an ESP8266 and a MAX7219 LED matrix (128×8). The board UI and LED display operate in Polish.


<p>
  <img src="https://static2.klipy.com/ii/4e7bea9f7a3371424e6c16ebc93252fe/32/d4/xvSIRxYsKEs55oC9Irr.gif" alt="MPK" height="260" />
  <img src="https://static2.klipy.com/ii/806058dc2bb1252215f5013346b7dd2c/2a/97/jbozdRFdvzkvTPG2a.gif" alt="Wrocław" height="260" />
</p>

## How it works

```
GitHub Actions (nightly)                 ESP8266
  tools/build_data.py                      ├─ downloads selected stop files daily (cached in LittleFS)
  Open Data Wrocław GTFS ─► GitHub Pages ─►├─ syncs clock via NTP, evaluates calendar & upcoming departures
  (stops.json, s/<stop>.txt)               ├─ polls live GPS from mpk.wroc.pl every ~20 s to estimate delays
                                           └─ built-in web UI: http://tablica.local
```

- `tools/build_data.py` extracts a compact file for each stop post (~5–50 KB) from the full GTFS archive (~68 MB): departures, calendar rules, and coordinates of preceding stops for GPS matching.
- `.github/workflows/build-data.yml` runs the builder nightly and publishes the output to GitHub Pages.
- `esp8266/esp/` contains the ESP8266 firmware.

## Setup

1. **GitHub Pages:** in repository **Settings → Pages**, set **Source** to **GitHub Actions**. Then run the **Build schedule data** workflow in the **Actions** tab (or push to `main`).
   Data is served from `https://mikk0git.github.io/jakNieDojade/`.
2. **ESP8266:**
   - copy `esp8266/esp/secrets.h.example` to `secrets.h` (you can leave Wi-Fi empty and configure it later via the AP portal, or pre-fill it here);
   - in Arduino IDE: select your ESP8266 board and set **Flash Size** to **4MB (FS:2MB OTA:~1019KB)**;
   - install libraries: **ArduinoJson 7** and **MD_MAX72XX**;
   - upload `esp8266/esp/esp.ino`.
3. **Wi-Fi setup (AP mode):** if no Wi-Fi is configured or the saved network is unreachable for 15 s, the board starts an open access point **`Tablica-MPK`** (`192.168.4.1`) with a captive portal where you can scan and pick a Wi-Fi network. If no client connects to the AP for 5 minutes, it automatically restarts to retry the saved network.
4. **Selecting stops:** once connected, the board displays its IP address. Open it (or `http://tablica.local`), search for a stop, pick 1–8 stop posts (directions), optionally filter by line numbers, and save. You can also change Wi-Fi credentials anytime from the same page.

## Running the data builder locally

```sh
python3 tools/build_data.py                # downloads latest GTFS from Open Data Wrocław
python3 tools/build_data.py --zip GTFS.zip # builds from a local zip file
```

Display notation: `5 min` = live GPS estimate, `~5 min` = scheduled time.
