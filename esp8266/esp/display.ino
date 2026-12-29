// MAX7219 LED matrix rendering (128x8)

int textWidth(const char* s) {
  uint8_t buf[8];
  int w = 0;
  while (*s) w += mx.getChar((uint8_t)*s++, sizeof(buf), buf) + 1;
  return w > 0 ? w - 1 : 0;
}

// Draws text starting at pixel x (from left), clipped to [clipStart, clipEnd)
void drawText(const char* s, int x, int clipStart, int clipEnd) {
  uint8_t buf[8];
  while (*s) {
    int w = mx.getChar((uint8_t)*s++, sizeof(buf), buf);
    for (int i = 0; i < w; i++, x++) {
      if (x >= clipStart && x < clipEnd) mx.setColumn(SCREEN_WIDTH - 1 - x, buf[i]);
    }
    x++;  // 1px spacing between characters
  }
}

int8_t lastNightQuiet = -1;
unsigned long lastScheduleCheckMs = 0;

bool isNightQuiet(time_t now) {
  if (!cfg.nightMode || now < 1700000000 || cfg.nightStart == cfg.nightEnd) return false;
  struct tm tm;
  localtime_r(&now, &tm);
  uint16_t cur = tm.tm_hour * 60 + tm.tm_min;
  if (cfg.nightStart < cfg.nightEnd) return cur >= cfg.nightStart && cur < cfg.nightEnd;
  return cur >= cfg.nightStart || cur < cfg.nightEnd;   // spans midnight (e.g. 23:00 -> 06:00)
}

bool isDisplayActive() {
  return apMode || cfg.displayOn;
}

void applyDisplayPower() {
  if (!isDisplayActive()) {
    mx.clear();
    mx.update();
    mx.control(MD_MAX72XX::SHUTDOWN, MD_MAX72XX::ON);
  } else {
    mx.control(MD_MAX72XX::SHUTDOWN, MD_MAX72XX::OFF);
    mx.control(MD_MAX72XX::INTENSITY, cfg.brightness);
    renderFrame();
  }
}

// Schedule only acts on transitions (start/end of quiet window) and initial NTP sync,
// so manual button presses always take priority until the next scheduled transition.
void syncDisplaySchedule() {
  if (millis() - lastScheduleCheckMs < 5000) return;
  lastScheduleCheckMs = millis();
  if (!cfg.nightMode) {
    lastNightQuiet = -1;
    return;
  }
  time_t now = time(nullptr);
  if (now < 1700000000) return;
  int8_t quiet = isNightQuiet(now) ? 1 : 0;
  if (lastNightQuiet == -1) {
    lastNightQuiet = quiet;
    if (quiet && cfg.displayOn) {
      cfg.displayOn = false;
      applyDisplayPower();
    }
  } else if (quiet != lastNightQuiet) {
    lastNightQuiet = quiet;
    cfg.displayOn = !quiet;
    applyDisplayPower();
  }
}

void renderFrame() {
  if (!isDisplayActive()) return;
  mx.clear();
  if (message[0]) {
    drawText(message, -scrollOffset, 0, SCREEN_WIDTH);
  } else {
    Departure& d = departures[currentIdx];
    drawText(d.line, 0, 0, HEADSIGN_X);
    drawText(d.headsign, HEADSIGN_X - scrollOffset, HEADSIGN_X, HEADSIGN_X + HEADSIGN_W);
    drawText(d.timeStr, SCREEN_WIDTH - textWidth(d.timeStr), 0, SCREEN_WIDTH);
  }
  mx.update();
}

void startItem() {
  scrollOffset = 0;
  int overflow = message[0] ? textWidth(message) - SCREEN_WIDTH
                            : textWidth(departures[currentIdx].headsign) - HEADSIGN_W;
  maxScroll = overflow > 0 ? overflow : 0;
  renderFrame();
  lastStepMs = millis();
}

// Immediately shows a status message (e.g. before a blocking network request)
void showMessage(const char* s) {
  strlcpy(message, s, sizeof(message));
  depCount = 0;
  currentIdx = 0;
  startItem();
}
