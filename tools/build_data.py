#!/usr/bin/env python3
"""Buduje pliki danych dla tablicy ESP8266 z GTFS MPK Wrocław.

Wynik (katalog --out, domyślnie public/), publikowany na GitHub Pages:
  stops.json    lista słupków do wyszukiwarki na stronie konfiguracji ESP
  s/<id>.txt    rozkład jednego słupka w prostym formacie tekstowym
  meta.json     data wygenerowania

Format s/<id>.txt (pola po przecinku, jedna rzecz na linię):
  V,1                                   wersja formatu
  N,<nazwa>                             nazwa przystanku (bez polskich znaków)
  O,<lat>,<lon>                         początek lokalnego układu współrzędnych
  C,<service>,<pnwtscpn 0/1>,<od>,<do>  kalendarz (calendar.txt)
  E,<service>,<data>,<typ>              wyjątki (calendar_dates.txt)
  P,<nr>,<linia>,<kierunek>,<nasz>,<n>,x,y,dt,...
        wzorzec kursu: n punktów (przystanki przed naszym, nasz i następny),
        x/y w metrach względem O, dt = sekundy względem odjazdu z naszego słupka
  D,<sekundy od północy>,<service>,<nr wzorca>,<linia>   odjazd, posortowane

Użycie:
  python3 tools/build_data.py                    # pobiera GTFS z Otwartego Wrocławia
  python3 tools/build_data.py --zip plik.zip     # z lokalnego pliku
"""
import argparse, csv, io, json, re, shutil, statistics, unicodedata, urllib.request, zipfile
from collections import Counter, defaultdict
from datetime import datetime, timezone
from math import cos, radians
from pathlib import Path

GTFS_LIST_URL = "https://open-data.cui.wroclaw.pl/hdb/ft/6/"
BASE_URL = "https://open-data.cui.wroclaw.pl"
OKNO = 15  # ile przystanków przed naszym trafia do geometrii (dopasowanie GPS)
DNI = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]
UA = {"User-Agent": "jakNieDojade-builder"}


def znajdz_aktualny_gtfs():
    req = urllib.request.Request(GTFS_LIST_URL, headers=UA)
    with urllib.request.urlopen(req, timeout=60) as r:
        html = r.read().decode("utf-8", "ignore")
    wiersze = re.findall(r"<tr>(.*?)</tr>", html, re.S)
    dzis = datetime.now(timezone.utc).strftime("%Y%m%d")
    kand = []
    for w in wiersze:
        if "<td>zip</td>" not in w:
            continue
        m_n = re.search(r"OtwartyWroclaw_rozklad_jazdy_GTFS_(\d{2})(\d{2})(\d{4})", w)
        m_u = re.search(r'href="(/hdb/download/(\d+)/)"', w)
        if m_n and m_u:
            d, m, y = m_n.groups()
            kand.append((f"{y}{m}{d}", int(m_u.group(2)), BASE_URL + m_u.group(1)))
    if not kand:
        raise RuntimeError(f"Nie znaleziono pliku GTFS na {GTFS_LIST_URL}")
    aktualne = [k for k in kand if k[0] <= dzis] or kand
    wybrany = max(aktualne)
    print(f"Wybrany GTFS: {wybrany[0]} ({wybrany[2]})")
    return wybrany[2]


def ascii(s):
    s = s.replace("ł", "l").replace("Ł", "L")
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    return " ".join(s.replace(",", " ").split())


def czytaj(z, nazwa):
    if nazwa not in z.namelist():
        return
    with z.open(nazwa) as f:
        yield from csv.DictReader(io.TextIOWrapper(f, "utf-8-sig"))


