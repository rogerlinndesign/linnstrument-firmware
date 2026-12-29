/*
Copyright 2026 Roger Linn Design (https://www.rogerlinndesign.com)

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
*/
// The sleep animations, which draw until a touch ends them.
static unsigned long animationEnd = 0;
static bool animationColors[0x1000];
static int animationPictures = 0;
static uint32_t animationPicture = 0;

static void watchAnimation() {
  if (!animationActive) return;
  uint32_t picture = 0;
  for (byte col = 0; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      uint16_t rgb = getLedRgb(col, row, LED_LAYER_COMBINED);
      animationColors[rgb] = true;
      picture = picture * 31 + rgb;
    }
  }
  animationPictures += picture != animationPicture;
  animationPicture = picture;
  if (millis() > animationEnd) stopAnimation = true;
}

static void runAnimation(int model, byte type, unsigned long duration) {
  linn::reset(model);
  srand(1);
  Device.sleepAnimationType = type;
  // as a touch that ended a scrolling text leaves it
  stopAnimation = true;
  memset(animationColors, 0, sizeof(animationColors));
  animationPictures = 0;
  animationEnd = millis() + duration;
  host::setMicrosPerRead(200);
  host::setSensorReadHook([] {
    static int reads = 0;
    if (++reads % 32 == 0) watchAnimation();
  });
  setupDone = true;
  playSleepAnimation();
  setupDone = false;
  host::setSensorReadHook(nullptr);
  host::setMicrosPerRead(1);
}

TEST(animation_plays_in_fine_colors_until_it_is_stopped) {
  for (int model : {200, 128}) {
    for (byte type : {animationStore, animationChristmas, animationClouds}) {
      runAnimation(model, type, 1500);
      CHECK(animationPictures > 20);
      // more of them than there are in the palette
      CHECK(std::count(std::begin(animationColors), std::end(animationColors), true) > COLOR_PALETTE_LAST);
      // a touch ends it at once, wherever it is
      CHECK(millis() - animationEnd < 200);
      CHECK(!stopAnimation && !animationActive);
      CHECK_EQ(displayMode, displayNormal);
      CHECK(!Device.sleepAnimationActive);
    }
  }
}

TEST(animation_hues_go_round_from_red) {
  const uint16_t hues[][2] = {{0, 0xf00}, {256, 0xff0}, {512, 0x0f0}, {768, 0x0ff}, {1024, 0x00f}, {1280, 0xf0f}, {1536, 0xf00}};
  for (const uint16_t* hue : hues) {
    CHECK_EQ(hueToRgb(hue[0], 255, 255), hue[1]);
    CHECK_EQ(hueToRgb((int)hue[0] - 1536, 255, 255), hue[1]);
    CHECK_EQ(hueToRgb(hue[0], 255, 0), 0);
    CHECK_EQ(hueToRgb(hue[0], 0, 255), 0xfff);
  }
  CHECK_EQ(mixRgb(0xf31, 0x2c9, 0), 0xf31);
  CHECK_EQ(mixRgb(0xf31, 0x2c9, 255), 0x2c9);
  CHECK_EQ(mixRgb(0xf00, 0x0f0, 128), 0x780);
}

TEST(animation_texts_fit) {
  byte columns[200];
  int width = renderPromoText("OPEN & CUSTOMIZABLE", columns, sizeof(columns));
  CHECK(width > 100 && width < (int)sizeof(columns) - 8);
  // the left edge of the O, and the gap after it
  CHECK_EQ(columns[0], 0x3c);
  CHECK_EQ(columns[bigFont.data[strchr(bigFont.chars, 'O') - bigFont.chars]->width], 0);
  CHECK_EQ(renderPromoText("OPEN", columns, 10), bigFont.data[strchr(bigFont.chars, 'O') - bigFont.chars]->width + 1);
}

TEST(animation_store_shows_what_its_fingers_do) {
  for (int model : {200, 128}) {
    linn::reset(model);
    Split[LEFT].transposePitch = 2;
    static PromoStage stage;
    openPromoStage(stage);
    for (byte row = 0; row < NUMROWS; ++row) CHECK_EQ(getLedDisplay(0, row, LED_LAYER_MAIN), cellOff);
    byte last = NUMCOLS - 1;
    touchPromoStage(stage, last * 256 - 64, 7 * 256);
    CHECK_EQ(stage.glow[last][7], 239);
    CHECK(stage.glow[last - 1][7] > 0 && stage.glow[last - 1][7] < 255);
    CHECK_EQ(stage.glow[last - 2][7], 0);
    uint16_t beside = stage.background[last - 2][7];
    showPromoStage(stage, 4);
    // red, brighter where it is firmer, and it fades
    CHECK_EQ(getLedRgb(last, 7, LED_LAYER_MAIN), 0xd00);
    CHECK_EQ(getLedRgb(last - 2, 7, LED_LAYER_MAIN), beside);
    CHECK_EQ(stage.glow[last][7], 179);
  }
}

