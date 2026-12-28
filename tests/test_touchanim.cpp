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
// The animations around a touch, in a layer over the note lights.
static void beginTouchAnimations(int model, byte mode) {
  linn::reset(model);
  Global.splitActive = false;
  Split[LEFT].playedTouchMode = mode;
  Split[LEFT].colorPlayed = COLOR_RED;
  initializeTouchAnimation();
  clearDisplay();
}

static void touchAnimated(byte col, byte row, byte velocity = 127) {
  linn::select(col, row);
  sensorCell->touched = touchedCell;
  sensorCell->velocity = velocity;
  sensorCell->pressureZ = 0;
  sensorCell->lastTouch = millis();
  startTouchAnimation(col, row, calcTouchAnimationSpeed(Split[LEFT].playedTouchMode, velocity));
}

static void letGoAnimated(byte col, byte row) {
  cell(col, row).touched = untouchedCell;
}

static void nextTouchPicture() {
  host::advanceMicros(34000);
  checkTimeToRefreshTouchAnim(millis());
}

static int litAnimated(byte fromCol = 0, byte toCol = MAXCOLS) {
  int lit = 0;
  for (byte col = fromCol; col < toCol; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) lit += getLedDisplay(col, row, LED_LAYER_TOUCHANIM) != cellOff;
  }
  return lit;
}

static byte lightAnimated(byte col, byte row) {
  uint16_t rgb = getLedRgb(col, row, LED_LAYER_TOUCHANIM);
  return max(rgb >> 8, max(rgb >> 4 & 15, rgb & 15));
}

static byte redAnimated(byte col, byte row) {
  return getLedRgb(col, row, LED_LAYER_TOUCHANIM) >> 8;
}

TEST(touchanim_every_mode_goes_on_while_held_then_fades_away) {
  for (int model : {200, 128}) {
    for (byte mode = playedCrosses; mode <= playedRipple; ++mode) {
      for (byte corner = 0; corner < 3; ++corner) {
        beginTouchAnimations(model, mode);
        byte col = corner == 0 ? 1 : corner == 1 ? NUMCOLS - 1 : NUMCOLS / 2;
        byte row = corner == 0 ? 0 : corner == 1 ? NUMROWS - 1 : 3;
        touchAnimated(col, row);
        int most = 0;
        for (int i = 0; i < 90; ++i) nextTouchPicture();
        for (int i = 0; i < 90; ++i) {
          nextTouchPicture();
          most = max(most, litAnimated());
        }
        CHECK(most > (corner == 2 && mode <= playedOrbits ? 1 : 0));
        CHECK_EQ(litAnimated(0, 1), 0);
        letGoAnimated(col, row);
        for (int i = 0; i < 160; ++i) nextTouchPicture();
        CHECK_EQ(litAnimated(), 0);
        CHECK(!touchAnimationsActive);
      }
    }
  }
}

TEST(touchanim_steps_leave_a_fading_trail_and_get_dimmer_further_out) {
  beginTouchAnimations(200, playedCrosses);
  touchAnimated(12, 3);
  byte head = 15, trail = 0;
  int trails = 0, fades = 0;
  for (int i = 0; i < 39; ++i) {
    touchAnimations[0].speed = 330;
    nextTouchPicture();
    int ring = touchAnimations[0].phase / TOUCH_ANIMATION_STEP;
    for (byte away = 0; away <= 4; ++away) {
      byte red = redAnimated(12 + away, 3);
      if (away == ring) {
        CHECK(red > 0 && red <= head);
        head = red;
      }
      else if (away == ring - 1) {
        CHECK(red <= 7);
        trails += red > 0;
        fades += red < trail;
        trail = red;
      }
      else CHECK_EQ(red, 0);
    }
  }
  CHECK(trails > 8);
  CHECK(fades > 6);
  CHECK(head >= 8 && head <= 10);
}

