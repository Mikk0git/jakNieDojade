// Rysowanie na matrycy MAX7219 (128x8)

int szerokosc(const char* s) {
  uint8_t buf[8];
  int w = 0;
  while (*s) w += mx.getChar((uint8_t)*s++, sizeof(buf), buf) + 1;
  return w > 0 ? w - 1 : 0;
}

// rysuje tekst od pozycji x (od lewej), widoczny tylko w polu [od, doX)
void rysuj(const char* s, int x, int od, int doX) {
  uint8_t buf[8];
  while (*s) {
    int w = mx.getChar((uint8_t)*s++, sizeof(buf), buf);
    for (int i = 0; i < w; i++, x++) {
      if (x >= od && x < doX) mx.setColumn(SZER - 1 - x, buf[i]);
    }
    x++;   // odstep miedzy znakami
  }
}

void klatka() {
  mx.clear();
  if (komunikat[0]) {
    rysuj(komunikat, -przesuniecie, 0, SZER);
  } else {
    Odjazd& d = lista[akt];
    rysuj(d.nr, 0, 0, KIER_X);
    rysuj(d.kierunek, KIER_X - przesuniecie, KIER_X, KIER_X + KIER_SZER);
    rysuj(d.czas, SZER - szerokosc(d.czas), 0, SZER);
  }
  mx.update();
}

void start() {
  przesuniecie = 0;
  int nadmiar = komunikat[0] ? szerokosc(komunikat) - SZER
                             : szerokosc(lista[akt].kierunek) - KIER_SZER;
  maxPrzes = nadmiar > 0 ? nadmiar : 0;
  klatka();
  ostatni = millis();
}

// natychmiast pokazuje komunikat (np. przed dluzsza operacja sieciowa)
void napis(const char* s) {
  strlcpy(komunikat, s, sizeof(komunikat));
  ile = 0;
  akt = 0;
  start();
}
