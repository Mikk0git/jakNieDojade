#!/usr/bin/env python3
"""Builds compact transit schedule files for the ESP8266 board from MPK Wroclaw GTFS.

Output (--out directory, default: public/), published to GitHub Pages:
  stops.json    list of stop posts for the ESP web configuration search
  s/<id>.txt    schedule for a single stop post in a compact text format
  meta.json     build metadata (timestamp, stop count, calendar range)

Format of s/<id>.txt (comma-separated fields, one record per line):
  V,1                                         format version
  N,<name>                                    stop name (ASCII, diacritics stripped)
  O,<lat>,<lon>                               local coordinate system origin
  C,<service>,<mon..sun 0/1>,<start>,<end>    calendar rule (calendar.txt)
  E,<service>,<date>,<type>                   calendar exception (calendar_dates.txt)
  P,<idx>,<line>,<headsign>,<our_idx>,<n>,x,y,dt,...
        trip pattern: n points (stops before ours, ours, and the next stop),
        x/y in meters relative to O, dt = seconds relative to departure from our stop
  D,<seconds_since_midnight>,<service>,<pattern_idx>,<line>   sorted departures

Usage:
  python3 tools/build_data.py                    # fetches latest GTFS from Open Data Wroclaw
  python3 tools/build_data.py --zip file.zip     # builds from a local GTFS zip
"""
import argparse, csv, io, json, re, shutil, statistics, unicodedata, urllib.request, zipfile
from collections import Counter, defaultdict
from datetime import datetime, timezone
from math import cos, radians
from pathlib import Path

GTFS_LIST_URL = "https://open-data.cui.wroclaw.pl/hdb/ft/6/"
BASE_URL = "https://open-data.cui.wroclaw.pl"
WINDOW = 15  # number of preceding stops included in geometry for GPS matching
DAYS = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"]
USER_AGENT = {"User-Agent": "jakNieDojade-builder"}


def find_latest_gtfs():
    req = urllib.request.Request(GTFS_LIST_URL, headers=USER_AGENT)
    with urllib.request.urlopen(req, timeout=60) as r:
        html = r.read().decode("utf-8", "ignore")
    rows = re.findall(r"<tr>(.*?)</tr>", html, re.S)
    today = datetime.now(timezone.utc).strftime("%Y%m%d")
    candidates = []
    for row in rows:
        if "<td>zip</td>" not in row:
            continue
        m_name = re.search(r"OtwartyWroclaw_rozklad_jazdy_GTFS_(\d{2})(\d{2})(\d{4})", row)
        m_url = re.search(r'href="(/hdb/download/(\d+)/)"', row)
        if m_name and m_url:
            d, m, y = m_name.groups()
            candidates.append((f"{y}{m}{d}", int(m_url.group(2)), BASE_URL + m_url.group(1)))
    if not candidates:
        raise RuntimeError(f"No GTFS zip file found at {GTFS_LIST_URL}")
    active = [c for c in candidates if c[0] <= today] or candidates
    selected = max(active)
    print(f"Selected GTFS: {selected[0]} ({selected[2]})")
    return selected[2]


def to_ascii(s):
    s = s.replace("ł", "l").replace("Ł", "L")
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()
    return " ".join(s.replace(",", " ").split())


def read_csv(z, filename):
    if filename not in z.namelist():
        return
    with z.open(filename) as f:
        yield from csv.DictReader(io.TextIOWrapper(f, "utf-8-sig"))