TEST(touchanim_shapes_stay_whole_over_note_lights) {
  beginTouchAnimations(200, playedSquares);
  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      if ((col + row) % 2) setLed(col, row, COLOR_GREEN, cellOn);
    }
  }
  touchAnimated(12, 3, 1);
  int seen[5] = {};
  for (int i = 0; i < 60; ++i) {
    nextTouchPicture();
    int level[5] = {-1, -1, -1, -1, -1};
    for (byte col = 8; col <= 16; ++col) {
      for (byte row = 0; row < NUMROWS; ++row) {
        byte ring = max(abs(col - 12), abs(row - 3));
        int red = getLedRgb(col, row, LED_LAYER_COMBINED) >> 8;
        if (level[ring] == -1) level[ring] = red;
        CHECK_EQ(red, level[ring]);
      }
    }
    for (byte ring = 0; ring < 5; ++ring) {
      seen[ring] += level[ring] > 0;
      // bright enough to be seen, even far from a soft touch
      CHECK(level[ring] == 0 || level[ring] >= 4);
    }
  }
  for (int count : seen) CHECK(count > 5);
}

TEST(touchanim_only_two_expanding_ones_go_on_the_bottom_row_included) {
  beginTouchAnimations(200, playedCircles);
  touchAnimated(4, 0);
  nextTouchPicture();
  touchAnimated(12, 0);
  nextTouchPicture();
  touchAnimated(20, 0);
  for (int i = 0; i < 12; ++i) nextTouchPicture();
  int first = 0, others = 0;
  for (int i = 0; i < 40; ++i) {
    nextTouchPicture();
    first += litAnimated(0, 7);
    others += litAnimated(8) > 0;
  }
  CHECK_EQ(first, 0);
  CHECK(others > 20);
}

TEST(touchanim_leaves_the_lights_of_others_alone) {
  beginTouchAnimations(200, playedUp);
  touchAnimated(12, 1);
  nextTouchPicture();
  // as a note that comes in over MIDI lights them, one in the way of the animation
  setLed(12, 3, COLOR_BLUE, cellOn, LED_LAYER_PLAYED);
  setLed(20, 5, COLOR_BLUE, cellOn, LED_LAYER_PLAYED);
  for (int i = 0; i < 80; ++i) {
    if (i == 20) letGoAnimated(12, 1);
    nextTouchPicture();
    CHECK_EQ(getLedColor(12, 3, LED_LAYER_COMBINED), COLOR_BLUE);
    CHECK_EQ(getLedColor(20, 5, LED_LAYER_COMBINED), COLOR_BLUE);
  }
  CHECK_EQ(litAnimated(), 0);
}

TEST(touchanim_chosen_during_a_note_of_the_cell_choice_clears_its_light) {
  linn::reset();
  Split[LEFT].playedTouchMode = playedCell;
  linn::press(5, 3, 2000, 2000, 600);
  CHECK(getLedDisplay(5, 3, LED_LAYER_PLAYED) != cellOff);
  Split[LEFT].playedTouchMode = playedCircles;
  linn::release(5, 3);
  CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_PLAYED), cellOff);
}

TEST(touchanim_without_a_played_color_ends_and_black_hides_note_lights) {
  beginTouchAnimations(200, playedSquares);
  setLed(13, 3, COLOR_GREEN, cellOn);
  touchAnimated(12, 3);
  nextTouchPicture();
  Split[LEFT].colorPlayed = COLOR_OFF;
  nextTouchPicture();
  CHECK_EQ(litAnimated(), 0);
  CHECK(!touchAnimationsActive);

  Split[LEFT].colorPlayed = COLOR_BLACK;
  touchAnimated(12, 3);
  bool hidden = false;
  for (int i = 0; i < 20; ++i) {
    nextTouchPicture();
    hidden |= getLedRgb(13, 3, LED_LAYER_COMBINED) == 0;
  }
  CHECK(hidden);
}

TEST(touchanim_shapes_of_the_steps) {
  struct Shape { byte mode; byte cells[5]; };
  static const Shape shapes[] = {
    {playedCrosses, {1, 4, 4, 4, 4}},
    {playedSquares, {1, 8, 16, 24, 32}},
    {playedDiamonds, {1, 4, 8, 12, 16}},
    {playedStars, {1, 4, 4, 4, 4}},
    {playedCurtains, {8, 16, 16, 16, 16}},
    {playedTargets, {1, 4, 4, 4, 4}},
    {playedLeft, {1, 1, 1, 1, 1}},
    {playedOrbits, {2, 2, 2, 2, 2}},
  };
  for (const Shape& shape : shapes) {
    for (byte ring = 0; ring < 5; ++ring) {
      static TouchAnimationPicture picture;
      memset(&picture, 0, sizeof(picture));
      picture.current = COLOR_RED;
      TouchAnimation a = {};
      a.col = 12;
      // on the bottom row, so that each step fits and what is above it stands for what is below
      a.row = 0;
      a.mode = shape.mode;
      plotTouchAnimationRing(picture, a, ring, 255);
      int cells = 0;
      for (byte col = 0; col < MAXCOLS; ++col) {
        for (byte row = 0; row < MAXROWS; ++row) {
          cells += picture.strength[col][row] == 0 ? 0 : row == 0 || shape.mode == playedCurtains ? 1 : 2;
        }
      }
      CHECK_EQ(cells, shape.cells[ring]);
    }
  }
}

