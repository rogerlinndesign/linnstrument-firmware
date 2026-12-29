/************************* ls_playbook: LinnStrument Christmas animation **************************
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
A lit tree and a cabin in the snow, in a few plain shapes so that they're recognized at a glance.
**************************************************************************************************/

// *: the star, G: branches, r, y and b: balls in the tree, T: trunk, R: roof, H: wall,
// F: window and door, W: snow on the ground
const char* const CHRISTMAS_SCENERY_200[MAXROWS] = {
  "      *                   ",
  "      G                   ",
  "     GGr      RRR         ",
  "    GyGGG    RRRRR   G    ",
  "     GGG    RRRRRRR GGy   ",
  "    GGGbG    HFHFH  rGG   ",
  "   GrGGGyG   HHHFH GGGbG  ",
  " WWWWWTWWWWWWWWWWWWWWTWWWW"
};
const char* const CHRISTMAS_SCENERY_128[MAXROWS] = {
  "     *           ",
  "     G           ",
  "    GGr     RRR  ",
  "   GyGGG   RRRRR ",
  "    GGG   RRRRRRR",
  "   GGGbG   HFHFH ",
  "  GrGGGyG  HHHFH ",
  " WWWWTWWWWWWWWWWW"
};

#define CHRISTMAS_FLAKES  6

uint16_t christmasSceneryRgb(char kind, byte col, byte row, unsigned long now) {
  // the balls each go at their own pace, and never get so dim that they're lost in the tree
  int brightness = 150 + animationSine((int)(now >> 3) / (2 + (animationCellNumber(col, row) & 1)) +
                                       animationCellNumber(row, col)) * 105 / 255;
  switch (kind) {
    case '*': return 0xfb0;
    case 'G': return 0x060;
    case 'r': return hueToRgb(0, 255, brightness);
    case 'y': return hueToRgb(150, 255, brightness);
    case 'b': return hueToRgb(900, 220, brightness);
    case 'T': return 0x410;
    case 'R': return 0x800;
    case 'H': return 0x310;
    case 'F': return 0xca0;
    case 'W': return 0x666;
  }
  // unlit, since even the dimmest blue blurs what's in front of it, and stars look like snow
  return 0x000;
}

// each in a column that has none near the top, so that they never line up
void startChristmasFlake(ChristmasFlake* flakes, byte count, byte flake) {
  byte col;
  boolean taken;
  byte tries = 0;
  do {
    col = random(1, NUMCOLS);
    taken = false;
    for (byte i = 0; i < count; ++i) {
      taken |= i != flake && abs(flakes[i].col - col) < 2 && flakes[i].y < 5 * 256;
    }
  } while (taken && ++tries < 10);
  flakes[flake].col = col;
  flakes[flake].y = -256;
  flakes[flake].speed = random(9, 14);
}

void drawChristmasScene(uint16_t picture[MAXCOLS][MAXROWS], const char* const* scenery, unsigned long now) {
  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      picture[col][row] = christmasSceneryRgb(scenery[NUMROWS - 1 - row][col], col, row, now);
    }
    performContinuousTasks();
  }
}

// each flake is on one cell at a time, since sharing it between cells smears it
void drawChristmasSnow(uint16_t picture[MAXCOLS][MAXROWS], ChristmasFlake* flakes, byte count) {
  for (byte i = 0; i < count; ++i) {
    ChristmasFlake& flake = flakes[i];
    flake.y += flake.speed;
    if (flake.y >= 7 * 256) startChristmasFlake(flakes, count, i);
    if (flake.y < 0) continue;
    // behind the tree and the cabin
    uint16_t& rgb = picture[flake.col][NUMROWS - 1 - (flake.y >> 8)];
    if (rgb == 0) rgb = 0x999;
  }
}

void playChristmasAnimation() {
  beginSleepAnimation();
  const char* const* scenery = LINNMODEL == 200 ? CHRISTMAS_SCENERY_200 : CHRISTMAS_SCENERY_128;

  ChristmasFlake flakes[CHRISTMAS_FLAKES];
  byte flakeCount = LINNMODEL == 200 ? CHRISTMAS_FLAKES : CHRISTMAS_FLAKES * 2 / 3;
  memset(flakes, 0, sizeof(flakes));
  for (byte i = 0; i < flakeCount; ++i) {
    startChristmasFlake(flakes, flakeCount, i);
    flakes[i].y = random(-256, 7 * 256);
  }

  unsigned long start = millis();
  while (!stopAnimation) {
    unsigned long now = calcTimeDelta(millis(), start);
    uint16_t picture[MAXCOLS][MAXROWS];
    drawChristmasScene(picture, scenery, now);
    drawChristmasSnow(picture, flakes, flakeCount);

    for (byte col = 1; col < NUMCOLS; ++col) {
      for (byte row = 0; row < NUMROWS; ++row) {
        setLedRgb(col, row, picture[col][row], cellOn, LED_LAYER_MAIN);
      }
      performContinuousTasks();
    }
    delayUsecWithScanning(ANIMATION_PICTURE_USEC);
  }
  endSleepAnimation();
}
