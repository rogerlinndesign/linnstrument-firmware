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
// The order the DMA engine plays the LED records in (tta_led_tape.h) and what it shows of the LEDs.
#include "tta_led_tape.h"

extern bool tta_led_low_power;    // in arduino_mock.cpp

TEST(led_tape_plays_every_phase_after_a_dark_gap) {
  int dark = 0, last = -1;
  int shown[TTA_LED_PHASES] = {0};
  for (uint16_t slot = 0; slot < TTA_TAPE_SLOTS; ++slot) {
    byte phase = tta_tape_slot_phase(slot);
    if (phase == TTA_TAPE_DARK) {
      CHECK_EQ(last, -1);
      CHECK(!tta_tape_slot_holds(slot));
      dark += 1;
      continue;
    }
    CHECK(phase >= last && phase < TTA_LED_PHASES);
    CHECK_EQ(tta_tape_slot_holds(slot), phase == last);
    if (phase < TTA_LED_PHASES) shown[phase] += 1;
    last = phase;
  }
  CHECK_EQ(dark, 2);
  // a level is lit for as many slots as its number
  for (int phase = 0; phase < (int)TTA_LED_PHASES; ++phase) CHECK_EQ(shown[phase], 1 << phase);
}

TEST(led_colors_read_back_as_they_were_set) {
  linn::reset();
  for (byte color = COLOR_RED; color <= COLOR_PALETTE_LAST; ++color) {
    setLed(5, 3, color, cellOn);
    CHECK_EQ(getLedColor(5, 3, LED_LAYER_MAIN), color);
    CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_MAIN), cellOn);
  }
  setLed(5, 3, COLOR_OFF, cellOn);
  CHECK_EQ(getLedColor(5, 3, LED_LAYER_MAIN), COLOR_OFF);
}

// text over MIDI takes its color as it is sent
TEST(led_colors_after_the_last_one_are_off) {
  linn::reset();
  for (int color : {COLOR_PALETTE_LAST + 1, 100, 127}) {
    setLed(5, 3, COLOR_RED, cellOn);
    setLed(5, 3, color, cellOn);
    CHECK_EQ(getLedColor(5, 3, LED_LAYER_MAIN), COLOR_OFF);
    CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_MAIN), cellOff);
  }
}

TEST(led_display_cleared_at_once_forgets_the_old_lights) {
  linn::reset();
  setLed(5, 3, COLOR_RED, cellOn);
  for (byte i = 0; i < NUMCOLS; ++i) refreshLedColumn(micros());
  CHECK(tta_led[5 * MAXROWS + 3] != 0);
  clearDisplayImmediately();
  CHECK_EQ(tta_led[5 * MAXROWS + 3], 0);
}

// a reset in Global Settings turns low power off without applying the intervals
TEST(led_low_power_follows_its_setting) {
  linn::reset();
  Device.operatingLowPower = true;
  refreshLedColumn(micros());
  CHECK(tta_led_low_power);
  Device.operatingLowPower = false;
  refreshLedColumn(micros());
  CHECK(!tta_led_low_power);
}

// 0xRGB
TEST(led_colors_are_lit_at_full_strength) {
  linn::reset();
  const uint16_t levels[][2] = {
    {COLOR_RED, 0xf00}, {COLOR_YELLOW, 0xff0}, {COLOR_GREEN, 0x0f0}, {COLOR_CYAN, 0x0ff}, {COLOR_BLUE, 0x00f},
    {COLOR_MAGENTA, 0xf0f}, {COLOR_WHITE, 0x8ff}, {COLOR_ORANGE, 0xf80}, {COLOR_LIME, 0x8f0}, {COLOR_PINK, 0xf88},
    {COLOR_AMBER, 0xfb0}, {COLOR_TEAL, 0x0f8}, {COLOR_SKY_BLUE, 0x08f}, {COLOR_VIOLET, 0x80f}, {COLOR_ROSE, 0xf08}, {COLOR_MINT, 0x4b8}};
  for (const uint16_t* level : levels) {
    setLed(5, 3, level[0], cellOn);
    for (byte i = 0; i < NUMCOLS; ++i) refreshLedColumn(micros());
    CHECK_EQ(tta_led[5 * MAXROWS + 3], level[1]);
  }
}

TEST(led_any_color_reaches_the_engine_and_is_stored_as_the_nearest) {
  linn::reset();
  for (uint16_t rgb : {0x000, 0x001, 0x7a3, 0xffe}) {
    setLedRgb(5, 3, rgb, cellOn, LED_LAYER_CUSTOM1);
    CHECK_EQ(getLedRgb(5, 3, LED_LAYER_CUSTOM1), rgb);
    CHECK_EQ(getLedDisplay(5, 3, LED_LAYER_CUSTOM1), cellOn);
    for (byte i = 0; i < NUMCOLS; ++i) refreshLedColumn(micros());
    CHECK_EQ(tta_led[5 * MAXROWS + 3], rgb);
  }
  const uint16_t nearest[][2] = {{0x000, COLOR_BLACK}, {0xe11, COLOR_RED}, {0xef1, COLOR_YELLOW}, {0x1e8, COLOR_TEAL}, {0x9ef, COLOR_WHITE}};
  for (const uint16_t* color : nearest) {
    setLedRgb(5, 3, color[0], cellOn, LED_LAYER_CUSTOM1);
    storeCustomLedLayer(1);
    CHECK_EQ(Device.customLeds[1][3 * MAXCOLS + 5], color[1] << 3 | cellOn);
  }
}