TEST(touchanim_lines_stay_one_cell_thin) {
  for (byte mode : {playedSquares, playedDiamonds, playedBlinds, playedCurtains}) {
    beginTouchAnimations(200, mode);
    touchAnimated(12, 3);
    int thick = 0;
    for (int i = 0; i < 40; ++i) {
      nextTouchPicture();
      int ring = touchAnimations[0].phase / TOUCH_ANIMATION_STEP;
      for (byte col = 1; col < NUMCOLS; ++col) {
        for (byte row = 0; row < NUMROWS; ++row) {
          int right = abs(col - 12), up = abs(row - 3);
          int away = mode == playedSquares ? max(right, up) : mode == playedDiamonds ? right + up : mode == playedBlinds ? up : right;
          thick += away != ring && redAnimated(col, row) > 0;
        }
      }
    }
    CHECK_EQ(thick, 0);
  }
}

TEST(touchanim_circles_are_clean_rings_at_every_size) {
  beginTouchAnimations(200, playedCircles);
  // those of full strength, and all of them, in the part of the circle above and right of its center
  static const byte full[5] = {1, 2, 2, 5, 4};
  static const byte lit[5] = {1, 2, 4, 5, 9};
  for (byte ring = 0; ring < 5; ++ring) {
    static TouchAnimationPicture picture;
    memset(&picture, 0, sizeof(picture));
    TouchAnimation a = {};
    a.col = 12;
    a.mode = playedCircles;
    plotTouchAnimationRing(picture, a, ring, 255);
    int bright = 0, seen = 0;
    for (byte right = 0; right < 8; ++right) {
      for (byte up = 0; up < 8; ++up) {
        byte strength = picture.strength[12 + right][up];
        bright += strength > 220;
        seen += strength != 0;
        CHECK(strength == 0 || fabsf(hypotf(right, up) - ring) < 0.7f);
      }
    }
    CHECK_EQ(bright, full[ring]);
    CHECK_EQ(seen, lit[ring]);
  }
}

TEST(touchanim_sparkles_are_seen_in_a_corner) {
  int missing = 0;
  for (bool last : {false, true}) {
    beginTouchAnimations(200, playedSparkles);
    byte col = last ? NUMCOLS - 1 : 1, row = last ? NUMROWS - 1 : 0;
    touchAnimated(col, row);
    for (int i = 0; i < 100; ++i) {
      nextTouchPicture();
      int ring = touchAnimations[0].phase / TOUCH_ANIMATION_STEP;
      // the one in the row and the one in the column that are on the surface
      int inColumn = 0, inRow = 0;
      for (byte r = 0; r < NUMROWS; ++r) inColumn += redAnimated(last ? col - ring : col + ring, r) > 0;
      for (byte c = 1; c < NUMCOLS; ++c) inRow += redAnimated(c, last ? row - ring : row + ring) > 0;
      missing += inColumn == 0;
      missing += inRow == 0;
    }
  }
  CHECK_EQ(missing, 0);
}

TEST(touchanim_goes_faster_with_more_pressure) {
  int phase[2];
  for (byte hard = 0; hard < 2; ++hard) {
    beginTouchAnimations(200, playedRight);
    touchAnimated(1, 3, 60);
    cell(1, 3).pressureZ = hard ? 1000 : 50;
    for (int i = 0; i < 15; ++i) nextTouchPicture();
    phase[hard] = touchAnimations[0].phase;
  }
  CHECK(phase[1] > phase[0] * 5 / 4);
}

