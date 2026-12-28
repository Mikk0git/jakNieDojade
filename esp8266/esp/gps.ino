// Live delays: fetches vehicle GPS positions from mpk.wroc.pl and projects them onto trip patterns

void fetchGps(time_t now) {
  lastGpsFetch = now;

  // Query only the lines present in the upcoming scheduled candidates
  String body;
  char seen[16][6];
  int seenCount = 0;
  for (int i = 0; i < candidateCount && seenCount < 16; i++) {
    int j = 0;
    while (j < seenCount && strcasecmp(seen[j], candidates[i].line)) j++;
    if (j < seenCount) continue;
    strlcpy(seen[seenCount++], candidates[i].line, 6);
    if (body.length()) body += '&';
    body += "busList%5B%5D%5B%5D=";
    for (const char* c = candidates[i].line; *c; c++) body += (char)tolower(*c);
  }
  if (!seenCount) return;

  BearSSL::WiFiClientSecure client;
  client.setInsecure();
  if (mfln < 0) mfln = client.probeMaxFragmentLength("mpk.wroc.pl", 443, 1024) ? 1 : 0;
  if (mfln) client.setBufferSizes(1024, 512);

  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(8000);
  if (!http.begin(client, "https://mpk.wroc.pl/bus_position")) {
    strlcpy(gpsStatus, "blad polaczenia", sizeof(gpsStatus));
    return;
  }
  http.addHeader("Content-Type", "application/x-www-form-urlencoded");
  int code = http.POST(body);
  if (code != 200) {
    snprintf(gpsStatus, sizeof(gpsStatus), "HTTP %d", code);
    http.end();
    return;
  }

  JsonDocument filter;
  filter[0]["name"] = true;
  filter[0]["x"] = true;
  filter[0]["y"] = true;
  filter[0]["k"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    snprintf(gpsStatus, sizeof(gpsStatus), "JSON: %s", err.c_str());
    return;
  }

  updateVehicles(doc.as<JsonArray>(), now);
  doc.clear();
  computeEtas(now);
  lastGpsOk = now;
  snprintf(gpsStatus, sizeof(gpsStatus), "%d pojazdow, %d dopasowan", vehicleCount, etaCount);
}

void updateVehicles(JsonArray arr, time_t now) {
  for (JsonObject v : arr) {
    uint32_t id = v["k"] | 0UL;
    float lat = v["x"] | 0.0f, lon = v["y"] | 0.0f;   // x = latitude, y = longitude
    char line[6];
    if (v["name"].is<const char*>()) strlcpy(line, v["name"].as<const char*>(), sizeof(line));
    else snprintf(line, sizeof(line), "%ld", (long)(v["name"] | 0L));

    int i = 0;
    while (i < vehicleCount && vehicles[i].id != id) i++;
    if (i == vehicleCount) {
      if (vehicleCount == MAX_VEHICLES) continue;
      vehicleCount++;
      vehicles[i].id = id;
      vehicles[i].line[0] = 0;
    }
    Vehicle& p = vehicles[i];
    if (strcasecmp(p.line, line)) {                   // new vehicle or changed line
      strlcpy(p.line, line, sizeof(p.line));
      p.lat = lat;
      p.lon = lon;
      p.hasPrev = false;
    } else {
      float dy = (lat - p.lat) * 110540, dx = (lon - p.lon) * 70000;
      if (dx * dx + dy * dy > 30 * 30) {              // moved >30m -> direction is known
        p.prevLat = p.lat;
        p.prevLon = p.lon;
        p.hasPrev = true;
        p.lat = lat;
        p.lon = lon;
      }
    }
    p.lastSeen = now;
  }
  int kept = 0;
  for (int i = 0; i < vehicleCount; i++) if (now - vehicles[i].lastSeen <= 60) vehicles[kept++] = vehicles[i];
  vehicleCount = kept;
}

// Closest point on polyline: returns distance [m], sets segment index and fraction u in [0, 1]
float projectToPolyline(float x, float y, int n, const int32_t* px, const int32_t* py, int& seg, float& u) {
  float best = 1e9;
  seg = 0;
  u = 0;
  for (int i = 0; i + 1 < n; i++) {
    float ax = px[i], ay = py[i];
    float dx = px[i + 1] - ax, dy = py[i + 1] - ay;
    float lenSq = dx * dx + dy * dy;
    float t = lenSq > 0 ? ((x - ax) * dx + (y - ay) * dy) / lenSq : 0;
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

void computeEtas(time_t now) {
  etaCount = 0;
  char buf[512];
  char* f[6 + 3 * MAX_POINTS];
  int32_t px[MAX_POINTS], py[MAX_POINTS], dt[MAX_POINTS];

  for (uint8_t s = 0; s < cfg.stopCount && etaCount < MAX_ETAS; s++) {
    char path[32];
    stopFilePath(s, path, sizeof(path));
    File file = LittleFS.open(path, "r");
    if (!file) continue;
    float lat0 = 0, lon0 = 0, kx = 70000, ky = 110540;

    while (file.available() && etaCount < MAX_ETAS) {
      readLine(file, buf, sizeof(buf));
      if (buf[0] == 'D') break;
      if (buf[0] == 'O') {
        splitCsv(buf, f, 3);
        lat0 = atof(f[1]);
        lon0 = atof(f[2]);
        kx = 111320 * cos(lat0 * DEG_TO_RAD);
        continue;
      }
      if (buf[0] != 'P') continue;

      int n = splitCsv(buf, f, 6 + 3 * MAX_POINTS);
      if (n < 6) continue;
      const char* line = f[2];
      bool hasVehicle = false;                        // check if any moving vehicle matches this line
      for (int v = 0; v < vehicleCount; v++) {
        if (vehicles[v].hasPrev && !strcasecmp(vehicles[v].line, line)) hasVehicle = true;
      }
      if (!hasVehicle) continue;

      int pat = atoi(f[1]), ourIdx = atoi(f[4]), numPts = atoi(f[5]);
      if (numPts < 2 || numPts > MAX_POINTS || n < 6 + 3 * numPts) continue;
      for (int i = 0; i < numPts; i++) {
        px[i] = atol(f[6 + 3 * i]);
        py[i] = atol(f[7 + 3 * i]);
        dt[i] = atol(f[8 + 3 * i]);
      }

      for (int v = 0; v < vehicleCount && etaCount < MAX_ETAS; v++) {
        Vehicle& q = vehicles[v];
        if (!q.hasPrev || strcasecmp(q.line, line)) continue;
        int seg, prevSeg;
        float u, prevU;
        float dist = projectToPolyline((q.lon - lon0) * kx, (q.lat - lat0) * ky, numPts, px, py, seg, u);
        if (dist > 150) continue;                     // off route
        projectToPolyline((q.prevLon - lon0) * kx, (q.prevLat - lat0) * ky, numPts, px, py, prevSeg, prevU);
        if (seg + u <= prevSeg + prevU) continue;     // moving in the opposite direction
        float dtNow = dt[seg] + u * (dt[seg + 1] - dt[seg]);
        Eta& e = etas[etaCount++];
        e.arrivalTime = now - (time_t)dtNow;
        e.vehicleId = q.id;
        e.stopIdx = s;
        e.pattern = pat;
        e.passed = seg + u > ourIdx + 0.05f;
      }
    }
    file.close();
  }
}
