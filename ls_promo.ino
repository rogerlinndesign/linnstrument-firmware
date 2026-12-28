/******************************* ls_promo: LinnStrument Promotion *********************************
Copyright 2023 Roger Linn Design (https://www.rogerlinndesign.com)

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
***************************************************************************************************
This shows a promotional animation that explains what's unique about the LinnStrument
**************************************************************************************************/

void openPromoStage(PromoStage& stage) {
  if (stopAnimation) return;
  clearFullDisplay();
  paintNormalDisplay();
  for (byte row = 0; row < NUMROWS; ++row) clearLed(0, row);
  for (byte col = 0; col < MAXCOLS; ++col) {
    for (byte row = 0; row < MAXROWS; ++row) {
      // dimmed, so that the fingers stand out
      stage.background[col][row] = mixRgb(0x000, getLedRgb(col, row, LED_LAYER_MAIN), 64);
      stage.glow[col][row] = 0;
    }
  }
}

// x and y in 256ths of a cell, lights the cells less than one away from it
void touchPromoStage(PromoStage& stage, int x, int y) {
  for (byte col = 1; col < NUMCOLS; ++col) {
    int dx = abs(col * 256 - x);
    if (dx >= 256) continue;
    for (byte row = 0; row < NUMROWS; ++row) {
      int dy = abs(row * 256 - y);
      int away = dx * dx + dy * dy;
      if (away >= 65536) continue;
      stage.glow[col][row] = max((int)stage.glow[col][row], 255 - (away >> 8));
    }
  }
}

// shows one picture, after which the glow has faded by the given 16ths
void showPromoStage(PromoStage& stage, byte fade) {
  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      byte glow = stage.glow[col][row];
      // never mixed with the lights below, which would change its color
      uint16_t rgb = glow >= 64 ? hueToRgb(0, 255, glow) : stage.background[col][row];
      setLedRgb(col, row, rgb, cellOn, LED_LAYER_MAIN);
      stage.glow[col][row] = glow * (16 - fade) / 16;
    }
    performContinuousTasks();
  }
  delayUsecWithScanning(ANIMATION_PICTURE_USEC);
}

void playPromoColors() {
  unsigned long start = millis();
  // clouds in a storm
  while (!stopAnimation && calcTimeDelta(millis(), start) < 3000) showCloudsPicture(millis() >> 2);
}

// more pressure first makes the cell itself brighter, then those around it, up to two away
void playPromoPressure(PromoStage& stage) {
  for (byte n = 0; n < 5 && !stopAnimation; ++n) {
    byte x = random(3, NUMCOLS - 2);
    byte y = random(2, NUMROWS - 2);
    for (int angle = 0; angle < 128 && !stopAnimation; angle += 4) {
      int pressure = 6 * (animationSine(angle) - 128);
      for (int right = -2; right <= 2; ++right) {
        for (int up = -2; up <= 2; ++up) {
          int away = abs(right) + abs(up);
          if (away <= 2) stage.glow[x + right][y + up] = constrain(pressure - away * 240, 0, 255) * (4 - away) / 4;
        }
      }
      showPromoStage(stage, 16);
    }
    for (byte i = 0; i < 6 && !stopAnimation; ++i) showPromoStage(stage, 16);
  }
}

void playPromoSlides(PromoStage& stage, boolean sideways) {
  int first = sideways ? 256 : 0;
  int last = (sideways ? NUMCOLS - 1 : NUMROWS - 1) * 256;
  int step = sideways ? 200 : 90;
  for (byte n = 0; n < 5 && !stopAnimation; ++n) {
    int across = sideways ? random(0, NUMROWS) * 256 : random(1, NUMCOLS) * 256;
    int position = first;
    int direction = 1;
    while (!stopAnimation) {
      // no wider than a cell, so that only the row or column it slides over lights
      if (sideways) touchPromoStage(stage, position, across);
      else touchPromoStage(stage, across, position);
      // a trail of about four cells in both directions
      showPromoStage(stage, sideways ? 4 : 2);
      position += direction * step;
      if (position >= last) direction = -1;
      if (position < first) break;
    }
    for (byte i = 0; i < 12 && !stopAnimation; ++i) showPromoStage(stage, 3);
  }
}