TEST(touchanim_is_brighter_for_a_harder_touch) {
  byte level[2];
  for (byte hard = 0; hard < 2; ++hard) {
    beginTouchAnimations(200, playedUp);
    touchAnimated(12, 3, hard ? 127 : 1);
    level[hard] = redAnimated(12, 3);
  }
  CHECK_EQ(level[1], 15);
  CHECK(level[0] >= 7 && level[0] < 10);
}

TEST(touchanim_another_choice_over_midi_leaves_nothing_behind) {
  beginTouchAnimations(200, playedBlinds);
  touchAnimated(12, 3);
  for (int i = 0; i < 5; ++i) nextTouchPicture();
  CHECK(litAnimated() > 20);
  linn::midiInNrpn(61, playedRipple, 0);
  CHECK_EQ(Split[LEFT].playedTouchMode, playedRipple);
  linn::midiInNrpn(61, playedRipple + 1, 0);
  CHECK_EQ(Split[LEFT].playedTouchMode, playedRipple);
  linn::midiInNrpn(61, playedCell, 0);
  letGoAnimated(12, 3);
  for (int i = 0; i < 60; ++i) nextTouchPicture();
  CHECK_EQ(litAnimated(), 0);
}

TEST(touchanim_more_touches_than_there_is_room_for) {
  beginTouchAnimations(200, playedRight);
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS + 4; ++i) {
    touchAnimated(1 + i, i % NUMROWS);
    nextTouchPicture();
  }
  // the newest ones are all in
  int newest = 0;
  for (TouchAnimation& a : touchAnimations) newest += a.strength != 0 && a.col > 4;
  CHECK_EQ(newest, MAX_TOUCH_ANIMATIONS);
  CHECK(redAnimated(MAX_TOUCH_ANIMATIONS + 4, (MAX_TOUCH_ANIMATIONS + 3) % NUMROWS) > 0);
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS + 4; ++i) letGoAnimated(1 + i, i % NUMROWS);
  for (int i = 0; i < 120; ++i) nextTouchPicture();
  CHECK_EQ(litAnimated(), 0);
}

TEST(touchanim_starts_with_a_touch_and_follows_a_slide_without_leftovers) {
  linn::reset();
  Split[LEFT].playedTouchMode = playedUp;
  linn::press(5, 3, 2000, 2000, 600);
  CHECK(touchAnimationsActive);
  CHECK(getLedRgb(5, 3, LED_LAYER_TOUCHANIM) != 0);
  linn::release(5, 3);

  // a note that lit its cell before an animation was chosen, taken over by the next cell
  linn::reset();
  Split[LEFT].playedTouchMode = playedCell;
  linn::press(5, 3, 2000, 2000, 600);
  CHECK(getLedDisplay(5, 3, LED_LAYER_PLAYED) != cellOff);
  Split[LEFT].playedTouchMode = playedCircles;
  linn::select(6, 3);
  cell(5, 3).pendingReleaseCount = 1;
  handleSlideTransferCandidate(5);
  CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_PLAYED), cellOff);
}

TEST(touchanim_no_picture_while_the_display_is_painted) {
  beginTouchAnimations(200, playedBlinds);
  touchAnimated(12, 3);
  for (int i = 0; i < 3; ++i) nextTouchPicture();
  int phase = touchAnimations[0].phase;
  startBufferedLeds();
  nextTouchPicture();
  CHECK_EQ(touchAnimations[0].phase, phase);
  finishBufferedLeds();
  nextTouchPicture();
  CHECK(touchAnimations[0].phase != phase);

  // leaving the display ends them all
  initializeTouchAnimation();
  CHECK_EQ(litAnimated(), 0);
  touchAnimated(3, 3);
  nextTouchPicture();
  int records = 0;
  for (TouchAnimation& a : touchAnimations) records += a.strength != 0;
  CHECK_EQ(records, 1);
}

TEST(touchanim_lines_dim_away_from_the_touch_and_beams_reach_the_edge) {
  beginTouchAnimations(200, playedBlinds);
  touchAnimated(3, 3);
  nextTouchPicture();
  nextTouchPicture();
  byte row = 3 + touchAnimations[0].phase / TOUCH_ANIMATION_STEP;
  CHECK(redAnimated(3, row) > redAnimated(10, row) && redAnimated(10, row) > redAnimated(20, row));

  beginTouchAnimations(200, playedCurtains);
  touchAnimated(12, 0);
  nextTouchPicture();
  byte col = 12 + touchAnimations[0].phase / TOUCH_ANIMATION_STEP;
  CHECK(redAnimated(col, 0) > redAnimated(col, 3) && redAnimated(col, 3) > redAnimated(col, 7));

  beginTouchAnimations(200, playedRight);
  touchAnimated(3, 3);
  nextTouchPicture();
  CHECK(redAnimated(NUMCOLS - 1, 3) > 0);
  CHECK(redAnimated(4, 3) > redAnimated(NUMCOLS - 1, 3));
}