def line_sort_key(line):
    return (not line.isdigit(), int(line) if line.isdigit() else 0, line)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--zip", help="local GTFS zip file instead of downloading")
    ap.add_argument("--url", help="direct GTFS zip URL (defaults to latest from open-data.cui.wroclaw.pl)")
    ap.add_argument("--out", default="public", help="output directory (default: public)")
    args = ap.parse_args()

    if args.zip:
        raw = Path(args.zip).read_bytes()
    else:
        url = args.url or find_latest_gtfs()
        req = urllib.request.Request(url, headers=USER_AGENT)
        with urllib.request.urlopen(req, timeout=180) as r:
            raw = r.read()
    z = zipfile.ZipFile(io.BytesIO(raw))

    stops = {r["stop_id"]: r for r in read_csv(z, "stops.txt")}
    routes = {r["route_id"]: r["route_short_name"].strip() for r in read_csv(z, "routes.txt")}
    trips = {r["trip_id"]: r for r in read_csv(z, "trips.txt")}
    calendar = list(read_csv(z, "calendar.txt"))
    exceptions = list(read_csv(z, "calendar_dates.txt"))

    trip_stops = defaultdict(list)  # trip_id -> [(seq, seconds, stop_id, pickup_type)]
    for r in read_csv(z, "stop_times.txt"):
        t = r["departure_time"] or r["arrival_time"]
        if not t:
            continue
        h, m, s = map(int, t.split(":"))
        trip_stops[r["trip_id"]].append(
            (int(r["stop_sequence"]), h * 3600 + m * 60 + s, r["stop_id"], r.get("pickup_type") or "0"))

    canonical = {}
    patterns = defaultdict(lambda: defaultdict(list))  # stop_id -> key -> [time_offsets]
    departures = defaultdict(list)                     # stop_id -> [(sec, service_id, key)]
    for tid, seq in trip_stops.items():
        trip = trips.get(tid)
        if not trip or len(seq) < 2:
            continue
        seq.sort()
        line = routes.get(trip["route_id"], "?")
        headsign = to_ascii(trip.get("trip_headsign", ""))
        for i in range(len(seq) - 1):  # passengers cannot board at the final stop
            _, sec, sid, pickup = seq[i]
            if pickup == "1" or sid not in stops:
                continue
            start_idx = max(0, i - WINDOW)
            window = seq[start_idx:i + 2]
            key = (line, headsign, tuple(x[2] for x in window), i - start_idx)
            key = canonical.setdefault(key, key)
            patterns[sid][key].append(tuple(x[1] - sec for x in window))
            departures[sid].append((sec, trip["service_id"], key))

    out = Path(args.out)
    shutil.rmtree(out, ignore_errors=True)
    (out / "s").mkdir(parents=True)

    index = []
    for sid, dep_list in departures.items():
        stop = stops[sid]
        lat0, lon0 = float(stop["stop_lat"]), float(stop["stop_lon"])
        klat, klon = 110540, 111320 * cos(radians(lat0))
        keys = sorted(patterns[sid], key=lambda k: (line_sort_key(k[0]), k[1], k[2]))
        pattern_idx = {k: i for i, k in enumerate(keys)}
        services = {x[1] for x in dep_list}

        lines_out = ["V,1", f"N,{to_ascii(stop['stop_name'])}", f"O,{lat0:.6f},{lon0:.6f}"]
        for r in calendar:
            if r["service_id"] in services:
                days_mask = "".join(r[d] for d in DAYS)
                lines_out.append(f"C,{r['service_id']},{days_mask},{r['start_date']},{r['end_date']}")
        for r in exceptions:
            if r["service_id"] in services:
                lines_out.append(f"E,{r['service_id']},{r['date']},{r['exception_type']}")
        for i, k in enumerate(keys):
            line, headsign, stop_ids, our_idx = k
            median_dt = [int(statistics.median(col)) for col in zip(*patterns[sid][k])]
            points = []
            for st_id, dt in zip(stop_ids, median_dt):
                q = stops[st_id]
                points += [round((float(q["stop_lon"]) - lon0) * klon),
                           round((float(q["stop_lat"]) - lat0) * klat), dt]
            lines_out.append(",".join(map(str, ["P", i, line, headsign, our_idx, len(stop_ids), *points])))
        for sec, svc, k in sorted(dep_list, key=lambda x: (x[0], line_sort_key(x[2][0]))):
            lines_out.append(f"D,{sec},{svc},{pattern_idx[k]},{k[0]}")
        (out / "s" / f"{sid}.txt").write_text("\n".join(lines_out) + "\n", encoding="ascii")

        top_headsigns = Counter(k[1] for _, _, k in dep_list).most_common(3)
        index.append({
            "i": sid,
            "n": stop["stop_name"],
            "c": stop.get("stop_code", ""),
            "l": sorted({k[0] for k in keys}, key=line_sort_key),
            "k": [h for h, _ in top_headsigns],
        })

    index.sort(key=lambda x: (x["n"], x["c"]))
    (out / "stops.json").write_text(json.dumps(index, ensure_ascii=False, separators=(",", ":")),
                                    encoding="utf-8")
    meta = {
        "generated_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "stops_count": len(index),
        "calendar": [(r["start_date"], r["end_date"]) for r in calendar],
    }
    (out / "meta.json").write_text(json.dumps(meta), encoding="utf-8")
    (out / ".nojekyll").write_text("")
    (out / "index.html").write_text(
        "<!doctype html><meta charset=utf-8><title>jakNieDojade - data</title>"
        "<p>MPK Wroclaw schedule data for the ESP8266 departure board. "
        "<a href=stops.json>stops.json</a> · <a href=meta.json>meta.json</a></p>",
        encoding="utf-8")
    print(f"Stops: {len(index)}, patterns: {len(canonical)}, output in {out}/")


if __name__ == "__main__":
    main()
