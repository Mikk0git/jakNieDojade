// Schedule parsing from /s_<stop>.txt files in LittleFS (format: tools/build_data.py)

int splitCsv(char* s, char** fields, int maxFields) {
  int n = 0;
  fields[n++] = s;
  while (*s && n < maxFields) {
    if (*s == ',') {
      *s = 0;
      fields[n++] = s + 1;
    }
    s++;
  }
  return n;
}

int readLine(File& f, char* buf, int size) {
  int n = f.readBytesUntil('\n', buf, size - 1);
  if (n > 0 && buf[n - 1] == '\r') n--;
  buf[n] = 0;
  return n;
}

void stopFilePath(uint8_t stopIdx, char* out, size_t n) {
  snprintf(out, n, "/s_%s.txt", cfg.stops[stopIdx]);
}

bool hasScheduleData() {
  char path[32];
  for (uint8_t s = 0; s < cfg.stopCount; s++) {
    stopFilePath(s, path, sizeof(path));
    if (!LittleFS.exists(path)) return false;
  }
  return true;
}

// GTFS service-day midnight ("noon minus 12h" handles DST transitions correctly)
time_t serviceMidnight(time_t now, int dayOffset) {
  struct tm tm;
  localtime_r(&now, &tm);
  tm.tm_mday += dayOffset;
  tm.tm_hour = 12;
  tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm) - 12 * 3600;
}

void addService(char** f, int n) {          // C,id,days,start,end
  if (n < 5 || serviceCount >= MAX_SERVICES) return;
  for (int i = 0; i < serviceCount; i++) if (!strcmp(services[i].id, f[1])) return;
  Service& u = services[serviceCount++];
  strlcpy(u.id, f[1], sizeof(u.id));
  u.daysMask = 0;
  for (int i = 0; i < 7 && f[2][i]; i++) if (f[2][i] == '1') u.daysMask |= 1 << i;
  u.startDate = strtoul(f[3], nullptr, 10);
  u.endDate = strtoul(f[4], nullptr, 10);
}

void addException(char** f, int n) {        // E,id,date,type
  if (n < 4 || exceptionCount >= MAX_EXCEPTIONS) return;
  uint32_t date = strtoul(f[2], nullptr, 10);
  for (int i = 0; i < exceptionCount; i++) if (exceptions[i].date == date && !strcmp(exceptions[i].id, f[1])) return;
  Exception& w = exceptions[exceptionCount++];
  strlcpy(w.id, f[1], sizeof(w.id));
  w.date = date;
  w.type = atoi(f[3]);
}

bool isServiceActive(const char* id, time_t midnight) {
  time_t noon = midnight + 12 * 3600;
  struct tm tm;
  localtime_r(&noon, &tm);
  uint32_t date = (tm.tm_year + 1900) * 10000UL + (tm.tm_mon + 1) * 100 + tm.tm_mday;
  int weekday = (tm.tm_wday + 6) % 7;       // 0 = Monday
  bool active = false;
  for (int i = 0; i < serviceCount; i++) {
    Service& u = services[i];
    if (!strcmp(u.id, id) && date >= u.startDate && date <= u.endDate && (u.daysMask >> weekday & 1)) active = true;
  }
  for (int i = 0; i < exceptionCount; i++) {
    if (exceptions[i].date == date && !strcmp(exceptions[i].id, id)) active = exceptions[i].type == 1;
  }
  return active;
}

bool matchesLineFilter(const char* line) {
  if (!cfg.lines[0]) return true;
  char copy[sizeof(cfg.lines)];
  strlcpy(copy, cfg.lines, sizeof(copy));
  for (char* tok = strtok(copy, ", ;"); tok; tok = strtok(nullptr, ", ;")) {
    if (!strcasecmp(tok, line)) return true;
  }
  return false;
}

void insertCandidate(time_t scheduled, uint8_t stopIdx, uint16_t pattern, const char* line) {
  if (candidateCount == MAX_CANDIDATES && scheduled >= candidates[MAX_CANDIDATES - 1].scheduled) return;
  int i = candidateCount < MAX_CANDIDATES ? candidateCount++ : MAX_CANDIDATES - 1;
  while (i > 0 && candidates[i - 1].scheduled > scheduled) {
    candidates[i] = candidates[i - 1];
    i--;
  }
  Candidate& k = candidates[i];
  k.scheduled = k.predicted = scheduled;
  k.stopIdx = stopIdx;
  k.pattern = pattern;
  k.etaIdx = -1;
  strlcpy(k.line, line, sizeof(k.line));
}

