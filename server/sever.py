"""Odjazdy MPK Wrocław wg rozkładu (GTFS) z opóźnieniami z GPS.
 
pip install fastapi uvicorn tzdata
python3 -m uvicorn gowno:app
http://127.0.0.1:8000/odjazdy?przystanek=rynek&linia=4
"""
import csv, io, json, threading, time, zipfile
from math import hypot
from urllib.parse import urlencode
from urllib.request import urlopen
from collections import defaultdict
from datetime import datetime, timedelta
from zoneinfo import ZoneInfo
from fastapi import FastAPI, HTTPException
import truststore
truststore.inject_into_ssl()
 
TZ = ZoneInfo("Europe/Warsaw")
DNI = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]
 
def czytaj(z, nazwa):
    if nazwa not in z.namelist():
        return
    with z.open(nazwa) as f:
        yield from csv.DictReader(io.TextIOWrapper(f, "utf-8-sig"))
 
with zipfile.ZipFile("../OtwartyWroclaw_rozklad_jazdy_GTFS_22122026.zip") as z:
    stops = list(czytaj(z, "stops.txt"))
    przystanki = {r["stop_id"]: r["stop_name"] for r in stops}
    wsp = {r["stop_id"]: (float(r["stop_lat"]), float(r["stop_lon"])) for r in stops}
    linie = {r["route_id"]: r["route_short_name"] for r in czytaj(z, "routes.txt")}
    kursy = {r["trip_id"]: r for r in czytaj(z, "trips.txt")}
    kalendarz = list(czytaj(z, "calendar.txt"))
    wyjatki = list(czytaj(z, "calendar_dates.txt"))
    trasy = defaultdict(list)  # trip_id -> [(nr, sekundy, stop_id)]
    for r in czytaj(z, "stop_times.txt"):
        if r["departure_time"]:
            h, m, s = map(int, r["departure_time"].split(":"))
            trasy[r["trip_id"]].append((int(r["stop_sequence"]), h * 3600 + m * 60 + s, r["stop_id"]))
 
odjazdy_wg_przystanku = defaultdict(list)
for tid, t in trasy.items():
    t.sort()
    for i, (_, sek, sid) in enumerate(t):
        if i < len(t) - 1:  # z ostatniego przystanku się nie odjeżdża
            odjazdy_wg_przystanku[sid].append((sek, tid, i))
 
def aktywne_uslugi(dzien):
    d = dzien.strftime("%Y%m%d")
    uslugi = {r["service_id"] for r in kalendarz
              if r["start_date"] <= d <= r["end_date"] and r[DNI[dzien.weekday()]] == "1"}
    for r in wyjatki:
        if r["date"] == d:
            if r["exception_type"] == "1":
                uslugi.add(r["service_id"])
            else:
                uslugi.discard(r["service_id"])
    return uslugi
 
def rzut(p, a, b):
    """Zwraca (odległość w metrach od odcinka a-b, ułamek przebytej drogi)."""
    def xy(q):
        return ((q[1] - p[1]) * 70000, (q[0] - p[0]) * 111000)
    (ax, ay), (bx, by) = xy(a), xy(b)
    dx, dy = bx - ax, by - ay
    u = max(0, min(1, -(ax * dx + ay * dy) / ((dx * dx + dy * dy) or 1)))
    return hypot(ax + u * dx, ay + u * dy), u
 
pozycje = {}  # k -> (linia, poprzednia pozycja, obecna pozycja, czas odczytu)
 
def pobierz():
    nazwy = sorted(set(linie.values()))
    body = urlencode([("busList[][]", n.lower()) for n in nazwy]).encode()
    with urlopen("https://mpk.wroc.pl/bus_position", body, timeout=10) as r:
        dane = json.load(r)
    teraz = datetime.now(TZ)
    for v in dane:
        p = (float(v["x"]), float(v["y"]))  # x = szerokość, y = długość
        stary = pozycje.get(v["k"])
        linia = str(v["name"]).casefold()
        if not stary or stary[0] != linia:
            pozycje[v["k"]] = (linia, None, p, teraz)
        elif hypot((p[0] - stary[2][0]) * 111000, (p[1] - stary[2][1]) * 70000) > 30:
            pozycje[v["k"]] = (linia, stary[2], p, teraz)
        else:
            pozycje[v["k"]] = (linia, stary[1], stary[2], teraz)
    nr10 = [v for v in dane if str(v["name"]) == "10"]
    print("pojazdów:", len(dane), "| linia 10:", len(nr10),
          "| dopasowane:", len(opoznienia(teraz)))
 
