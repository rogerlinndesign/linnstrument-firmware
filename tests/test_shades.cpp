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
// Values shown by how bright a light is: the end of a fader, the pressure bar and the steps of the sequencer.

static int levelOf(byte col, byte row, byte layer) {
  uint16_t rgb = getLedRgb(col, row, layer);
  return max(rgb >> 8, max(rgb >> 4 & 15, rgb & 15));
}

// the sum of the levels in a row, or -1 when a light isn't as bright as the one to its left allows
static int barLevel(byte row) {
  int sum = 0;
  boolean ended = false;
  for (byte col = 1; col < NUMCOLS; ++col) {
    int level = levelOf(col, row, LED_LAYER_MAIN);
    if (ended && level != 0) return -1;
    ended |= level < 15;
    sum += level;
  }
  return sum;
}

TEST(shades_fader_shows_the_values_between_two_cells) {
  for (int model : {200, 128}) {
    linn::reset(model);
    int cc = Split[LEFT].ccForFader[5];
    int last = 0, steps = 0, wrong = 0;
    for (int value = 0; value <= 127; ++value) {
      ccFaderValues[LEFT][cc] = value;
      paintCCFaderDisplayRow(LEFT, 5, COLOR_GREEN, cc, 1, NUMCOLS - 2);
      int sum = barLevel(5);
      wrong += sum < last;
      steps += sum > last;
      last = sum;
      if (value == 0) CHECK_EQ(sum, 15);
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(last, 15 * (NUMCOLS - 1));
    CHECK(steps > 3 * NUMCOLS);
  }
}

// what's under the low row's fader doesn't show through where it's empty
TEST(shades_low_row_fader_is_black_after_its_end) {
  linn::reset();
  int cc = Split[LEFT].ccForLowRow;
  for (byte col = 1; col < NUMCOLS; ++col) setLed(col, 0, COLOR_RED, cellOn);
  ccFaderValues[LEFT][cc] = 64;
  paintCCFaderDisplayRow(LEFT, 0, COLOR_BLUE, cc, 1, NUMCOLS - 2, LED_LAYER_LOWROW);
  CHECK_EQ(getLedRgb(1, 0, LED_LAYER_COMBINED), 0x00f);
  CHECK_EQ(getLedRgb(NUMCOLS - 1, 0, LED_LAYER_COMBINED), 0x000);
}

TEST(shades_pressure_bar_shows_the_pressure_between_two_cells) {
  for (int model : {200, 128}) {
    linn::reset(model);
    linn::select(5, 3);
    int last = 0, steps = 0, wrong = 0;
    for (int pressure = 0; pressure <= 1016; ++pressure) {
      sensorCell->pressureZ = pressure;
      paintLowRowPressureBar();
      int sum = barLevel(0);
      wrong += sum < last;
      steps += sum > last;
      last = sum;
      if (pressure == 0) CHECK_EQ(sum, 15);
    }
    CHECK_EQ(wrong, 0);
    CHECK_EQ(last, 15 * (NUMCOLS - 1));
    CHECK(steps > 10 * (NUMCOLS - 2));
  }
}

TEST(shades_sequencer_step_is_as_bright_as_its_velocity) {
  for (SequencerView view : {sequencerDrums, sequencerScales}) {
    linn::reset();
    Split[LEFT].sequencerView = view;
    StepSequencerState& state = seqState[LEFT];
    StepEvent& event = state.getCurrentPatternStep(0).events[0];
    int last = 0, steps = 0, wrong = 0;
    for (int velocity = 1; velocity <= 127; ++velocity) {
      event.setNewEvent(state.getRowNoteNum(2), velocity, 24, 64, 3);
      state.paintCurrentPatternStep(0);
      int level = levelOf(1, 3, LED_LAYER_MAIN);
      wrong += level < max(last, 1);
      // the accent color takes over at full brightness
      if (velocity == 96) CHECK_EQ(getLedRgb(1, 3, LED_LAYER_MAIN), paletteColorToRgb[Split[LEFT].colorMain]);
      if (velocity > 96) wrong += getLedRgb(1, 3, LED_LAYER_MAIN) != paletteColorToRgb[Split[LEFT].colorAccent];
      steps += level > last;
      last = level;
    }
    CHECK_EQ(wrong, 0);
    CHECK(steps >= 14);
  }
}

TEST(shades_of_no_color_are_off) {
  linn::reset();
  for (int color : {COLOR_OFF, COLOR_PALETTE_LAST + 1, 127}) {
    setLed(5, 3, COLOR_RED, cellOn);
    setLedStrength(5, 3, color, 128, cellOn, LED_LAYER_MAIN);
    CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_MAIN), cellOff);
  }
}