TEST(touchanim_released_ones_make_place_first_and_fade) {
  beginTouchAnimations(200, playedCircles);
  touchAnimated(4, 3);
  nextTouchPicture();
  touchAnimated(12, 3);
  letGoAnimated(12, 3);
  // one that doesn't expand leaves both alone
  Split[LEFT].playedTouchMode = playedUp;
  touchAnimated(8, 3);
  for (int i = 0; i < 2; ++i) CHECK(!touchAnimations[i].dropped);
  Split[LEFT].playedTouchMode = playedCircles;
  touchAnimated(20, 3);
  CHECK(!touchAnimations[0].dropped);
  CHECK(touchAnimations[1].dropped);
  byte strength = touchAnimations[1].strength;
  nextTouchPicture();
  CHECK(touchAnimations[1].strength > 0 && touchAnimations[1].strength < strength);
  // the same cell again takes over its record, in full
  touchAnimated(12, 3);
  CHECK(!touchAnimations[1].dropped);
  CHECK_EQ(touchAnimations[1].strength, strength);
}

TEST(touchanim_each_split_in_its_color_and_the_strongest_on_top) {
  beginTouchAnimations(200, playedUp);
  Global.splitActive = true;
  Global.splitPoint = 12;
  Split[RIGHT].playedTouchMode = playedUp;
  Split[RIGHT].colorPlayed = COLOR_BLUE;
  touchAnimated(3, 0);
  touchAnimated(20, 0);
  nextTouchPicture();
  CHECK_EQ(getLedRgb(3, 5, LED_LAYER_TOUCHANIM) & 0x00f, 0);
  CHECK_EQ(getLedRgb(20, 5, LED_LAYER_TOUCHANIM) & 0xf00, 0);
  CHECK(getLedRgb(20, 5, LED_LAYER_TOUCHANIM) != 0);

  static TouchAnimationPicture picture;
  memset(&picture, 0, sizeof(picture));
  picture.current = COLOR_RED;
  plotTouchAnimation(picture, 5, 5, 200);
  picture.current = COLOR_BLUE;
  plotTouchAnimation(picture, 5, 5, 100);
  CHECK_EQ(picture.color[5][5], COLOR_RED);
  CHECK_EQ(picture.strength[5][5], 200);
  // light only adds up with light
  picture.current = TOUCH_ANIMATION_LIGHT;
  plotTouchAnimation(picture, 6, 5, 100);
  picture.current = COLOR_RED;
  plotTouchAnimation(picture, 6, 5, 90);
  CHECK_EQ(picture.color[6][5], TOUCH_ANIMATION_LIGHT);
  CHECK_EQ(picture.strength[6][5], 100);
  plotTouchAnimation(picture, 6, 5, 150);
  CHECK_EQ(picture.color[6][5], COLOR_RED);
  CHECK_EQ(picture.strength[6][5], 150);
}

// from a cell into the next one, as a finger does
static void slideAnimated(byte fromCol, byte toCol, byte row) {
  linn::touch(toCol, row, 600);
  linn::select(toCol, row);
  cell(fromCol, row).pendingReleaseCount = 1;
  cellTouched(touchedCell);
  handleSlideTransferCandidate(fromCol);
}