void playPromoChords(PromoStage& stage) {
  static const byte shapes[2][3][2] = {{{0, 0}, {3, 0}, {1, 1}}, {{1, 0}, {1, 1}, {0, 2}}};
  for (byte n = 0; n < 6 && !stopAnimation; ++n) {
    const byte (*shape)[2] = shapes[random(0, 2)];
    boolean right = random(0, 2);
    int col = right ? 1 + random(0, 3) : NUMCOLS - 4 - random(0, 3);
    int row = random(0, NUMROWS - 2);
    int end = right ? 2 * NUMCOLS / 3 : NUMCOLS / 3;
    while (!stopAnimation && (right ? col < end : col >= end)) {
      for (byte picture = 0; picture < 4; ++picture) {
        for (byte i = 0; i < 3; ++i) stage.glow[col + shape[i][0]][row + shape[i][1]] = 255;
        showPromoStage(stage, 16);
      }
      col += right ? 1 : -1;
    }
    for (byte i = 0; i < 6 && !stopAnimation; ++i) showPromoStage(stage, 16);
  }
}

// one bit for each row of the text, a byte for each column
int renderPromoText(const char* text, byte* columns, int size) {
  int width = 0;
  for (; *text; ++text) {
    const char* found = strchr(bigFont.chars, *text);
    if (!found) continue;
    Character* character = bigFont.data[found - bigFont.chars];
    if (width + character->width + 1 > size) break;
    for (byte c = 0; c < character->width; ++c) {
      byte bits = 0;
      for (byte r = 0; r < bigFont.height; ++r) {
        if (character->data[r * character->width + c] != ' ') bits |= 1 << (bigFont.height - 1 - r);
      }
      columns[width++] = bits;
    }
    columns[width++] = 0;
  }
  return width;
}

// the text slides in from the right, in colors that change along it around the given hue
void scrollPromoText(const char* text, int hue) {
  byte columns[200];
  int width = renderPromoText(text, columns, sizeof(columns));
  unsigned long start = millis();
  while (!stopAnimation) {
    // a column in 40 ms, in 256ths of one
    long position = calcTimeDelta(millis(), start) * 32 / 5 - (NUMCOLS - 1) * 256L;
    int first = position >> 8;
    int part = position & 255;
    if (first >= width) break;
    for (byte col = 1; col < NUMCOLS; ++col) {
      int at = first + col - 1;
      byte bits = at >= 0 && at < width ? columns[at] : 0;
      byte next = at + 1 >= 0 && at + 1 < width ? columns[at + 1] : 0;
      uint16_t rgb = hueToRgb(hue + (animationSine(at * 6) - 128) * 3 / 2, 245, 255);
      for (byte row = 0; row < NUMROWS; ++row) {
        int share = ((bits >> row & 1) ? 255 - part : 0) + ((next >> row & 1) ? part : 0);
        setLedRgb(col, row, mixRgb(0x000, rgb, share), cellOn, LED_LAYER_MAIN);
      }
      performContinuousTasks();
    }
    delayUsecWithScanning(10000);
  }
}

void playPromoAnimation() {
  beginSleepAnimation();
  PromoStage stage;

  while (!stopAnimation) {
    scrollPromoText("LINNSTRUMENT", 512);
    playPromoColors();

    scrollPromoText("PRESSURE SENSING", 1280);
    openPromoStage(stage);
    playPromoPressure(stage);

    scrollPromoText("PITCH SLIDES", 256);
    openPromoStage(stage);
    playPromoSlides(stage, true);

    scrollPromoText("Y-AXIS CONTROL", 1024);
    openPromoStage(stage);
    playPromoSlides(stage, false);

    scrollPromoText("POLYPHONIC", 0);
    openPromoStage(stage);
    playPromoChords(stage);

    scrollPromoText("OPEN & CUSTOMIZABLE", 1024);
    for (byte i = 0; i < 40 && !stopAnimation; ++i) delayUsecWithScanning(ANIMATION_PICTURE_USEC);
  }
  endSleepAnimation();
}