TEST(animation_store_plays_to_its_end_and_starts_over) {
  static int texts;
  static bool dark;
  for (int model : {200, 128}) {
    linn::reset(model);
    srand(1);
    Device.sleepAnimationType = animationStore;
    texts = 0;
    dark = false;
    // coarse steps, since it's a minute long
    host::setMicrosPerRead(1200);
    host::setSensorReadHook([] {
      if (!animationActive) return;
      // each text starts and ends with an empty surface
      int lit = 0;
      for (byte col = 1; col < NUMCOLS; ++col) {
        for (byte row = 0; row < NUMROWS; ++row) lit += getLedRgb(col, row, LED_LAYER_MAIN) != 0;
      }
      if (dark && lit) texts += 1;
      dark = lit == 0;
      if (texts >= 7 || millis() > 600000) stopAnimation = true;
    });
    setupDone = true;
    playSleepAnimation();
    setupDone = false;
    host::setSensorReadHook(nullptr);
    host::setMicrosPerRead(1);
    // six of them, then the first again
    CHECK(texts >= 7);
    CHECK_EQ(displayMode, displayNormal);
  }
}

// how many cells differ from the background, and whether one of them isn't plain red
static int promoRedCells(const PromoStage& stage, bool& mixed) {
  int red = 0;
  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      uint16_t rgb = getLedRgb(col, row, LED_LAYER_MAIN);
      if (rgb == stage.background[col][row]) continue;
      red += 1;
      mixed |= (rgb & 0x0ff) != 0;
    }
  }
  return red;
}

TEST(animation_store_fingers_stay_red) {
  static PromoStage stage;
  static bool mixed;
  static int most, least;
  for (int model : {200, 128}) {
    linn::reset(model);
    srand(1);
    openPromoStage(stage);
    host::setMicrosPerRead(200);
    for (int part : {0, 1, 2, 3}) {
      bool chords = part == 2;
      mixed = false;
      most = 0;
      least = 100;
      host::setSensorReadHook([] {
        static int reads = 0;
        if (++reads % 16) return;
        int red = promoRedCells(stage, mixed);
        most = max(most, red);
        if (red > 0) least = min(least, red);
      });
      setupDone = true;
      animationActive = true;
      if (chords) playPromoChords(stage);
      else if (part == 3) playPromoPressure(stage);
      else playPromoSlides(stage, part == 0);
      animationActive = false;
      setupDone = false;
      host::setSensorReadHook(nullptr);
      CHECK(!mixed);
      // a slide has a trail in its row, a chord is three cells wherever it is
      if (chords) {
        CHECK_EQ(most, 3);
        CHECK_EQ(least, 3);
      }
      // at most the 13 cells up to two away
      else if (part == 3) {
        CHECK_EQ(most, 13);
        CHECK_EQ(least, 1);
      }
      else CHECK(most > 3 && most < NUMCOLS);
    }
    host::setMicrosPerRead(1);
  }
}

TEST(animation_christmas_flakes_fall_apart_from_each_other) {
  for (int model : {200, 128}) {
    linn::reset(model);
    srand(1);
    ChristmasFlake flakes[4] = {};
    // few enough for a free column to be found in a few tries
    byte count = model == 200 ? 4 : 2;
    for (byte i = 0; i < count; ++i) startChristmasFlake(flakes, count, i);
    for (int round = 0; round < 50; ++round) {
      byte i = round % count;
      // on its way down, still too near the top to share a column with
      flakes[(i + 1) % count].y = 3 * 256;
      startChristmasFlake(flakes, count, i);
      CHECK(flakes[i].col >= 1 && flakes[i].col < NUMCOLS);
      for (byte other = 0; other < count; ++other) {
        if (other != i) CHECK(abs(flakes[i].col - flakes[other].col) > 1);
      }
    }
  }
}