// Collects scheduled departures in [now-20 min, now+3 h] across all configured stops
void collectCandidates(time_t now) {
  candidateCount = serviceCount = exceptionCount = 0;
  time_t midnights[3];
  for (int d = 0; d < 3; d++) midnights[d] = serviceMidnight(now, d - 1);  // yesterday (24:00+), today, tomorrow

  char buf[512];
  char* f[8];
  for (uint8_t s = 0; s < cfg.stopCount; s++) {
    char path[32];
    stopFilePath(s, path, sizeof(path));
    File file = LittleFS.open(path, "r");
    if (!file) continue;

    char cacheId[MAX_SERVICES][10];         // cache: service_id -> 3-day active bitmask
    uint8_t cacheMask[MAX_SERVICES];
    int cacheCount = 0;

    while (file.available()) {
      readLine(file, buf, sizeof(buf));
      char type = buf[0];
      if (type == 'P') continue;
      int n = splitCsv(buf, f, 8);
      if (type == 'C') addService(f, n);
      else if (type == 'E') addException(f, n);
      else if (type == 'D' && n >= 5) {
        if (!matchesLineFilter(f[4])) continue;
        int c = 0;
        while (c < cacheCount && strcmp(cacheId[c], f[2])) c++;
        if (c == cacheCount) {
          if (cacheCount == MAX_SERVICES) continue;
          strlcpy(cacheId[c], f[2], sizeof(cacheId[c]));
          cacheMask[c] = 0;
          for (int d = 0; d < 3; d++) if (isServiceActive(f[2], midnights[d])) cacheMask[c] |= 1 << d;
          cacheCount++;
        }
        long sec = atol(f[1]);
        for (int d = 0; d < 3; d++) {
          if (!(cacheMask[c] >> d & 1)) continue;
          time_t scheduled = midnights[d] + sec;
          if (scheduled >= now - 1200 && scheduled <= now + 3 * 3600) {
            insertCandidate(scheduled, s, atoi(f[3]), f[4]);
          }
        }
      }
    }
    file.close();
  }
}

// Matches scheduled candidates with live GPS ETAs and picks the MAX_DEPARTURES soonest ones
void selectDepartures(time_t now) {
  // Greedy matching: smallest schedule <-> GPS delta first
  bool usedEta[MAX_ETAS] = {false};
  for (;;) {
    int bestI = -1, bestJ = -1;
    long bestDiff = 1L << 30;
    for (int i = 0; i < candidateCount; i++) {
      if (candidates[i].etaIdx >= 0) continue;
      for (int j = 0; j < etaCount; j++) {
        if (usedEta[j] || etas[j].stopIdx != candidates[i].stopIdx || etas[j].pattern != candidates[i].pattern) continue;
        long diff = (long)(etas[j].arrivalTime - candidates[i].scheduled);
        if (diff < -300 || diff > 1200) continue;   // 5 min early to 20 min late
        if (labs(diff) < bestDiff) {
          bestDiff = labs(diff);
          bestI = i;
          bestJ = j;
        }
      }
    }
    if (bestI < 0) break;
    candidates[bestI].etaIdx = bestJ;
    for (int j = 0; j < etaCount; j++) {            // one vehicle = one trip per stop
      if (etas[j].vehicleId == etas[bestJ].vehicleId && etas[j].stopIdx == etas[bestJ].stopIdx) usedEta[j] = true;
    }
  }

  bool excluded[MAX_CANDIDATES];
  for (int i = 0; i < candidateCount; i++) {
    Candidate& k = candidates[i];
    excluded[i] = true;
    if (k.etaIdx >= 0) {
      if (etas[k.etaIdx].passed) continue;          // vehicle already passed the stop
      k.predicted = etas[k.etaIdx].arrivalTime;
      if (k.predicted < now) k.predicted = now;
    } else {
      k.predicted = k.scheduled;
      if (k.predicted < now) continue;
    }
    excluded[i] = false;
  }

  depCount = 0;
  while (depCount < MAX_DEPARTURES) {
    int best = -1;
    for (int i = 0; i < candidateCount; i++) {
      if (!excluded[i] && (best < 0 || candidates[i].predicted < candidates[best].predicted)) best = i;
    }
    if (best < 0) break;
    excluded[best] = true;
    Candidate& k = candidates[best];
    Departure& d = departures[depCount++];
    strlcpy(d.line, k.line, sizeof(d.line));
    d.headsign[0] = 0;
    d.stopIdx = k.stopIdx;
    d.pattern = k.pattern;

    bool live = k.etaIdx >= 0;
    long mins = (long)(k.predicted - now) / 60;
    if (mins > 99) {
      struct tm tm;
      localtime_r(&k.predicted, &tm);
      strftime(d.timeStr, sizeof(d.timeStr), "%H:%M", &tm);
    } else if (mins <= 0) {
      strlcpy(d.timeStr, "teraz", sizeof(d.timeStr));
    } else {
      snprintf(d.timeStr, sizeof(d.timeStr), "%s%ld min", live ? "" : "~", mins);
    }
  }
  fillHeadsigns();
}

// Loads headsigns from P records only for the selected departures (saves RAM)
void fillHeadsigns() {
  char buf[512];
  char* f[8];
  for (uint8_t s = 0; s < cfg.stopCount; s++) {
    bool needed = false;
    for (int i = 0; i < depCount; i++) if (departures[i].stopIdx == s) needed = true;
    if (!needed) continue;

    char path[32];
    stopFilePath(s, path, sizeof(path));
    File file = LittleFS.open(path, "r");
    if (!file) continue;
    while (file.available()) {
      readLine(file, buf, sizeof(buf));
      if (buf[0] == 'D') break;
      if (buf[0] != 'P') continue;
      if (splitCsv(buf, f, 5) < 5) continue;
      int pat = atoi(f[1]);
      for (int i = 0; i < depCount; i++) {
        if (departures[i].stopIdx == s && departures[i].pattern == pat) {
          strlcpy(departures[i].headsign, f[3], sizeof(departures[i].headsign));
        }
      }
    }
    file.close();
  }
}
