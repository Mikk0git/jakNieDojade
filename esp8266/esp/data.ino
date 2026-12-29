// Configuration persistence (/config.json) and schedule downloads from GitHub Pages

void setDefaultConfig() {
  memset(&cfg, 0, sizeof(cfg));
  cfg.gps = true;
  cfg.displayOn = true;
  cfg.nightMode = false;
  cfg.nightStart = 23 * 60;
  cfg.nightEnd = 6 * 60;
  cfg.brightness = 1;
  strlcpy(cfg.baseUrl, DEFAULT_BASE_URL, sizeof(cfg.baseUrl));
}

uint16_t parseMinutes(const char* s, uint16_t fallback) {
  int h = 0, m = 0;
  if (!s || sscanf(s, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) return fallback;
  return h * 60 + m;
}

void formatMinutes(uint16_t mins, char* out, size_t n) {
  snprintf(out, n, "%02u:%02u", (mins / 60) % 24, mins % 60);
}

void configFromJson(JsonDocument& d) {
  cfg.stopCount = 0;
  JsonArray arr = d["stops"].is<JsonArray>() ? d["stops"].as<JsonArray>()
                                             : d["slupki"].as<JsonArray>();  // backwards compatibility
  for (JsonVariant v : arr) {
    if (cfg.stopCount >= MAX_STOPS) break;
    String s = v.as<String>();
    bool ok = s.length() > 0 && s.length() < sizeof(cfg.stops[0]);
    for (char c : s) if (!isalnum(c) && c != '_' && c != '-') ok = false;    // used in filename
    if (ok) strlcpy(cfg.stops[cfg.stopCount++], s.c_str(), sizeof(cfg.stops[0]));
  }
  const char* lines = d["lines"].is<const char*>() ? d["lines"].as<const char*>() : (d["linie"] | "");
  strlcpy(cfg.lines, lines, sizeof(cfg.lines));
  cfg.gps = d["gps"] | true;
  cfg.displayOn = d["displayOn"].is<bool>() ? d["displayOn"].as<bool>() : true;
  cfg.nightMode = d["nightMode"] | false;
  cfg.nightStart = parseMinutes(d["nightStart"] | "", 23 * 60);
  cfg.nightEnd = parseMinutes(d["nightEnd"] | "", 6 * 60);
  int bright = d["brightness"].is<int>() ? (int)d["brightness"] : (int)(d["jasnosc"] | 1);
  cfg.brightness = constrain(bright, 0, 15);
  const char* base = d["baseUrl"].is<const char*>() ? d["baseUrl"].as<const char*>()
                                                    : (d["baza"] | DEFAULT_BASE_URL);
  strlcpy(cfg.baseUrl, base, sizeof(cfg.baseUrl) - 1);
  if (!cfg.baseUrl[0]) strlcpy(cfg.baseUrl, DEFAULT_BASE_URL, sizeof(cfg.baseUrl));
  size_t n = strlen(cfg.baseUrl);
  if (cfg.baseUrl[n - 1] != '/') strcat(cfg.baseUrl, "/");
}

void configToJson(JsonDocument& d) {
  JsonArray a = d["stops"].to<JsonArray>();
  for (int i = 0; i < cfg.stopCount; i++) a.add(cfg.stops[i]);
  d["lines"] = cfg.lines;
  d["gps"] = cfg.gps;
  d["displayOn"] = cfg.displayOn;
  d["nightMode"] = cfg.nightMode;
  char tBuf[6];
  formatMinutes(cfg.nightStart, tBuf, sizeof(tBuf));
  d["nightStart"] = tBuf;
  formatMinutes(cfg.nightEnd, tBuf, sizeof(tBuf));
  d["nightEnd"] = tBuf;
  d["brightness"] = cfg.brightness;
  d["baseUrl"] = cfg.baseUrl;
}

void loadConfig() {
  setDefaultConfig();
  File f = LittleFS.open("/config.json", "r");
  if (!f) return;
  JsonDocument d;
  if (!deserializeJson(d, f)) configFromJson(d);
  f.close();
}

void saveConfig() {
  JsonDocument d;
  configToJson(d);
  File f = LittleFS.open("/config.json", "w");
  if (!f) return;
  serializeJson(d, f);
  f.close();
}

bool downloadFile(const String& url, const char* targetPath) {
  BearSSL::WiFiClientSecure secureClient;
  secureClient.setInsecure();
  WiFiClient plainClient;
  bool isHttps = url.startsWith("https");

  HTTPClient http;
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(isHttps ? (WiFiClient&)secureClient : plainClient, url)) return false;
  int code = http.GET();
  if (code != 200) {
    Serial.printf("%s -> %d\n", url.c_str(), code);
    http.end();
    return false;
  }
  File f = LittleFS.open("/tmp.txt", "w");
  if (!f) {
    http.end();
    return false;
  }
  int written = http.writeToStream(&f);
  f.close();
  http.end();

  // Basic sanity check: schedule files must start with "V,1"
  f = LittleFS.open("/tmp.txt", "r");
  bool ok = written > 0 && f && f.read() == 'V';
  f.close();
  if (!ok) {
    LittleFS.remove("/tmp.txt");
    return false;
  }
  LittleFS.remove(targetPath);
  return LittleFS.rename("/tmp.txt", targetPath);
}

// Removes cached stop files that are no longer selected
void cleanupOldStops() {
  String toDelete[16];
  int count = 0;
  Dir dir = LittleFS.openDir("/");
  while (dir.next() && count < 16) {
    String name = dir.fileName();
    if (!name.startsWith("s_")) continue;
    bool selected = false;
    for (int s = 0; s < cfg.stopCount; s++) {
      if (name == String("s_") + cfg.stops[s] + ".txt") selected = true;
    }
    if (!selected) toDelete[count++] = "/" + name;
  }
  for (int i = 0; i < count; i++) LittleFS.remove(toDelete[i]);
}

void downloadScheduleData(time_t now) {
  needDownload = false;
  showMessage("Pobieram rozklad");
  cleanupOldStops();
  int okCount = 0;
  for (uint8_t s = 0; s < cfg.stopCount; s++) {
    char path[32];
    stopFilePath(s, path, sizeof(path));
    String url = String(cfg.baseUrl) + "s/" + cfg.stops[s] + ".txt";
    if (downloadFile(url, path)) okCount++;
    yield();
  }
  if (okCount == cfg.stopCount) {
    struct tm tm;
    localtime_r(&now, &tm);
    snprintf(dataStatus, sizeof(dataStatus), "OK, pobrane %02d.%02d %02d:%02d",
             tm.tm_mday, tm.tm_mon + 1, tm.tm_hour, tm.tm_min);
    nextDownload = serviceMidnight(now, 1) + 3 * 3600 + 30 * 60;   // tomorrow 03:30
  } else {
    snprintf(dataStatus, sizeof(dataStatus), "Blad pobierania rozkladu (%d/%d)", okCount, cfg.stopCount);
    nextDownload = now + 600;                                      // retry in 10 min
  }
  message[0] = 0;
}