TEST(animation_christmas_scenery_fits_each_model) {
  for (byte row = 0; row < MAXROWS; ++row) {
    CHECK_EQ(strlen(CHRISTMAS_SCENERY_200[row]), 26);
    CHECK_EQ(strlen(CHRISTMAS_SCENERY_128[row]), 17);
    // the control column stays dark
    CHECK_EQ(CHRISTMAS_SCENERY_200[row][0], ' ');
    CHECK_EQ(CHRISTMAS_SCENERY_128[row][0], ' ');
    CHECK_EQ(strspn(CHRISTMAS_SCENERY_200[row], " *GrybTRHFW"), 26);
    CHECK_EQ(strspn(CHRISTMAS_SCENERY_128[row], " *GrybTRHFW"), 17);
  }
}

TEST(animation_christmas_house_has_a_window_and_a_door) {
  for (const char* const* scenery : {CHRISTMAS_SCENERY_200, CHRISTMAS_SCENERY_128}) {
    int windows = 0, doors = 0;
    for (byte row = 0; row < MAXROWS; ++row) {
      for (byte col = 0; scenery[row][col] != 0; ++col) {
        // one cell, and two down to the ground
        windows += scenery[row][col] == 'F' && scenery[row + 1][col] == 'H';
        doors += scenery[row][col] == 'F' && scenery[row + 1][col] == 'F' && scenery[row + 2][col] == 'W';
      }
    }
    CHECK_EQ(windows, 1);
    CHECK_EQ(doors, 1);
  }
}

TEST(animation_christmas_only_the_balls_in_the_trees_change) {
  static uint16_t picture[MAXCOLS][MAXROWS], first[MAXCOLS][MAXROWS];
  for (int model : {200, 128}) {
    linn::reset(model);
    const char* const* scenery = model == 200 ? CHRISTMAS_SCENERY_200 : CHRISTMAS_SCENERY_128;
    drawChristmasScene(first, scenery, 0);
    int wrong = 0, moved = 0, dimmest = 15, balls[3] = {};
    for (unsigned long now = 0; now < 27000; now += 70) {
      drawChristmasScene(picture, scenery, now);
      for (byte col = 1; col < NUMCOLS; ++col) {
        for (byte row = 0; row < NUMROWS; ++row) {
          uint16_t rgb = picture[col][row];
          char kind = scenery[NUMROWS - 1 - row][col];
          boolean changed = rgb != first[col][row];
          if (strchr("ryb", kind)) {
            int red = rgb >> 8, green = rgb >> 4 & 15, blue = rgb & 15;
            wrong += kind == 'r' && (green != 0 || blue != 0);
            wrong += kind == 'y' && (green == 0 || green >= red || blue != 0);
            wrong += kind == 'b' && (red >= blue || green >= blue);
            dimmest = min(dimmest, max(red, blue));
            ++balls[kind == 'r' ? 0 : kind == 'y' ? 1 : 2];
            moved += changed;
          }
          // the sky is dark, and nothing else is
          else wrong += changed || (rgb == 0) != (kind == ' ');
          // only the snow is white
          wrong += kind != 'W' && rgb != 0 && rgb % 0x111 == 0;
        }
      }
    }
    CHECK_EQ(wrong, 0);
    CHECK(dimmest >= 4);
    CHECK(balls[0] > 0 && balls[1] > 0 && balls[2] > 0);
    CHECK(moved > 100);
  }
}

TEST(animation_store_colors_flow_faster_than_clouds_for_three_seconds) {
  linn::reset();
  animationActive = true;
  setupDone = true;
  unsigned long start = millis();
  playPromoColors();
  CHECK_NEAR((long)(millis() - start), 3000, 60);
  uint16_t shown = getLedRgb(5, 5, LED_LAYER_MAIN);
  showCloudsPicture(millis() >> 2);
  uint16_t fast = getLedRgb(5, 5, LED_LAYER_MAIN);
  setupDone = false;
  animationActive = false;
  // hardly any further than the last picture that was shown
  CHECK(abs((shown >> 8) - (fast >> 8)) <= 2);
}