def petla():
    while True:
        try:
            pobierz()
        except Exception as e:
            print("Błąd pobierania pozycji:", e)
        time.sleep(10)
 
threading.Thread(target=petla, daemon=True).start()
 
def na_trasie(p, t):
    """Najbliższe miejsce na trasie: (odległość, nr odcinka, ułamek)."""
    return min((*rzut(p, wsp[a[2]], wsp[b[2]]), i)
               for i, (a, b) in enumerate(zip(t, t[1:])))
 
def opoznienia(teraz):
    """(dzień, trip_id) -> (opóźnienie w sekundach, numer odcinka)."""
    kandydaci = []
    for przes in (-1, 0):
        dzien = teraz.date() + timedelta(days=przes)
        uslugi = aktywne_uslugi(dzien)
        t0 = (teraz - datetime(dzien.year, dzien.month, dzien.day, tzinfo=TZ)).total_seconds()
        aktywne = defaultdict(list)
        for tid, t in trasy.items():
            k = kursy[tid]
            if len(t) > 1 and k["service_id"] in uslugi and t[0][1] - 300 <= t0 <= t[-1][1] + 1200:
                aktywne[linie[k["route_id"]].casefold()].append(tid)
        for k, (linia, poprz, p, widziany) in list(pozycje.items()):
            if poprz is None or (teraz - widziany).total_seconds() > 60:
                continue
            for tid in aktywne[linia]:
                t = trasy[tid]
                d, u, i = na_trasie(p, t)
                _, u0, i0 = na_trasie(poprz, t)
                if d > 150 or i + u <= i0 + u0:  # poza trasą albo zły kierunek
                    continue
                plan = t[i][1] + u * (t[i + 1][1] - t[i][1])
                op = t0 - plan
                if -300 <= op <= 1200:
                    kandydaci.append((abs(op), k, (dzien, tid), int(op), i))
    wynik, zajete = {}, set()
    for _, k, klucz, op, i in sorted(kandydaci, key=lambda x: x[0]):
        if k not in zajete and klucz not in wynik:
            wynik[klucz] = (op, i)
            zajete.add(k)
    return wynik
 
app = FastAPI()
 
@app.get("/odjazdy")
def odjazdy(przystanek: str, linia: str | None = None, limit: int = 5):
    ids = [i for i, n in przystanki.items() if przystanek.casefold() in n.casefold()]
    if not ids:
        raise HTTPException(404, "Nie ma takiego przystanku")
    teraz = datetime.now(TZ)
    wynik = []
    live = opoznienia(teraz)
    # wczoraj: kursy nocne z godzinami 24:00+, jutro: odjazdy po północy
    for przesuniecie in (-1, 0, 1):
        dzien = teraz.date() + timedelta(days=przesuniecie)
        uslugi = aktywne_uslugi(dzien)
        polnoc = datetime(dzien.year, dzien.month, dzien.day, tzinfo=TZ)
        for sid in ids:
            for sekundy, tid, nr_przyst in odjazdy_wg_przystanku.get(sid, []):
                kurs = kursy[tid]
                nr = linie[kurs["route_id"]]
                if kurs["service_id"] not in uslugi or (linia and nr.casefold() != linia.casefold()):
                    continue
                plan = polnoc + timedelta(seconds=sekundy)
                gps = live.get((dzien, tid))
                if gps and gps[1] >= nr_przyst:  # już minął ten przystanek
                    continue
                czas = plan + timedelta(seconds=gps[0]) if gps else plan
                if czas >= teraz:
                    wynik.append({
                        "linia": nr,
                        "przystanek": przystanki[sid],
                        "slupek": sid,
                        "kierunek": kurs.get("trip_headsign", ""),
                        "rozklad": plan.strftime("%H:%M"),
                        "za_minut": int((czas - teraz).total_seconds() // 60),
                        "opoznienie_min": round(gps[0] / 60) if gps else None,
                        "przewidywana": czas.strftime("%H:%M"),
                        "na_zywo": gps is not None,
                    })
    return sorted(wynik, key=lambda x: x["za_minut"])[:limit]
 