TEST(touchanim_trail_fades_behind_a_slide) {
  for (int model : {200, 128}) {
    linn::reset(model);
    Split[LEFT].playedTouchMode = playedTrail;
    Split[LEFT].colorPlayed = COLOR_RED;
    linn::press(3, 3, 2000, 2000, 600);
    initializeLedsLayer(LED_LAYER_MAIN);
    byte still = redAnimated(3, 3);
    for (byte col = 4; col <= 6; ++col) {
      for (int i = 0; i < 3; ++i) nextTouchPicture();
      CHECK_EQ(redAnimated(col - 1, 3), still);
      slideAnimated(col - 1, col, 3);
    }
    nextTouchPicture();
    CHECK_EQ(redAnimated(6, 3), still);
    CHECK(lightAnimated(5, 3) < still && lightAnimated(5, 3) > lightAnimated(4, 3) && lightAnimated(4, 3) > lightAnimated(3, 3));
    // the finger's own cell stands out
    CHECK(lightAnimated(5, 3) * 3 <= still * 2);
    CHECK(redAnimated(3, 3) > 0);
    CHECK_EQ(litAnimated(), 4);
    for (int i = 0; i < 40; ++i) nextTouchPicture();
    CHECK_EQ(litAnimated(), 1);
    letGoAnimated(6, 3);
    nextTouchPicture();
    CHECK(redAnimated(6, 3) > 0 && redAnimated(6, 3) < still);
    for (int i = 0; i < 40; ++i) nextTouchPicture();
    CHECK_EQ(litAnimated(), 0);
    CHECK(!touchAnimationsActive);
  }
}

// a held note keeps its light, however many cells a slide fades behind it
TEST(touchanim_long_trail_leaves_a_held_note_lit) {
  beginTouchAnimations(200, playedTrail);
  touchAnimated(1, 6);
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS + 4; ++i) {
    touchAnimated(2 + i, 3);
    letGoAnimated(2 + i, 3);
  }
  nextTouchPicture();
  CHECK_EQ(redAnimated(1, 6), 15);
}

TEST(touchanim_glow_grows_with_pressure_and_moves_with_a_slide) {
  linn::reset();
  Split[LEFT].playedTouchMode = playedGlow;
  Split[LEFT].colorPlayed = COLOR_RED;
  linn::press(8, 3, 2000, 2000, 600);
  initializeLedsLayer(LED_LAYER_MAIN);
  int lit[2];
  byte beside[2];
  for (byte hard = 0; hard < 2; ++hard) {
    cell(8, 3).pressureZ = hard ? 1016 : 0;
    for (int i = 0; i < 25; ++i) nextTouchPicture();
    lit[hard] = litAnimated();
    beside[hard] = redAnimated(9, 3);
  }
  CHECK_EQ(lit[0], 1);
  CHECK_EQ(lit[1], 9);
  CHECK(beside[1] > beside[0] && beside[1] < redAnimated(8, 3));
  CHECK(redAnimated(9, 4) < beside[1]);

  // also around a note that started softly
  findTouchAnimation(8, 3)->strength = 144;
  nextTouchPicture();
  CHECK_EQ(litAnimated(), 9);
  CHECK(redAnimated(9, 3) < redAnimated(8, 3));

  // the finger's cell doesn't wait for the next picture
  slideAnimated(8, 10, 3);
  CHECK(redAnimated(10, 3) > 0);
  slideAnimated(10, 9, 3);
  nextTouchPicture();
  int left = 0;
  for (byte row = 0; row < NUMROWS; ++row) left += redAnimated(7, row) > 0;
  CHECK_EQ(left, 0);
  CHECK(lightAnimated(9, 3) > lightAnimated(8, 3) && lightAnimated(10, 3) == lightAnimated(8, 3));

  byte before = redAnimated(9, 3);
  letGoAnimated(9, 3);
  nextTouchPicture();
  nextTouchPicture();
  CHECK(redAnimated(9, 3) > 0 && redAnimated(9, 3) < before);
  for (int i = 0; i < 15; ++i) nextTouchPicture();
  CHECK_EQ(litAnimated(), 0);
}

TEST(touchanim_ripple_goes_out_once_and_further_for_a_harder_note) {
  int reached[2] = {0, 0};
  for (byte hard = 0; hard < 2; ++hard) {
    beginTouchAnimations(200, playedRipple);
    touchAnimated(12, 3, hard ? 127 : 1);
    byte last = 15;
    int brighter = 0;
    for (int i = 0; i < 40; ++i) {
      nextTouchPicture();
      for (byte away = 1; away < 8; ++away) {
        byte red = redAnimated(12 + away, 3);
        if (red == 0) continue;
        brighter += red > last;
        last = red;
        reached[hard] = max(reached[hard], (int)away);
      }
    }
    CHECK_EQ(brighter, 0);
    // only the note itself, for as long as it's held
    for (int i = 0; i < 60; ++i) {
      nextTouchPicture();
      CHECK_EQ(litAnimated(), 1);
    }
    CHECK(redAnimated(12, 3) > 0);
    letGoAnimated(12, 3);
    nextTouchPicture();
    CHECK_EQ(litAnimated(), 0);
  }
  CHECK_EQ(reached[0], 2);
  CHECK_EQ(reached[1], 5);
}