TEST(animation_store_pressure_is_brightest_in_the_middle) {
  static PromoStage stage;
  static int most[16];
  linn::reset();
  srand(1);
  openPromoStage(stage);
  memset(most, 0, sizeof(most));
  host::setMicrosPerRead(200);
  host::setSensorReadHook([] {
    int levels[16] = {};
    for (byte col = 1; col < NUMCOLS; ++col) {
      for (byte row = 0; row < NUMROWS; ++row) {
        uint16_t rgb = getLedRgb(col, row, LED_LAYER_MAIN);
        if (rgb != stage.background[col][row]) levels[rgb >> 8] += 1;
      }
    }
    for (int level = 0; level < 16; ++level) most[level] = max(most[level], levels[level]);
  });
  setupDone = true;
  animationActive = true;
  playPromoPressure(stage);
  CHECK_EQ(most[15], 1);
  CHECK_EQ(most[8], 4);
  CHECK_EQ(most[4], 8);

  // a sideways slide leaves a trail no longer than about four cells
  static int longest;
  longest = 0;
  host::setSensorReadHook([] {
    bool mixed = false;
    longest = max(longest, promoRedCells(stage, mixed));
  });
  playPromoSlides(stage, true);
  CHECK(longest >= 3 && longest <= 7);
  animationActive = false;
  setupDone = false;
  host::setSensorReadHook(nullptr);
  host::setMicrosPerRead(1);
}

static int midiLeft, mostMidiReads;

// how many times MIDI was handled while a picture was made: a byte is read each time, and no cells
// are scanned until that picture is shown
static int midiReadsInPicture(void (*play)()) {
  linn::reset();
  srand(1);
  for (int i = 0; i < 2000; ++i) host::feedSerial("\xfe");
  midiLeft = 0;
  mostMidiReads = 0;
  host::setMicrosPerRead(1000);
  host::setSensorReadHook([] {
    mostMidiReads = max(mostMidiReads, midiLeft - Serial.available());
    midiLeft = Serial.available();
    if (mostMidiReads > 5) stopAnimation = true;
  });
  setupDone = true;
  play();
  setupDone = false;
  stopAnimation = false;
  animationActive = false;
  host::setSensorReadHook(nullptr);
  host::setMicrosPerRead(1);
  return mostMidiReads;
}

// one more can come from the scanning itself
#define CHECK_MIDI_READS(play, expected) { \
  int reads = midiReadsInPicture([] { play; }); \
  CHECK(reads >= (expected) && reads <= (expected) + 1); }

TEST(animation_pictures_let_midi_through) {
  static PromoStage stage;
  CHECK_MIDI_READS(for (int i = 0; i < 3; ++i) showCloudsPicture(0), NUMCOLS - 1);
  CHECK_MIDI_READS(for (int i = 0; i < 3; ++i) showPromoStage(stage, 4), NUMCOLS - 1);
  CHECK_MIDI_READS(scrollPromoText("A", 0), NUMCOLS - 1);
  // the scene, and then the picture with the snow
  CHECK_MIDI_READS(playChristmasAnimation(), 2 * (NUMCOLS - 1));
}

TEST(animation_christmas_flakes_are_one_light_behind_the_scenery) {
  for (int model : {200, 128}) {
    linn::reset(model);
    uint16_t picture[MAXCOLS][MAXROWS] = {};
    ChristmasFlake flakes[2] = {};
    flakes[0].speed = flakes[1].speed = 10;
    flakes[0].col = 5;
    flakes[1].col = 9;
    // halfway between two rows
    flakes[0].y = flakes[1].y = 2 * 256 + 118;
    drawChristmasSnow(picture, flakes, 2);
    int lit = 0;
    for (byte col = 0; col < MAXCOLS; ++col) {
      for (byte row = 0; row < MAXROWS; ++row) lit += picture[col][row] != 0;
    }
    CHECK_EQ(lit, 2);
    CHECK_EQ(picture[5][5], 0x999);
    CHECK_EQ(picture[9][5], 0x999);

    picture[5][5] = 0x040;
    drawChristmasSnow(picture, flakes, 2);
    CHECK_EQ(picture[5][5], 0x040);
  }
}

TEST(sleep_waits_for_a_repaint_to_end) {
  linn::reset();
  Device.sleepActive = true;
  Device.sleepDelay = 1;
  Device.sleepAnimationType = animationNone;
  displayMode = displayNormal;
  lastTouchMoment = millis();
  startBufferedLeds();
  checkSleep(lastTouchMoment + 60001);
  CHECK_EQ(displayMode, displayNormal);
  finishBufferedLeds();
  checkSleep(lastTouchMoment + 59000);
  CHECK_EQ(displayMode, displayNormal);
  checkSleep(lastTouchMoment + 60001);
  CHECK_EQ(displayMode, displaySleep);
}