def klucz_linii(nr):
    return (not nr.isdigit(), int(nr) if nr.isdigit() else 0, nr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zip", help="lokalny plik GTFS zamiast pobierania")
    ap.add_argument("--url", help="bezpośredni URL pliku ZIP (domyślnie najnowszy z open-data.cui.wroclaw.pl)")
    ap.add_argument("--out", default="public")
    a = ap.parse_args()

    if a.zip:
        dane = Path(a.zip).read_bytes()
    else:
        url = a.url or znajdz_aktualny_gtfs()
        req = urllib.request.Request(url, headers=UA)
        with urllib.request.urlopen(req, timeout=180) as r:
            dane = r.read()
    z = zipfile.ZipFile(io.BytesIO(dane))

    stops = {r["stop_id"]: r for r in czytaj(z, "stops.txt")}
    linie = {r["route_id"]: r["route_short_name"].strip() for r in czytaj(z, "routes.txt")}
    kursy = {r["trip_id"]: r for r in czytaj(z, "trips.txt")}
    kalendarz = list(czytaj(z, "calendar.txt"))
    wyjatki = list(czytaj(z, "calendar_dates.txt"))

    trasy = defaultdict(list)  # trip_id -> [(nr, sekundy, stop_id, pickup_type)]
    for r in czytaj(z, "stop_times.txt"):
        t = r["departure_time"] or r["arrival_time"]
        if not t:
            continue
        h, m, s = map(int, t.split(":"))
        trasy[r["trip_id"]].append(
            (int(r["stop_sequence"]), h * 3600 + m * 60 + s, r["stop_id"], r.get("pickup_type") or "0"))

    kanon = {}
    wzorce = defaultdict(lambda: defaultdict(list))  # stop -> klucz -> [offsety]
    odjazdy = defaultdict(list)                       # stop -> [(sek, service, klucz)]
    for tid, t in trasy.items():
        k = kursy.get(tid)
        if not k or len(t) < 2:
            continue
        t.sort()
        nr = linie.get(k["route_id"], "?")
        kier = ascii(k.get("trip_headsign", ""))
        for i in range(len(t) - 1):  # z ostatniego przystanku się nie odjeżdża
            _, sek, sid, pickup = t[i]
            if pickup == "1" or sid not in stops:
                continue
            p = max(0, i - OKNO)
            okno = t[p:i + 2]
            klucz = (nr, kier, tuple(x[2] for x in okno), i - p)
            klucz = kanon.setdefault(klucz, klucz)
            wzorce[sid][klucz].append(tuple(x[1] - sek for x in okno))
            odjazdy[sid].append((sek, k["service_id"], klucz))

    out = Path(a.out)
    shutil.rmtree(out, ignore_errors=True)
    (out / "s").mkdir(parents=True)

    indeks = []
    for sid, lista in odjazdy.items():
        s = stops[sid]
        lat0, lon0 = float(s["stop_lat"]), float(s["stop_lon"])
        klat, klon = 110540, 111320 * cos(radians(lat0))
        klucze = sorted(wzorce[sid], key=lambda k: (klucz_linii(k[0]), k[1], k[2]))
        nr_wz = {k: i for i, k in enumerate(klucze)}
        uslugi = {x[1] for x in lista}

        w = ["V,1", f"N,{ascii(s['stop_name'])}", f"O,{lat0:.6f},{lon0:.6f}"]
        for r in kalendarz:
            if r["service_id"] in uslugi:
                dni = "".join(r[d] for d in DNI)
                w.append(f"C,{r['service_id']},{dni},{r['start_date']},{r['end_date']}")
        for r in wyjatki:
            if r["service_id"] in uslugi:
                w.append(f"E,{r['service_id']},{r['date']},{r['exception_type']}")
        for i, k in enumerate(klucze):
            nr, kier, ids, nasz = k
            med = [int(statistics.median(c)) for c in zip(*wzorce[sid][k])]
            pkt = []
            for st, dt in zip(ids, med):
                q = stops[st]
                pkt += [round((float(q["stop_lon"]) - lon0) * klon),
                        round((float(q["stop_lat"]) - lat0) * klat), dt]
            w.append(",".join(map(str, ["P", i, nr, kier, nasz, len(ids), *pkt])))
        for sek, usl, k in sorted(lista, key=lambda x: (x[0], klucz_linii(x[2][0]))):
            w.append(f"D,{sek},{usl},{nr_wz[k]},{k[0]}")
        (out / "s" / f"{sid}.txt").write_text("\n".join(w) + "\n", encoding="ascii")

        kier = Counter(k[1] for _, _, k in lista).most_common(3)
        indeks.append({
            "i": sid,
            "n": s["stop_name"],
            "c": s.get("stop_code", ""),
            "l": sorted({k[0] for k in klucze}, key=klucz_linii),
            "k": [k for k, _ in kier],
        })

    indeks.sort(key=lambda x: (x["n"], x["c"]))
    (out / "stops.json").write_text(json.dumps(indeks, ensure_ascii=False, separators=(",", ":")),
                                    encoding="utf-8")
    meta = {"wygenerowano": datetime.now(timezone.utc).isoformat(timespec="seconds"),
            "slupkow": len(indeks),
            "kalendarz": [(r["start_date"], r["end_date"]) for r in kalendarz]}
    (out / "meta.json").write_text(json.dumps(meta), encoding="utf-8")
    (out / ".nojekyll").write_text("")
    (out / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>jakNieDojade - dane</title>"
        "<p>Dane rozkładu MPK Wrocław dla tablicy ESP8266. "
        "<a href=stops.json>stops.json</a> · <a href=meta.json>meta.json</a></p>",
        encoding="utf-8")
    print(f"Słupków: {len(indeks)}, wzorców: {len(kanon)}, wynik w {out}/")


if __name__ == "__main__":
    main()