// what a cell shows of the light, over a green note or over none
static uint16_t lightShown(int light, uint16_t note) {
  setLedRgb(5, 5, note, note ? cellOn : cellOff, LED_LAYER_MAIN);
  showTouchAnimationLight(5, 5, light);
  return getLedRgb(5, 5, LED_LAYER_COMBINED);
}

TEST(touchanim_light_covers_a_note_more_the_stronger_it_is) {
  beginTouchAnimations(200, playedGlow);
  int lastWhite = 0;
  for (int light = TOUCH_ANIMATION_DIMMEST; light <= 255; light += 13) {
    uint16_t over = lightShown(light, 0x0f0);
    int white = over & 15;
    CHECK(white >= lastWhite);
    lastWhite = white;
    // never darker than the light alone, so there's no hole where a note was
    uint16_t alone = lightShown(light, 0);
    CHECK((over >> 4 & 15) >= (alone >> 4 & 15) && white >= (alone & 15));
  }
  CHECK_EQ(lightShown(TOUCH_ANIMATION_DIMMEST, 0x0f0) >> 4 & 15, 14);
  CHECK_EQ(lightShown(255, 0x0f0), lightShown(255, 0));
  // half the light already takes over most of the note
  CHECK((lightShown(128, 0x0f0) & 15) * 4 >= (lightShown(255, 0) & 15) * 3 - 1);
}

TEST(touchanim_light_of_several_adds_up_but_not_over_a_finger) {
  beginTouchAnimations(200, playedGlow);
  touchAnimated(8, 3);
  cell(8, 3).pressureZ = 1016;
  for (int i = 0; i < 25; ++i) nextTouchPicture();
  byte one = lightAnimated(9, 3);
  CHECK_EQ(lightAnimated(8, 4), one);
  CHECK_EQ(lightAnimated(8, 2), one);
  touchAnimated(10, 3, 20);
  cell(10, 3).pressureZ = 1016;
  for (int i = 0; i < 25; ++i) nextTouchPicture();
  CHECK(lightAnimated(9, 3) > one);
  CHECK_EQ(lightAnimated(7, 3), one);
  touchAnimated(9, 3, 1);
  nextTouchPicture();
  // the played color, red, without any white in it
  CHECK(redAnimated(9, 3) > 0);
  CHECK_EQ(getLedRgb(9, 3, LED_LAYER_TOUCHANIM) & 0xff, 0);
}

TEST(touchanim_only_those_that_follow_the_finger_are_white) {
  for (byte mode = playedCrosses; mode <= playedRipple; ++mode) {
    beginTouchAnimations(200, mode);
    touchAnimated(12, 3);
    cell(12, 3).pressureZ = 1016;
    boolean white = false;
    for (int i = 0; i < 40; ++i) {
      if (i == 35) letGoAnimated(12, 3);
      nextTouchPicture();
      for (byte col = 1; col < NUMCOLS; ++col) {
        for (byte row = 0; row < NUMROWS; ++row) white |= (getLedRgb(col, row, LED_LAYER_TOUCHANIM) & 0xff) != 0;
      }
    }
    CHECK_EQ(white, mode >= playedTrail);
  }
}

TEST(touchanim_names_fit_the_screen) {
  for (int model : {200, 128}) {
    for (byte mode = playedTrail; mode <= playedRipple; ++mode) {
      linn::reset(model);
      Split[LEFT].playedTouchMode = mode;
      paintPlayedTouchModeDisplay(LEFT);
      int lit = 0, last = 0;
      for (byte row = 0; row < NUMROWS; ++row) lit += getLedDisplay(1, row, LED_LAYER_MAIN) != cellOff;
      // the last column shows the splits
      for (byte row = 0; row < NUMROWS - 1; ++row) last += getLedDisplay(NUMCOLS - 1, row, LED_LAYER_MAIN) != cellOff;
      CHECK(lit > 0);
      CHECK_EQ(last, 0);
    }
  }
}
