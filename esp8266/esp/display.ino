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

void applyDisplayPower() {
  if (!cfg.displayOn && !apMode) {
    mx.clear();
    mx.update();
    mx.control(MD_MAX72XX::SHUTDOWN, MD_MAX72XX::ON);
  } else {
    mx.control(MD_MAX72XX::SHUTDOWN, MD_MAX72XX::OFF);
    mx.control(MD_MAX72XX::INTENSITY, cfg.brightness);
    renderFrame();
  }
}

void renderFrame() {
  if (!cfg.displayOn && !apMode) return;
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
