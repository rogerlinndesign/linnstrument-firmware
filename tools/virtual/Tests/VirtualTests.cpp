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
// Tests for the Virtual LinnStrument's own code, the parts the firmware's desktop tests can't
// reach: tracking fingers, the surface, the engine's pace and the firmware bridge.
//   VirtualTests [NAME]   runs the tests whose name contains NAME, or all of them
#if defined(__APPLE__)
// before JUCE, whose Point the system's would clash with
#include <CoreFoundation/CoreFoundation.h>
#endif
#include <JuceHeader.h>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include "Choices.h"
#include "Commands.h"
#include "Engine.h"
#include "Firmware/FirmwareBridge.h"
#include "LinnLookAndFeel.h"
#include "Surface.h"
#include "TouchTracker.h"

namespace {

// the suite the test bodies below run in, for their expect calls
juce::UnitTest* current = nullptr;
void expect(bool condition, const juce::String& what) { current->expect(condition, what); }
void expectNear(double value, double expected, double tolerance, const juce::String& what) {
  current->expectWithinAbsoluteError(value, expected, tolerance, what);
}
#define CHECK(condition) expect((condition), #condition)
#define CHECK_NEAR(value, expected, tolerance) expectNear((value), (expected), (tolerance), #value)

// every test is a function with a name; each suite below runs a group of them
struct Case {
  const char* name;
  void (*run)();
};

// ---------------------------------------------------------------------------------------------
// fingers

struct Recorder {
  std::vector<juce::String> log;
  TouchTracker tracker;
  Recorder() {
    tracker.press = [this](const TouchTracker::Cell& c) { log.push_back("press " + juce::String(c.col) + " " + juce::String(c.row)); };
    tracker.move = [this](const TouchTracker::Cell& c) { log.push_back("move " + juce::String(c.col) + " " + juce::String(c.row)); };
    tracker.release = [this](int col, int row) { log.push_back("release " + juce::String(col) + " " + juce::String(row)); };
    tracker.slide = [this](const TouchTracker::Cell& from, const TouchTracker::Cell& to) {
      log.push_back("slide " + juce::String(from.col) + " " + juce::String(from.row) + " to " + juce::String(to.col));
      return slides;
    };
  }
  bool slides = true;
  juce::String take() {
    auto text = juce::StringArray(log.data(), (int) log.size()).joinIntoString(", ");
    log.clear();
    return text;
  }
};

TouchTracker::Cell cell(int col, int row) {
  TouchTracker::Cell c;
  c.col = col;
  c.row = row;
  c.xFraction = c.yFraction = 0.5f;
  return c;
}

void fingers_play_their_own_cells() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.down(2, cell(5, 4), false);
  r.tracker.up(1);
  CHECK(r.take() == "press 3 2, press 5 4, release 3 2");
  r.tracker.up(2);
  CHECK(r.take() == "release 5 4");
}

void a_slide_presses_the_next_cell_before_letting_go_of_the_last() {
  Recorder r;
  r.slides = false;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.drag(1, cell(3, 2));
  r.tracker.drag(1, cell(4, 2));
  r.tracker.up(1);
  CHECK(r.take() == "press 3 2, move 3 2, slide 3 2 to 4, press 4 2, release 3 2, release 4 2");
}

void a_cell_stays_down_while_another_finger_is_on_it() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.down(2, cell(3, 2), false);
  r.tracker.up(1);
  CHECK(r.take() == "press 3 2, press 3 2");
  r.tracker.up(2);
  CHECK(r.take() == "release 3 2");
}

void moving_into_the_next_cell_of_a_row_slides() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.drag(1, cell(4, 2));
  r.tracker.drag(1, cell(4, 2));
  r.tracker.up(1);
  CHECK(r.take() == "press 3 2, slide 3 2 to 4, move 4 2, release 4 2");
}

void a_move_that_cannot_slide_is_a_press_and_a_release() {
  Recorder r;
  r.slides = false;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.drag(1, cell(4, 2));
  CHECK(r.take() == "press 3 2, slide 3 2 to 4, press 4 2, release 3 2");
}

void moving_to_another_row_or_further_does_not_slide() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.drag(1, cell(3, 3));
  r.tracker.drag(1, cell(5, 3));
  CHECK(r.take() == "press 3 2, press 3 3, release 3 2, press 5 3, release 3 3");
}

void a_cell_another_finger_holds_does_not_slide_away() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.down(2, cell(3, 2), false);
  r.tracker.drag(1, cell(4, 2));
  CHECK(r.take() == "press 3 2, press 3 2, press 4 2");
}

void sliding_off_a_shared_cell_leaves_it_down() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.down(2, cell(3, 2), false);
  r.tracker.drag(1, cell(4, 2));
  CHECK(r.take() == "press 3 2, press 3 2, press 4 2");
}

void a_latched_cell_stays_down_until_touched_again() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), true);
  r.tracker.up(1);
  CHECK(r.take() == "press 3 2");
  CHECK(r.tracker.isLatched(3, 2));
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.up(1);
  CHECK(r.take() == "release 3 2");
  CHECK(!r.tracker.isLatched(3, 2));
}

// a finger holds the cell while the keyboard latches it and lets it go again: the finger keeps it
void the_keyboard_lets_go_only_of_a_cell_no_finger_holds() {
  Recorder r;
  r.tracker.down(1, cell(3, 2), false);
  r.tracker.toggle(cell(3, 2));
  r.tracker.toggle(cell(3, 2));
  CHECK(r.take() == "press 3 2, press 3 2");
  r.tracker.up(1);
  CHECK(r.take() == "release 3 2");
}

void the_keyboard_toggles_a_cell() {
  Recorder r;
  r.tracker.toggle(cell(3, 2));
  r.tracker.toggle(cell(3, 2));
  CHECK(r.take() == "press 3 2, release 3 2");
}

// ---------------------------------------------------------------------------------------------
// the instrument, booted once as a 128 for every test that needs one

// its flash in a folder of its own, so that the app's saved settings never reach the tests
// one of its own for each run of the tests, so that shares run side by side never store into the
// flash file another is reading
juce::File testFlash() {
  static const juce::String run = juce::String::toHexString(juce::Random::getSystemRandom().nextInt64());
  return juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("VirtualTestsFlash-" + run);
}

// stopped before the program ends, so that its thread never runs into the shutdown
Engine* started = nullptr;

Engine& engine() {
  static Engine* running = [] {
    auto* e = new Engine();
    testFlash().deleteRecursively();
    e->flashFolder = testFlash();
    e->start(128);
    started = e;
    return e;
  }();
  return *running;
}

bool waitFor(std::function<bool()> condition) {
  for (int i = 0; i < 200; ++i) {
    if (condition()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return false;
}

// a tap that waits for the firmware to see it and to let go of it
void tapCell(Engine& e, int col, int row) {
  e.press(col, row, 0.5f, 0.5f);
  CHECK(waitFor([&] { return e.firmware().cellHeld(col, row); }));
  e.release(col, row);
  CHECK(waitFor([&] { return !e.firmware().cellHeld(col, row); }));
}

std::vector<int> padColours(Engine& e) {
  std::vector<int> all;
  for (int col = 1; col < 17; ++col)
    for (int row = 0; row < 8; ++row) all.push_back(e.firmware().led(col, row).color);
  return all;
}

// a tap that a slow machine draws out is a hold, which closes Global Settings again or opens the
// settings of SLEEP, so both are tapped until they did what a tap does
void openGlobalSettings(Engine& e) {
  for (int i = 0; i < 8 && e.firmware().screen() != firmware::globalScreen; ++i) tapCell(e, 0, 0);
  CHECK(e.firmware().screen() == firmware::globalScreen);
}

bool tapSleep(Engine& e, std::function<bool()> asleep) {
  for (int i = 0; i < 5; ++i) {
    openGlobalSettings(e);
    tapCell(e, 15, 2);
    if (waitFor(asleep)) return true;
  }
  return false;
}

// a change made in the firmware by the time this returns, however slow the machine
void changeNow(Engine& e, std::function<void(firmware::Instance&)> change) {
  juce::WaitableEvent done;
  e.onFirmware([&](firmware::Instance& i) {
    change(i);
    done.signal();
  });
  done.wait();
}

// touches played on the firmware's thread, its loops run one right after the other: when the engine
// paces them, a slow machine draws a tap out into a hold and a slide into separate taps
struct Finger {
  firmware::Instance& i;

  // as long as a quick finger takes over a cell, unless it holds
  void press(int col, int row, int millis = 30) {
    auto range = i.pressureRange();
    i.setSensor(col, row, i.rawX(col, 0.5f), i.rawY(row, 0.5f), (uint16_t) ((range.start + range.full) / 2));
    loopUntil(col, row, true);
    loopFor(millis);
  }
  void release(int col, int row) {
    i.setSensor(col, row, 0, 0, 0);
    loopUntil(col, row, false);
    loopFor(30);
  }

private:
  void loopUntil(int col, int row, bool held) {
    double until = juce::Time::getMillisecondCounterHiRes() + 1000;
    while (i.cellHeld(col, row) != held && juce::Time::getMillisecondCounterHiRes() < until) i.loopOnce();
    CHECK(i.cellHeld(col, row) == held);
  }
  void loopFor(int millis) {
    double until = juce::Time::getMillisecondCounterHiRes() + millis;
    while (juce::Time::getMillisecondCounterHiRes() < until) i.loopOnce();
  }
};

void tapNow(Engine& e, int col, int row, int millis = 30) {
  changeNow(e, [&](firmware::Instance& i) {
    Finger finger { i };
    finger.press(col, row, millis);
    finger.release(col, row);
  });
}

// a value slid on its screen, each cell down before the last is let go of
void slideValue(Engine& e, std::vector<std::pair<int, int>> cells) {
  auto before = padColours(e);
  changeNow(e, [&](firmware::Instance& i) {
    Finger finger { i };
    // a slide starts over 200 ms after the last release, so one comes right before
    finger.press(cells[0].first, cells[0].second);
    finger.release(cells[0].first, cells[0].second);
    for (size_t n = 0; n < cells.size(); ++n) {
      finger.press(cells[n].first, cells[n].second);
      if (n > 0) finger.release(cells[n - 1].first, cells[n - 1].second);
    }
    finger.release(cells.back().first, cells.back().second);
  });
  CHECK(waitFor([&] { return padColours(e) != before; }));
}

void the_bridge_reports_a_settings_screen() {
  auto& e = engine();
  // held for a moment, as a finger would, so that the firmware's scan sees it
  auto tap = [&e] {
    e.press(0, 0, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(0, 0);
  };
  CHECK(!engine().firmware().showingSettings());
  tap();
  CHECK(waitFor([] { return engine().firmware().showingSettings(); }));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  tap();
  CHECK(waitFor([] { return !engine().firmware().showingSettings(); }));
}

void nrpn(Engine& e, int parameter, int value);

// the split a screen shows, a program sent in, the volume slid on its screen, and the small font
void the_bridge_reads_a_screens_values_and_the_small_font() {
  auto& e = engine();
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  auto channels = e.firmware().noteChannels(0);
  CHECK(!channels.empty());
  const uint8_t change[] = { (uint8_t) (0xc0 | (channels[0] - 1)), 41 };
  e.sendMidi(change, sizeof(change));
  CHECK(waitFor([&e] { return e.firmware().program(0) == 42; }));
  tap(0, 5);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::volumeScreen; }));
  tap(16, 7);
  CHECK(waitFor([&e] { return e.firmware().shownSplit() == 1; }));
  tap(15, 7);
  CHECK(waitFor([&e] { return e.firmware().shownSplit() == 0; }));
  for (int col : { 1, e.firmware().columns() - 1 }) {
    tap(col, 3);
    CHECK(waitFor([&e, col] { return col == 1 ? e.firmware().volume(0) < 10 : e.firmware().volume(0) > 117; }));
  }
  tap(0, 5);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
  auto one = e.firmware().smallGlyph('1');
  CHECK(one.width == 2 && one.rows.size() == 8);
  const std::vector<std::string> drawn { "  ", " 0", "00", " 0", " 0", " 0", " 0", "  " };
  CHECK(one.rows == drawn);
  CHECK(e.firmware().smallGlyph('A').width > 0);
  CHECK(e.firmware().smallGlyph('\x01').rows.empty());
  // the colours a split and the global screens draw in, which the firmware sets over NRPN for a split
  nrpn(e, 30, 9);
  CHECK(waitFor([&e] { return e.firmware().mainColor(0) == 9; }));
  nrpn(e, 30, 3);
  CHECK(waitFor([&e] { return e.firmware().mainColor(0) == 3; }));
  CHECK(e.firmware().settingsColor() == 5);
}

// while a finger is on the low row of a split that has it on Bend, and for that split alone
void the_bridge_tells_when_the_low_row_bends() {
  auto& e = engine();
  auto& f = e.firmware();
  int shown = f.shownSplit();
  changeNow(e, [](firmware::Instance& i) {
    i.setNrpn(201, 0);
    i.setNrpn(34, 0);
  });
  auto bends = [&f](int split) { return f.lowRowBends(split); };
  e.press(3, 0, 0.5f, 0.5f);
  CHECK(waitFor([&f] { return f.cellHeld(3, 0); }));
  CHECK(!bends(0));
  e.release(3, 0);
  CHECK(waitFor([&f] { return !f.cellHeld(3, 0); }));
  for (int split : { 0, 1 }) {
    changeNow(e, [split](firmware::Instance& i) {
      i.setNrpn(201, split);
      i.setNrpn(34 + 100 * split, 5);
    });
    e.press(3, 0, 0.5f, 0.5f);
    CHECK(waitFor([&] { return bends(split); }));
    CHECK(!bends(1 - split) && !bends(2));
    e.release(3, 0);
    CHECK(waitFor([&] { return !bends(split); }));
  }
  changeNow(e, [&](firmware::Instance& i) {
    for (int split : { 0, 1 }) i.setNrpn(34 + 100 * split, 0);
    i.setNrpn(201, shown);
  });
}

// each split's special feature read back as it was set: the arpeggiator, CC faders, strum, the
// sequencer and none
void the_bridge_reads_each_splits_special_feature() {
  auto& e = engine();
  auto& f = e.firmware();
  for (int parameter : { 35, 135 }) {
    int before = f.nrpn(parameter);
    for (int value : { 1, 2, 3, 4, 0 }) {
      nrpn(e, parameter, value);
      CHECK(waitFor([&f, parameter, value] { return f.nrpn(parameter) == value; }));
    }
    nrpn(e, parameter, before);
  }
}

// all notes off sent for both splits, whichever shows: their last note let go on every one of their
// channels, as midiSendAllNotesOff() ends
void the_bridge_lets_go_of_every_note_of_both_splits() {
  auto& e = engine();
  auto& f = e.firmware();
  e.takeMidiOut();
  std::set<int> wanted, heard;
  for (int split : { 0, 1 })
    for (int c : f.splitMidi(split).channels()) wanted.insert(c);
  e.onFirmware([](firmware::Instance& i) { i.allNotesOff(); });
  CHECK(waitFor([&] {
    for (auto& m : e.takeMidiOut())
      if (m.size() == 3 && (m[0] & 0xf0) == 0x80 && m[1] == 127) heard.insert((m[0] & 0x0f) + 1);
    return std::includes(heard.begin(), heard.end(), wanted.begin(), wanted.end());
  }));
  CHECK(wanted.size() >= 2);
}

// Notes view's chosen step's notes lit in the played colour, and only its: a step chosen after another
// leaves the other's pads as the playing surface lights them, as the instrument's own choosing does
void the_bridge_lights_only_the_chosen_steps_notes_in_notes_view() {
  auto& e = engine();
  auto& f = e.firmware();
  int special = f.nrpn(35);
  nrpn(e, 35, 4);
  CHECK(waitFor([&f] { return f.screen() == firmware::sequencerScreen; }));
  int s = f.sequencerShown(), p = f.sequencerState(s).pattern;
  e.onFirmware([s, p](firmware::Instance& i) {
    i.playSequencer(s, false);
    i.clearSequencerPattern(s, p);
    i.setSequencerView(s, 1);
    i.addSequencerNote(s, 0, 60, 3, 100, 64);
    i.addSequencerNote(s, 3, 67, 5, 100, 64);
    i.setSequencerView(s, 0);
    i.selectSequencerNote(s, 0, 0);
  });
  CHECK(waitFor([&f, s] { auto st = f.sequencerState(s); return st.view == 0 && st.selectedStep == 0; }));
  auto played = f.sequencerColours(s).played;
  auto litFor = [&f, s, played](int note) {
    std::vector<std::pair<int, int>> lit;
    for (int col = 1; col < f.columns(); ++col)
      for (int row = 1; row < 8; ++row)
        if (f.padNote(s, col, row) == note && f.led(col, row).color == played) lit.push_back({ col, row });
    return lit;
  };
  CHECK(waitFor([&] { return !litFor(60).empty(); }));
  auto first = litFor(60);
  e.onFirmware([s](firmware::Instance& i) { i.selectSequencerNote(s, 3, 0); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).selectedStep == 3; }));
  CHECK(waitFor([&] { return !litFor(67).empty(); }));
  for (auto [col, row] : first) CHECK(f.led(col, row).color != played);
  e.onFirmware([s, p](firmware::Instance& i) { i.clearSequencerPattern(s, p); i.setSequencerView(s, 1); i.selectSequencerNote(s, -1, -1); });
  nrpn(e, 35, special == firmware::Instance::nrpnUnknown ? 0 : special);
  CHECK(waitFor([&f] { return f.screen() != firmware::sequencerScreen; }));
}

// which Note Lights colour each pad shows, as the firmware paints it, the accent over the main
void the_bridge_reads_each_pads_light() {
  auto& e = engine();
  auto& f = e.firmware();
  // middle C in the accent, D in the main, C# in neither
  CHECK(f.padLight(6, 5) == 2 && f.padLight(8, 5) == 1 && f.padLight(7, 5) == 0 && f.padLight(0, 5) == 0);
  nrpn(e, 204, 1);
  CHECK(waitFor([&f] { return f.padLight(7, 5) == 1; }));
  nrpn(e, 204, 0);
  nrpn(e, 217, 1);
  CHECK(waitFor([&f] { return f.padLight(8, 5) == 2; }));
  nrpn(e, 217, 0);
  // the lights' transpose moves the pads' notes with them, the pitch's leaves the lights
  nrpn(e, 38, 8);
  CHECK(waitFor([&f] { return f.padNote(7, 5) == 60 && f.padLight(7, 5) == 2 && f.padLight(6, 5) == 1; }));
  nrpn(e, 38, 7);
  nrpn(e, 37, 8);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 61; }) && f.padLight(6, 5) == 2);
  nrpn(e, 37, 7);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 60 && f.padLight(8, 5) == 1; }));
  // User Firmware Mode's lights are the computer's
  nrpn(e, 245, 1);
  CHECK(waitFor([&f] { return f.padLight(8, 5) == 0; }));
  nrpn(e, 245, 0);
  CHECK(waitFor([&f] { return f.padLight(8, 5) == 1; }));
}

// the note each pad plays: middle C in column 6 of row 5 on a 128, a semitone up the row and a
// fourth up the next, moved by the split's octave and transpose, and none in the control column
void the_bridge_reads_each_pads_note() {
  auto& e = engine();
  auto& f = e.firmware();
  CHECK(f.padNote(6, 5) == 60);
  CHECK(f.padNote(7, 5) == 61);
  CHECK(f.padNote(6, 6) == 65);
  CHECK(f.padNote(0, 5) == -1);
  nrpn(e, 36, 6);
  nrpn(e, 37, 9);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 74; }));
  nrpn(e, 36, 5);
  nrpn(e, 37, 7);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 60; }));
  // none where a touch plays no note: the low row given a mode, a split of CC faders
  int lowRow = f.padNote(6, 0);
  CHECK(lowRow >= 0);
  nrpn(e, 34, 5);
  CHECK(waitFor([&f] { return f.padNote(6, 0) == -1; }));
  CHECK(f.padNote(6, 1) >= 0);
  nrpn(e, 34, 0);
  CHECK(waitFor([&f, lowRow] { return f.padNote(6, 0) == lowRow; }));
  nrpn(e, 35, 2);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == -1; }));
  nrpn(e, 35, 0);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 60; }));
  // strumming, which only a split does
  nrpn(e, 200, 1);
  nrpn(e, 35, 3);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == -1; }));
  nrpn(e, 35, 0);
  nrpn(e, 200, 0);
  CHECK(waitFor([&f] { return f.padNote(6, 5) == 60; }));
}

// a note light set's pitches as the firmware keeps them: C# of the active set, whichever it is,
// turned on over NRPN 204, or off where it already was, changes that one bit of that set alone,
// and is turned back
void the_bridge_reads_a_note_light_set() {
  auto& e = engine();
  auto& f = e.firmware();
  auto sets = [&f] {
    std::vector<int> all;
    for (int set = 0; set < 12; ++set) {
      int main = 0, accent = 0;
      f.noteLights(set, main, accent);
      all.push_back(main);
      all.push_back(accent);
    }
    return all;
  };
  auto before = sets();
  int turned = 1;
  e.onFirmware([](firmware::Instance& i) { i.setNrpn(204, 1); });
  bool changed = false;
  for (int wait = 0; wait < 30 && !changed; ++wait) {
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    changed = sets() != before;
  }
  if (!changed) {
    turned = 0;
    e.onFirmware([](firmware::Instance& i) { i.setNrpn(204, 0); });
    CHECK(waitFor([&] { return sets() != before; }));
  }
  auto after = sets();
  int differing = 0;
  for (size_t k = 0; k < after.size(); ++k) {
    if (after[k] == before[k]) continue;
    ++differing;
    CHECK(k % 2 == 0 && (after[k] ^ before[k]) == 2 && ((after[k] >> 1) & 1) == turned);
  }
  CHECK(differing == 1);
  e.onFirmware([turned](firmware::Instance& i) { i.setNrpn(204, 1 - turned); });
  CHECK(waitFor([&] { return sets() == before; }));
}

// Global Settings' Scale Select view as the firmware keeps it: its View cell touched, then Main again
void the_bridge_reads_whether_scale_select_shows() {
  auto& e = engine();
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  tap(0, 0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::globalScreen; }));
  // from the lights the tests before left, and back to them
  bool before = e.firmware().scaleSelectShown();
  tap(1, 0);
  CHECK(waitFor([&e] { return !e.firmware().scaleSelectShown(); }));
  tap(1, 2);
  CHECK(waitFor([&e] { return e.firmware().scaleSelectShown(); }));
  tap(1, 0);
  CHECK(waitFor([&e] { return !e.firmware().scaleSelectShown(); }));
  if (before) tap(1, 2);
  tap(0, 0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// a split's CC faders as the firmware keeps them: shown while it's set to play them, the columns
// they span, and each row's value as a CC to it sets it
void the_bridge_reads_a_splits_cc_faders() {
  auto& e = engine();
  CHECK(!e.firmware().ccFaders(0).shown);
  nrpn(e, 35, 2);
  CHECK(waitFor([&e] { return e.firmware().ccFaders(0).shown; }));
  auto faders = e.firmware().ccFaders(0);
  CHECK(faders.left == 1 && faders.length == (e.firmware().nrpn(200) == 1 ? e.firmware().nrpn(202) - 2 : e.firmware().columns() - 2));
  const uint8_t cc[] = { 0xB0, 2, 77 };
  e.sendMidi(cc, sizeof(cc));
  CHECK(waitFor([&e] { return e.firmware().ccFaders(0).values[1] == 77; }));
  nrpn(e, 35, 0);
  CHECK(waitFor([&e] { return !e.firmware().ccFaders(0).shown; }));
}

// a settings cell held times its hold as the firmware's handlers do, and stops when it acts: a
// second on Per-Split Settings' MIDI MODE opens nothing but resets the split's MIDI settings
void the_bridge_times_a_hold_as_the_firmware_does() {
  auto& e = engine();
  using Hold = firmware::Instance::Hold;
  CHECK(e.firmware().holdDelay(Hold::sensor) == 300 && e.firmware().holdDelay(Hold::controlSwitch) == 500);
  CHECK(e.firmware().holdDelay(Hold::confirm) == 800 && e.firmware().holdDelay(Hold::edit) == 1000);
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  CHECK(e.firmware().heldMillis(1, 7) == -1);
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::perSplitScreen; }));
  e.press(1, 7, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().heldMillis(1, 7) >= 200; }));
  int early = e.firmware().heldMillis(1, 7);
  CHECK(early < 900);
  CHECK(waitFor([&e] { return e.firmware().heldMillis(1, 7) == -1; }));
  e.release(1, 7);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

std::vector<std::vector<uint8_t>> drained(Engine& e) {
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  return e.takeMidiOut();
}

int noteOns(const std::vector<std::vector<uint8_t>>& messages) {
  int n = 0;
  for (auto& m : messages) n += m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] > 0 ? 1 : 0;
  return n;
}

int lastBend(const std::vector<std::vector<uint8_t>>& messages) {
  int bend = 8192;
  for (auto& m : messages) {
    if (m.size() == 3 && (m[0] & 0xf0) == 0xe0) bend = m[1] | (m[2] << 7);
  }
  return bend;
}

// from the middle of a pad to its right edge, then into the next pad
void slideRight(Engine& e, int col, int row, bool straddle) {
  e.press(col, row, 0.5f, 0.5f);
  drained(e);
  for (float x = 0.55f; x <= 1.0f; x += 0.05f) {
    e.move(col, row, x, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  if (straddle) e.slide(col, row, col + 1, 0.5f);
  else {
    // lifted first, then pressed: a release that is still pending counts as a fast slide
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    e.press(col + 1, row, 0.0f, 0.5f);
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  for (float x = 0.05f; x <= 0.5f; x += 0.05f) {
    e.move(col + 1, row, x, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
}

// a setting changed over MIDI, the way an editor would, on the left split's channel 1
void nrpn(Engine& e, int parameter, int value) {
  uint8_t m[] = { 0xB0, 99, (uint8_t) (parameter >> 7), 0xB0, 98, (uint8_t) (parameter & 127),
                  0xB0, 6, (uint8_t) (value >> 7), 0xB0, 38, (uint8_t) (value & 127),
                  0xB0, 101, 127, 0xB0, 100, 127 };
  e.sendMidi(m, sizeof(m));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// the standard MPE configuration message for both zones, seven channels each, which the firmware
// answers by turning MPE on for both splits at a bend range of 48
void configureMpe(Engine& e) {
  for (uint8_t status : { (uint8_t) 0xB0, (uint8_t) 0xBF }) {
    uint8_t m[] = { status, 101, 0, status, 100, 6, status, 6, 7, status, 38, 0, status, 101, 127, status, 100, 127 };
    e.sendMidi(m, sizeof(m));
  }
}

// a change made on the firmware's thread sets the bend range as the firmware's own screen does,
// telling MPE synths of it, and holding ±24 for a second opens that screen
void the_engine_sets_the_bend_range_as_its_screen_does() {
  auto& e = engine();
  configureMpe(e);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  int before = e.firmware().bendRangeOf(0);
  e.takeMidiOut();
  e.onFirmware([](firmware::Instance& f) { f.setBendRange(0, 36); });
  CHECK(waitFor([&e] { return e.firmware().bendRangeOf(0) == 36; }));
  bool announced = false;
  CHECK(waitFor([&] {
    for (auto& m : e.takeMidiOut()) announced = announced || (m.size() == 3 && (m[0] & 0xf0) == 0xb0 && m[1] == 6 && m[2] == 36);
    return announced;
  }));
  e.onFirmware([](firmware::Instance& f) { f.setBendRange(0, 97); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(e.firmware().bendRangeOf(0) == 36);
  auto tap = [&e](int col, int row, int millis) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(millis));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  CHECK(e.firmware().valueScreen() == firmware::Instance::ValueScreen::none);
  tap(0, 7, 150);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::perSplitScreen; }));
  tap(7, 4, 1300);
  CHECK(waitFor([&e] { return e.firmware().valueScreen() == firmware::Instance::ValueScreen::bendRange; }));
  // back to the grid as on the instrument: the split shown tapped again
  tap(15 + e.firmware().shownSplit(), 7, 150);
  CHECK(waitFor([&e] { return e.firmware().valueScreen() == firmware::Instance::ValueScreen::none && e.firmware().screen() == firmware::perSplitScreen; }));
  tap(0, 7, 150);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
  e.onFirmware([before](firmware::Instance& f) { f.setBendRange(0, before); });
  CHECK(waitFor([&e, before] { return e.firmware().bendRangeOf(0) == before; }));
}

// what the firmware answers an NRPN query (299) with, on the output of the engine
int askNrpn(Engine& e, int parameter) {
  e.takeMidiOut();
  nrpn(e, 299, parameter);
  int value = firmware::Instance::nrpnUnknown, at = -1, msb = 0;
  waitFor([&] {
    for (auto& m : e.takeMidiOut()) {
      if (m.size() != 3 || (m[0] & 0xf0) != 0xb0) continue;
      if (m[1] == 99) at = m[2] << 7;
      else if (m[1] == 98 && at >= 0) at |= m[2];
      else if (m[1] == 6) msb = m[2];
      else if (m[1] == 38 && at == parameter) value = (msb << 7) | m[2];
    }
    return value != firmware::Instance::nrpnUnknown;
  });
  return value;
}

// a driver reads every setting as the firmware reports it and sets it as an NRPN does
void the_bridge_reads_and_sets_the_panels_settings_as_nrpns_do() {
  auto& e = engine();
  const int parameters[] = { 19, 20, 24, 25, 26, 27, 28, 29, 39, 54, 55, 56, 57, 58, 59, 119, 125, 120, 139, 154, 158, 159,
                             227, 228, 229, 230, 231, 232, 239, 240, 241, 242, 249, 250, 251, 253,
                             255, 256, 257, 258, 259, 260, 261, 262, 263, 264, 265, 266, 267, 268, 269, 270 };
  // away from the defaults, so that a read of the wrong field shows
  const int changes[][2] = { { 25, 11 }, { 54, 7 }, { 158, 1 }, { 55, 99 }, { 59, 33 }, { 125, 2 }, { 154, 21 }, { 228, 9 }, { 230, 13 },
                             { 229, 10 }, { 231, 12 }, { 239, 1 }, { 242, 1 }, { 255, 60 }, { 256, 61 }, { 257, 62 }, { 258, 63 },
                             { 249, 5 }, { 250, 120 }, { 251, 77 }, { 253, 20 }, { 259, 66 }, { 262, 67 }, { 263, 31 }, { 120, 0 }, { 270, 70 } };
  std::vector<int> before;
  for (auto& c : changes) before.push_back(e.firmware().nrpn(c[0]));
  for (auto& c : changes) {
    int p = c[0], v = c[1];
    e.onFirmware([p, v](firmware::Instance& f) { f.setNrpn(p, v); });
  }
  CHECK(waitFor([&e] { return e.firmware().nrpn(270) == 70; }));
  for (auto& c : changes) CHECK(e.firmware().nrpn(c[0]) == c[1]);
  for (int p : parameters) {
    int asked = askNrpn(e, p), read = e.firmware().nrpn(p);
    CHECK(asked == read);
    if (asked != read) std::cout << "NRPN " << p << ": the firmware answers " << asked << ", the bridge reads " << read << std::endl;
  }
  // out of range, as the firmware's checks have it, nothing changes
  e.onFirmware([](firmware::Instance& f) { f.setNrpn(54, 128); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(e.firmware().nrpn(54) == 7);
  CHECK(e.firmware().nrpn(1000) == firmware::Instance::nrpnUnknown && e.firmware().nrpn(327) == firmware::Instance::nrpnUnknown);
  for (size_t i = 0; i < before.size(); ++i) {
    int p = changes[i][0], v = before[i];
    e.onFirmware([p, v](firmware::Instance& f) { f.setNrpn(p, v); });
  }
  CHECK(waitFor([&] { return e.firmware().nrpn(270) == before.back(); }));
  // Per-Split Settings' CC1 cell makes Y CC 1 while its stored CC stays 74, which a query answers as 1
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::perSplitScreen; }));
  int split = e.firmware().shownSplit(), ccForY = split == 0 ? 25 : 125;
  tap(9, 6);
  CHECK(askNrpn(e, ccForY) == 1 && e.firmware().nrpn(ccForY) == 1);
  tap(9, 5);
  CHECK(waitFor([&] { return e.firmware().nrpn(ccForY) == 74; }));
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
  // Global Settings' SELECT SW, column 7, a row for each switch
  tap(0, 0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::globalScreen; }));
  for (int row : { 3, 1 }) {
    tap(7, row);
    CHECK(waitFor([&e, row] { return e.firmware().selectedSwitch() == row; }));
  }
  tap(7, 0);
  tap(0, 0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// a switch set by its index as the Global Settings grid sets it, both pedals included, the same
// assignment again switching it off
void the_bridge_assigns_the_switches_as_the_grid_does() {
  auto& e = engine();
  int before[5], both[5], sustain[5], cc65[5];
  for (int i = 0; i < 5; ++i) {
    before[i] = e.firmware().switchAssignment(i);
    both[i] = e.firmware().switchBothSplits(i);
    sustain[i] = e.firmware().switchCC(i, true);
    cc65[i] = e.firmware().switchCC(i, false);
  }
  e.onFirmware([](firmware::Instance& f) { f.assignSwitch(4, 9); f.setSwitchBothSplits(4, true); f.setSwitchCC(4, true, 70); f.setSwitchCC(4, false, 71); f.setSwitchCC(4, true, 128); });
  CHECK(waitFor([&e] { return e.firmware().switchCC(4, false) == 71; }));
  CHECK(e.firmware().switchAssignment(4) == 9 && e.firmware().switchBothSplits(4) && e.firmware().switchCC(4, true) == 70);
  CHECK(e.firmware().switchAssignment(0) == before[0] && !e.firmware().switchBothSplits(0) && e.firmware().switchCC(0, true) == sustain[0]);
  e.onFirmware([](firmware::Instance& f) { f.assignSwitch(4, 9); });
  CHECK(waitFor([&e] { return e.firmware().switchAssignment(4) == 255; }));
  e.onFirmware([](firmware::Instance& f) { f.assignSwitch(4, 20); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(e.firmware().switchAssignment(4) == 255);
  e.onFirmware([&before, &both, &sustain, &cc65](firmware::Instance& f) {
    for (int i = 0; i < 5; ++i) {
      int now = f.switchAssignment(i);
      if (before[i] == 255 && now != 255) f.assignSwitch(i, now);
      else if (now != before[i]) f.assignSwitch(i, before[i]);
      f.setSwitchBothSplits(i, both[i]);
      f.setSwitchCC(i, true, sustain[i]);
      f.setSwitchCC(i, false, cc65[i]);
    }
  });
  CHECK(waitFor([&] { return e.firmware().switchAssignment(3) == before[3] && e.firmware().switchCC(4, false) == cc65[4]; }));
}

// the sequencer's drum pages, opened from its settings after their name shows, set the notes its drum
// rows play
void the_bridge_reads_and_sets_the_drum_notes() {
  auto& e = engine();
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  int special = e.firmware().nrpn(35);
  nrpn(e, 35, 4);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerScreen; }));
  int split = e.firmware().shownSplit();
  CHECK(e.firmware().drumNote(split, 0) == 36 && e.firmware().drumNote(split, 2) == 37 && e.firmware().drumNote(split, 9) == 50);
  tap(0, 3);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerProjectsScreen; }));
  CHECK(e.firmware().valueScreen() == firmware::Instance::ValueScreen::none);
  for (int page : { 7, 8 }) {
    tap(page, 0);
    CHECK(waitFor([&e] { return e.firmware().valueScreen() == firmware::Instance::ValueScreen::drumNotes; }));
    // the page's name over the cells first, then the page, after a moment or at the next touch
    CHECK(e.firmware().sequencerLegendShown());
    if (page == 8) tap(1, 1);
    CHECK(waitFor([&e] { return !e.firmware().sequencerLegendShown(); }));
  }
  e.onFirmware([split](firmware::Instance& f) { f.setDrumNote(split, 2, 40); f.setDrumNote(split, 3, 128); f.setDrumNote(split, 14, 41); });
  CHECK(waitFor([&e, split] { return e.firmware().drumNote(split, 2) == 40; }));
  CHECK(e.firmware().drumNote(split, 3) == 42);
  e.onFirmware([split](firmware::Instance& f) { f.setDrumNote(split, 2, 37); });
  CHECK(waitFor([&e, split] { return e.firmware().drumNote(split, 2) == 37; }));
  // the colours page beside them, whose three step colours take any colour but off and black
  tap(9, 0);
  CHECK(waitFor([&e] { return e.firmware().valueScreen() == firmware::Instance::ValueScreen::sequencerColours; }));
  auto colours = e.firmware().sequencerColours(split);
  e.onFirmware([split](firmware::Instance& f) {
    f.setSequencerColour(split, 0, 9);
    f.setSequencerColour(split, 1, 7);
    f.setSequencerColour(split, 2, 0);
    f.setSequencerColour(split, 3, 2);
    f.setSequencerColour(split, 2, 12);
    f.setSequencerColour(split, 2, 13);
  });
  CHECK(waitFor([&e, split] { return e.firmware().sequencerColours(split).beyond == 12; }));
  auto changed = e.firmware().sequencerColours(split);
  CHECK(changed.empty == 9 && changed.withNotes == colours.withNotes && e.firmware().led(5, 3).color == 9);
  e.onFirmware([split, colours](firmware::Instance& f) {
    f.setSequencerColour(split, 0, colours.empty);
    f.setSequencerColour(split, 2, colours.beyond);
  });
  CHECK(waitFor([&e, split, colours] { return e.firmware().sequencerColours(split).empty == colours.empty && e.firmware().sequencerColours(split).beyond == colours.beyond; }));
  tap(0, 3);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerScreen; }));
  nrpn(e, 35, special == firmware::Instance::nrpnUnknown ? 0 : special);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// an audience message's cell held for a second edits it; set one with the characters the instrument
// can show, up to 30; one shown scrolls across the surface while the firmware animates
void the_bridge_edits_and_shows_the_audience_messages() {
  auto& e = engine();
  auto tap = [&e](int col, int row, int millis) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(millis));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  // the big font's M reaches a row higher than the small font's, and only it has lower case
  auto big = e.firmware().bigGlyph('M');
  const std::vector<std::string> bigM { "     ", "0   0", "00 00", "0 0 0", "0   0", "0   0", "0   0", "     " };
  CHECK(big.rows == bigM && e.firmware().bigGlyph('m').width > 0 && e.firmware().bigGlyph('\x01').rows.empty());
  std::string before = e.firmware().audienceMessage(4);
  tap(0, 0, 150);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::globalScreen; }));
  tap(5, 7, 1300);
  CHECK(waitFor([&e] { return e.firmware().valueScreen() == firmware::Instance::ValueScreen::audienceMessage; }));
  CHECK(e.firmware().audienceMessageEdited() == 4 && e.firmware().audienceMessage(4) == before);
  e.onFirmware([](firmware::Instance& f) { f.setAudienceMessage(4, "HELLO\x01 TOKYO\xc3\xa9"); f.setAudienceMessage(6, std::string(40, 'X')); });
  CHECK(waitFor([&e] { return e.firmware().audienceMessage(4) == "HELLO TOKYO"; }));
  CHECK(e.firmware().audienceMessage(6) == std::string(30, 'X'));
  e.onFirmware([](firmware::Instance& f) { f.setAudienceMessage(6, ""); });
  e.onFirmware([](firmware::Instance& f) { f.showAudienceMessage(4); });
  CHECK(waitFor([&e] { return e.firmware().animating(); }));
  // a column every 40 ms, a few seconds for a short message, more on a busy machine
  bool ended = false;
  for (int i = 0; i < 6 && !ended; ++i) ended = waitFor([&e] { return !e.firmware().animating(); });
  CHECK(ended);
  // leaving the screen as the settings button does keeps it
  tap(0, 0, 150);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
  CHECK(e.firmware().audienceMessage(4) == "HELLO TOKYO" && e.firmware().audienceMessage(6).empty());
  e.onFirmware([before](firmware::Instance& f) { f.setAudienceMessage(4, before); });
  CHECK(waitFor([&e, before] { return e.firmware().audienceMessage(4) == before; }));
}

// pitch quantize pulls a resting finger to the middle of its pad, so it's off to see raw positions
struct NoQuantize {
  Engine& e;
  explicit NoQuantize(Engine& engine) : e(engine) {
    nrpn(e, 21, 0);
    nrpn(e, 22, 0);
  }
  ~NoQuantize() {
    nrpn(e, 21, 1);
    nrpn(e, 22, 1);
  }
};

void the_pitch_follows_the_finger_across_a_pad() {
  auto& e = engine();
  NoQuantize raw(e);
  e.takeMidiOut();
  e.press(5, 3, 0.5f, 0.5f);
  // the middle of a pad is its note, its edges half a semitone either way: 2048 at +-2
  expectNear(lastBend(drained(e)), 8192, 150, "the middle of the pad");
  for (float x = 0.5f; x <= 1.0f; x += 0.05f) e.move(5, 3, x, 0.5f), std::this_thread::sleep_for(std::chrono::milliseconds(10));
  expectNear(lastBend(drained(e)), 8192 + 2048, 300, "its right edge");
  for (float x = 1.0f; x >= 0.0f; x -= 0.05f) e.move(5, 3, x, 0.5f), std::this_thread::sleep_for(std::chrono::milliseconds(10));
  expectNear(lastBend(drained(e)), 8192 - 2048, 300, "its left edge");
  e.release(5, 3);
  drained(e);
}

void a_slide_glides_from_one_note_to_the_next() {
  auto& e = engine();
  NoQuantize raw(e);
  e.takeMidiOut();
  slideRight(e, 5, 3, true);
  auto during = drained(e);
  // no step larger than a sixth of a semitone between two readings, and it ends on the next note
  int previous = -1, biggest = 0;
  for (auto& m : during) {
    if (m.size() != 3 || (m[0] & 0xf0) != 0xe0) continue;
    int bend = m[1] | (m[2] << 7);
    if (previous >= 0) biggest = juce::jmax(biggest, std::abs(bend - previous));
    previous = bend;
  }
  expect(biggest < 4096 / 6, "the biggest step is " + juce::String(biggest));
  expectNear(lastBend(during), 8192 + 4096, 300, "the next note");
  e.release(6, 3);
  drained(e);
}

// the two cells a finger is across add up to about what the one had, however fast it goes
void a_slide_keeps_the_pressure_steady() {
  auto& e = engine();
  auto pressure = [](const std::vector<uint8_t>& m) {
    return (m[0] & 0xf0) == 0xd0 ? (int) m[1] : (m[0] & 0xf0) == 0xa0 ? (int) m[2] : -1;
  };
  auto lift = [&e](int col) {
    e.release(col, 3);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
    e.takeMidiOut();
  };
  for (int z : { 600, 900 }) {
    // the firmware reads the two cells in a different order at each crossing, some add up high and some low
    for (int col : { 6, 8 }) {
      e.press(col, 3, 0.9f, 0.5f, z);
      int steady = -1;
      for (auto& m : drained(e)) if (pressure(m) >= 0) steady = pressure(m);
      CHECK(steady > 0);
      CHECK(e.slide(col, 3, col + 1, 0.5f));
      auto during = drained(e);
      CHECK(noteOns(during) == 0);
      int low = steady, high = steady;
      for (auto& m : during) {
        if (pressure(m) < 0) continue;
        low = juce::jmin(low, pressure(m));
        high = juce::jmax(high, pressure(m));
      }
      expect(high - steady <= steady * 17 / 100 && steady - low <= steady * 22 / 100, "at " + juce::String(z) + " " + juce::String(steady) + " went " + juce::String(low) + " to " + juce::String(high));
      lift(col + 1);
    }
    // a fast swipe starts each slide before the last has finished
    e.press(5, 3, 0.9f, 0.5f, z);
    drained(e);
    for (int col = 5; col < 8; ++col) {
      CHECK(e.slide(col, 3, col + 1, 0.5f));
      // across the pad as a finger goes, the firmware takes a slide only from a cell at its edge
      for (float x : { 0.3f, 0.6f, 0.9f }) {
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
        e.move(col + 1, 3, x, 0.5f);
      }
    }
    auto swiped = drained(e);
    CHECK(noteOns(swiped) == 0);
    for (auto& m : swiped) CHECK(pressure(m) != 0);
    lift(8);
  }
  // easing off during a slide can't take what's still moving over below nothing
  e.press(8, 3, 0.9f, 0.5f, 900);
  drained(e);
  CHECK(e.slide(8, 3, 9, 0.5f));
  CHECK(e.move(9, 3, 0.1f, 0.5f, 130));
  for (int i = 0; i < 200; ++i) {
    Engine::TouchView view;
    CHECK(e.touchAt(9, 3, view) && view.z > 0);
    std::this_thread::sleep_for(std::chrono::microseconds(200));
  }
  lift(9);
}

void a_slide_into_the_next_cell_bends_the_same_note() {
  auto& e = engine();
  e.takeMidiOut();
  slideRight(e, 5, 3, true);
  auto during = drained(e);
  CHECK(noteOns(during) == 0);
  // a semitone further along with the default bend range of two
  CHECK(lastBend(during) > 8192 + 3000);
  // the finger has left the first cell
  CHECK(!e.isTouched(5, 3));
  e.release(6, 3);
  drained(e);
}

// a finger lifts off 6,3 and, before the firmware has seen it go, another slides in from 5,3: the
// lift still reaches the firmware, so the note on 6,3 ends
void a_slide_into_a_cell_still_lifting_ends_its_note() {
  auto& e = engine();
  e.takeMidiOut();
  e.press(6, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  // the note 6,3 plays, before 5,3 plays its own
  int lifted = -1;
  for (auto& m : e.takeMidiOut()) if (m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] > 0) lifted = m[1];
  e.press(5, 3, 0.9f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  e.takeMidiOut();
  e.release(6, 3);
  CHECK(e.slide(5, 3, 6, 0.5f));
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  bool ended = false;
  for (auto& m : e.takeMidiOut()) {
    bool off = (m.size() == 3 && (m[0] & 0xf0) == 0x80) || (m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] == 0);
    if (off && m[1] == lifted) ended = true;
  }
  CHECK(lifted >= 0 && ended);
  e.release(6, 3);
  e.release(5, 3);
  drained(e);
}

// a quick double tap, as a finger on glass makes it, each tap and the gap between them shorter
// than a finger takes to lift and the firmware to let go of a switch: the second tap closes the
// per-split screen the first opened
void a_quick_double_tap_on_a_switch_opens_and_closes_its_screen() {
  auto& e = engine();
  // within half a second of its start, the firmware takes a toggle for the end of a hold
  waitFor([&e] { return e.scanCount() * Engine::scanMicros(e.firmware().cellsPerScan(), 0) > 600000; });
  auto tap = [&e] {
    e.press(0, 7, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    e.release(0, 7);
  };
  tap();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(e.firmware().showingSettings());
  tap();
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(!e.firmware().showingSettings());
  // two taps so short and close that the second is let go of before the firmware has let go of the
  // first
  auto flick = [&e] {
    e.press(0, 7, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    e.release(0, 7);
  };
  flick();
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  flick();
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(!e.firmware().showingSettings());
  // and three of those at a fast human pace, ten a second, open it again
  for (int i = 0; i < 3; ++i) {
    flick();
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(e.firmware().showingSettings());
  tap();
  CHECK(waitFor([&e] { return !e.firmware().showingSettings(); }));
}

void a_slide_stays_among_the_pads() {
  auto& e = engine();
  // held long enough to press, so that only the column keeps them from sliding
  e.press(0, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(!e.slide(0, 3, 1, 0.5f));
  e.release(0, 3);
  // that was the octave and transpose switch, whose screen a second tap closes
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  e.press(0, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  e.release(0, 3);
  CHECK(waitFor([&e] { return !e.firmware().showingSettings(); }));
  e.press(1, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(!e.slide(1, 3, 0, 0.5f));
  e.release(1, 3);
  drained(e);
}

void lifting_and_pressing_the_next_cell_starts_a_new_note() {
  auto& e = engine();
  e.takeMidiOut();
  slideRight(e, 5, 3, false);
  CHECK(noteOns(drained(e)) == 1);
  e.release(6, 3);
  drained(e);
}

int lastPolyPressure(const std::vector<std::vector<uint8_t>>& messages) {
  int z = -1;
  for (auto& m : messages) if (m.size() == 3 && (m[0] & 0xf0) == 0xa0) z = m[2];
  return z;
}

void a_new_pressure_reaches_the_notes_already_held() {
  auto& e = engine();
  e.setPressure(400);
  e.takeMidiOut();
  e.press(5, 3, 0.5f, 0.5f);
  int light = lastPolyPressure(drained(e));
  e.setPressure(2500);
  int firm = lastPolyPressure(drained(e));
  e.setPressure(400);
  int lightAgain = lastPolyPressure(drained(e));
  expect(light >= 0 && firm > light + 20, "pressure " + juce::String(light) + " then " + juce::String(firm));
  expect(lightAgain < firm - 20, "and back to " + juce::String(lightAgain));
  e.release(5, 3);
  drained(e);
  e.setPressure(600);
}

// the poly pressure a held note settles at with the pressure at a level, and whether it's still held
std::pair<int, bool> pressureAtLevel(Engine& e, float level) {
  e.setPressureLevel(level);
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  auto messages = e.takeMidiOut();
  bool ended = false;
  for (auto& m : messages) ended |= m.size() == 3 && ((m[0] & 0xf0) == 0x80 || ((m[0] & 0xf0) == 0x90 && m[2] == 0));
  return { lastPolyPressure(messages), !ended };
}

void a_pressure_level_spans_the_firmwares_whole_pressure() {
  auto& e = engine();
  e.setPressureLevel(0.5f);
  e.press(5, 3, 0.5f, 0.5f);
  drained(e);
  // Medium, High, and Medium with the pressure as aftertouch
  for (auto [sensitivity, aftertouch] : { std::pair { 1, 0 }, std::pair { 2, 0 }, std::pair { 1, 1 } }) {
    nrpn(e, 233, sensitivity);
    nrpn(e, 244, aftertouch);
    juce::String setting = " at sensitivity " + juce::String(sensitivity) + ", aftertouch " + juce::String(aftertouch);
    auto full = pressureAtLevel(e, 1.0f);
    auto almost = pressureAtLevel(e, 0.9f);
    auto half = pressureAtLevel(e, 0.5f);
    auto none = pressureAtLevel(e, 0.0f);
    expect(full.first == 127 && full.second, "full " + juce::String(full.first) + setting);
    expect(almost.first > 100 && almost.first < 127, "almost full " + juce::String(almost.first) + setting);
    expect(std::abs(half.first - 64) <= 6, "half " + juce::String(half.first) + setting);
    expect(none.first == 0 && none.second, "none " + juce::String(none.first) + (none.second ? " held" : " let go") + setting);
    Engine::TouchView view;
    e.setPressureLevel(0.5f);
    expect(waitFor([&] { return e.touchAt(5, 3, view) && std::abs(view.pressure - 0.5f) < 0.02f; }), "drawn at " + juce::String(view.pressure) + setting);
  }
  // a level held while a setting changes keeps its place in the new range
  pressureAtLevel(e, 0.5f);
  nrpn(e, 244, 0);
  nrpn(e, 233, 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  int kept = lastPolyPressure(e.takeMidiOut());
  expect(std::abs(kept - 64) <= 6, "kept " + juce::String(kept) + " at sensitivity 0");
  nrpn(e, 233, 1);
  nrpn(e, 244, 0);
  e.release(5, 3);
  drained(e);
  e.setPressure(600);
}

// with LINN_FIRMWARE_COPIES above 1: two engines at once, each its own instrument
void two_engines_run_their_own_firmware_side_by_side() {
  if (firmware::instanceCount() < 2) return;
  auto& shared = engine();
  Engine other;
  other.flashFolder = testFlash().getChildFile("other");
  other.flashFolder.deleteRecursively();
  other.start(200);
  CHECK(&other.firmware() != &shared.firmware());
  CHECK(other.firmware().model() == 200 && shared.firmware().model() == 128);
  CHECK(other.firmware().columns() == 26 && shared.firmware().columns() == 17);
  // a setting changed on one leaves the other alone
  configureMpe(other);
  CHECK(waitFor([&other] { return other.firmware().bendRange() == 48; }));
  CHECK(shared.firmware().bendRange() == 2);
  other.stop();
  other.flashFolder.deleteRecursively();
}

void each_copy_of_the_firmware_is_handed_to_one_engine_at_a_time() {
  auto& held = engine().firmware();
  CHECK(firmware::instanceCount() >= 1);
  std::vector<firmware::Instance*> taken;
  while (auto* free = firmware::acquire()) taken.push_back(free);
  CHECK((int) taken.size() == firmware::instanceCount() - 1);
  for (auto* instance : taken) CHECK(instance != &held);
  bool refused = false;
  try {
    Engine another;
  }
  catch (const std::runtime_error&) {
    refused = true;
  }
  CHECK(refused);
  firmware::release(&held);
  CHECK(firmware::acquire() == &held);
  for (auto* instance : taken) firmware::release(instance);
}

// Per-Split and Global Settings, and neither once Per-Split Settings is closed again
// a label printed on a switch reads on its light in every colour the firmware gives it, at the
// contrast small text needs (WCAG's 4.5:1)
void a_switch_label_reads_on_every_light() {
  auto luminance = [](juce::Colour c) {
    auto part = [](juce::uint8 v) { double x = v / 255.0; return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(c.getRed()) + 0.7152 * part(c.getGreen()) + 0.0722 * part(c.getBlue());
  };
  double ink = luminance(Surface::switchInk());
  for (int color : { 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12 }) {
    double light = luminance(Surface::ledColourFor(color));
    CHECK((juce::jmax(light, ink) + 0.05) / (juce::jmin(light, ink) + 0.05) >= 4.5);
  }
}

// a color the palette doesn't have, down to the dimmest
void a_mixed_light_is_drawn_as_bright_as_it_is() {
  Surface surface { engine() };
  surface.setBounds(0, 0, 1000, 400);
  auto& f = engine().firmware();
  auto shown = [&](int rgb) {
    const uint8_t cursor[] = { 0xb0, 20, 5, 0xb0, 21, 2 };
    engine().sendMidi(cursor, sizeof(cursor));
    nrpn(engine(), 288, rgb);
    CHECK(waitFor([&] { return f.led(5, 2).display != 0 && f.led(5, 2).rgb == rgb; }));
    CHECK(Surface::ledLit(f.led(5, 2)) == (rgb != 0));
    auto pad = surface.padBounds(5, 2);
    auto at = pad.getCentre().translated(pad.getWidth() * 0.16f, 0).toInt();
    return surface.createComponentSnapshot(surface.getLocalBounds()).getPixelAt(at.x, at.y);
  };
  auto black = shown(0x000);
  auto dim = shown(0x100);
  auto half = shown(0x500);
  auto teal = shown(0x1a6);
  CHECK(dim.getRed() > dim.getGreen() + 10 && black.getRed() < black.getGreen() + 5);
  CHECK(half.getRed() - half.getGreen() > dim.getRed() - dim.getGreen() + 10);
  CHECK(teal.getGreen() > teal.getBlue() && teal.getBlue() > teal.getRed());
  const uint8_t off[] = { 0xb0, 20, 5, 0xb0, 21, 2, 0xb0, 22, 0 };
  engine().sendMidi(off, sizeof(off));
  CHECK(waitFor([&f] { return !f.led(5, 2).mixed; }));
}

firmware::Led mixedLed(int rgb) { return { 1, firmware::on, (uint16_t) rgb, true }; }

float colourDistance(juce::Colour a, juce::Colour b) {
  return std::hypot((float) a.getRed() - b.getRed(), (float) a.getGreen() - b.getGreen(), (float) a.getBlue() - b.getBlue());
}

// no two colors to choose from look alike: their distance in Oklab, in hundredths
void the_colors_are_told_apart() {
  auto lab = [](int color) {
    auto colour = Surface::ledColourFor(color);
    auto part = [](juce::uint8 v) { double x = v / 255.0; return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
    double r = part(colour.getRed()), g = part(colour.getGreen()), b = part(colour.getBlue());
    double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b), m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b),
           s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return std::array<double, 3> { 0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s, 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s,
                                   0.0259040371 * l + 0.7825217603 * m - 0.808675766 * s };
  };
  auto apart = [&](int one, int other) {
    auto a = lab(one), b = lab(other);
    return 100 * std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
  };
  for (int one = 1; one <= 12; ++one) {
    for (int other = one + 1; other <= 12; ++other) {
      if (one != 7 && other != 7) CHECK(apart(one, other) > (other == 12 ? 14 : 9.5));
    }
  }
  CHECK(apart(3, 4) > 17);
  CHECK(apart(4, 5) > 18);
}

// a dimmer shade of a palette color, as the end of a fader is, keeps the color it has at full
void a_dimmed_palette_color_keeps_its_color() {
  struct Shade { int rgb, color; };
  for (auto shade : { Shade { 0x080, 3 }, Shade { 0x010, 3 }, Shade { 0x840, 9 }, Shade { 0x407, 12 }, Shade { 0x477, 8 } }) {
    auto led = mixedLed(shade.rgb);
    CHECK(colourDistance(Surface::ledColourFor(led), Surface::ledColourFor(shade.color)) < 15);
    CHECK(Surface::ledStrength(led) < 1.0f);
  }
  for (int color = 1; color <= 12; ++color) {
    if (color == 7) continue;
    auto led = mixedLed(firmware::paletteRgb(color));
    CHECK(colourDistance(Surface::ledColourFor(led), Surface::ledColourFor(color)) < 2);
    CHECK(Surface::ledStrength(led) > 0.995f);
  }
}

// one level more or less of a bright light never jumps to a color that looks different
void lights_that_are_close_look_close() {
  float most = 0;
  for (int rgb = 0; rgb < 4096; ++rgb) {
    int highest = juce::jmax(rgb >> 8, rgb >> 4 & 15, rgb & 15);
    if (highest < 10) continue;
    for (int shift : { 0, 4, 8 }) {
      // the first levels of a channel are far apart on the instrument as well
      if ((rgb >> shift & 15) < 4 || (rgb >> shift & 15) == 15) continue;
      auto one = mixedLed(rgb), next = mixedLed(rgb + (1 << shift));
      auto seen = [](const firmware::Led& led) { return juce::Colours::black.interpolatedWith(Surface::ledColourFor(led), Surface::ledStrength(led)); };
      most = juce::jmax(most, colourDistance(seen(one), seen(next)));
    }
  }
  CHECK(most < 45);
  if (most >= 45) std::cerr << "a level changes the color by " << most << std::endl;
}

// however dim, a light on a dark pad is brightest in its middle and no darker than the unlit pad
void a_dim_light_on_a_dark_pad_has_no_ring() {
  const float size = 60;
  auto painted = [size](juce::Colour lit) {
    juce::Image image(juce::Image::ARGB, (int) size, (int) size, true);
    juce::Graphics g(image);
    Surface::paintDarkPad(g, { 0, 0, size, size }, 0, lit);
    std::vector<float> across;
    for (int x = (int) size / 2; x < (int) size; x += 3) {
      auto at = image.getPixelAt(x, (int) size / 2);
      across.push_back(at.getPerceivedBrightness() * at.getFloatAlpha());
    }
    return across;
  };
  float unlit = painted(juce::Colours::transparentBlack)[0];
  for (int color : { 1, 3, 5, 8 }) {
    float last = unlit;
    int rings = 0;
    for (float strength : { 0.1f, 0.3f, 0.5f, 0.8f, 1.0f }) {
      auto across = painted(Surface::ledColourFor(color).withAlpha(strength));
      for (size_t i = 1; i < across.size(); ++i) rings += across[i] > across[i - 1] + 0.01f;
      CHECK(across[0] > last + 0.01f);
      last = across[0];
    }
    CHECK(rings == 0);
  }
}

void the_bridge_reports_which_settings_screen_is_up() {
  auto& e = engine();
  auto tap = [&e](int row) {
    e.press(0, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(0, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  // the firmware visits one control switch every eight scans, so a switch the last test let go
  // still counts as held for a moment, and Per-Split Settings pressed with Global Settings held
  // puts the instrument to sleep
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(!e.firmware().showingSettings());
  CHECK(e.firmware().screen() == firmware::noScreen);
  tap(7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::perSplitScreen; }));
  tap(7);
  tap(0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::globalScreen; }));
  tap(0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
  tap(6);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::presetScreen; }));
  tap(6);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// the sequencer's notes read and changed as its own touches change them: a new note in the first
// empty place and selected, the oldest let go when the step is full, a quick tap's removal moving
// the rest up, values kept in their ranges, a step cleared and copied, and the steps bar lit to match
void the_bridge_reads_and_edits_the_sequencers_notes() {
  auto& e = engine();
  auto& f = e.firmware();
  int special = f.nrpn(35);
  nrpn(e, 35, 4);
  CHECK(waitFor([&f] { return f.screen() == firmware::sequencerScreen; }));
  int s = f.sequencerShown();
  // from a known start, whatever the tests before left: stopped, Scales, nothing selected
  e.onFirmware([s](firmware::Instance& i) { i.playSequencer(s, false); i.setSequencerView(s, 1); i.selectSequencerNote(s, -1, -1); });
  CHECK(waitFor([&f, s] { auto st = f.sequencerState(s); return !st.running && st.view == 1 && st.selectedStep == -1; }));
  auto state = f.sequencerState(s);
  CHECK(s == f.shownSplit() && state.on && !state.running && state.view == 1 && state.selectedStep == -1);
  CHECK(f.sequencerPatterns() == 4 && f.sequencerSteps() == 32 && f.sequencerNotesPerStep() == 4 && f.sequencerStepsShown() == (f.model() == 200 ? 16 : 8));
  auto lengths = f.sequencerLengths();
  CHECK(lengths.size() == 17 && lengths.front() == 1 && lengths[7] == 12 && lengths.back() == 96);
  int p = state.pattern, size = f.sequencerPattern(s, p).stepSize;
  auto colours = f.sequencerColours(s);
  CHECK(f.led(3, 0).color == colours.empty);
  e.onFirmware([s](firmware::Instance& i) { i.addSequencerNote(s, 2, 60, 3, 100, 70); });
  CHECK(waitFor([&f, s, p] { return f.sequencerStep(s, p, 2)[0].used; }));
  auto notes = f.sequencerStep(s, p, 2);
  CHECK(notes[0].note == 60 && notes[0].velocity == 100 && notes[0].length == size && notes[0].timbre == 70 && notes[0].row == 3 && notes[0].fineTune == 0);
  CHECK(!notes[1].used);
  // never a second of the same note on the same row, as a touch on it would take it away instead,
  // and never on the row the steps are on
  auto asked = std::make_shared<std::atomic<bool>>(false);
  e.onFirmware([s, asked](firmware::Instance& i) { i.addSequencerNote(s, 2, 60, 3, 50, 0); i.addSequencerNote(s, 2, 61, 0, 50, 0); asked->store(true); });
  CHECK(waitFor([asked] { return asked->load(); }) && !f.sequencerStep(s, p, 2)[1].used && f.sequencerStep(s, p, 2)[0].velocity == 100);
  state = f.sequencerState(s);
  CHECK(state.selectedStep == 2 && state.selectedNote == 0 && f.sequencerNoteSelected());
  CHECK(waitFor([&f, colours] { return f.led(3, 0).color == colours.withNotes; }));
  // four more: the fifth lets the oldest go and takes the last place, selected
  e.onFirmware([s](firmware::Instance& i) {
    for (int n : { 62, 64, 65, 67 }) i.addSequencerNote(s, 2, n, 4, 300, 200);
  });
  CHECK(waitFor([&f, s, p] { return f.sequencerStep(s, p, 2)[3].note == 67; }));
  notes = f.sequencerStep(s, p, 2);
  CHECK(notes[0].note == 62 && notes[1].note == 64 && notes[2].note == 65 && notes[3].note == 67);
  CHECK(notes[3].velocity == 127 && notes[3].timbre == 127 && f.sequencerState(s).selectedNote == 3);
  // values within their ranges, and only the lengths the firmware offers
  e.onFirmware([s](firmware::Instance& i) {
    using V = firmware::Instance::NoteValue;
    i.setSequencerNoteValue(s, 2, 1, V::velocity, 0);
    i.setSequencerNoteValue(s, 2, 1, V::fineTune, -80);
    i.setSequencerNoteValue(s, 2, 1, V::timbre, 33);
    i.setSequencerNoteValue(s, 2, 1, V::length, 13);
    i.setSequencerNoteValue(s, 2, 2, V::length, 18);
  });
  CHECK(waitFor([&f, s, p] { return f.sequencerStep(s, p, 2)[2].length == 18; }));
  notes = f.sequencerStep(s, p, 2);
  CHECK(notes[1].velocity == 1 && notes[1].fineTune == -50 && notes[1].timbre == 33 && notes[1].length == size);
  // a note let go of moves the rest up; selecting none, a step, then a note
  e.onFirmware([s](firmware::Instance& i) { i.removeSequencerNote(s, 2, 1); i.selectSequencerNote(s, -1, -1); });
  CHECK(waitFor([&f, s, p] { return !f.sequencerStep(s, p, 2)[3].used; }));
  notes = f.sequencerStep(s, p, 2);
  CHECK(notes[0].note == 62 && notes[1].note == 65 && notes[2].note == 67 && f.sequencerState(s).selectedStep == -1);
  e.onFirmware([s](firmware::Instance& i) { i.selectSequencerNote(s, 2, 1); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).selectedNote == 1; }));
  // copied onto step 5, then step 2 cleared
  e.onFirmware([s](firmware::Instance& i) { i.copySequencerStep(s, 2, 5); i.clearSequencerStep(s, 2); });
  CHECK(waitFor([&f, s, p] { return !f.sequencerStep(s, p, 2)[0].used; }));
  notes = f.sequencerStep(s, p, 5);
  CHECK(notes[0].note == 62 && notes[2].note == 67 && !notes[3].used);
  CHECK(f.sequencerState(s).selectedNote == -1 && waitFor([&f, colours] { return f.led(3, 0).color == colours.empty; }));
  e.onFirmware([s](firmware::Instance& i) { i.clearSequencerStep(s, 5); i.selectSequencerNote(s, -1, -1); });
  CHECK(waitFor([&f, s, p] { return !f.sequencerStep(s, p, 5)[0].used; }));
  // a note sounded for a moment as a picked note sounds, its own end after it, and none for a note
  // out of range
  drained(e);
  // a split transposed a fifth up, which the preview leaves out, as the note picked is the note heard
  nrpn(e, 37 + 100 * s, 14);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  e.onFirmware([s](firmware::Instance& i) { i.previewSequencerNote(s, 38, 96); i.previewSequencerNote(s, 128, 96); });
  std::vector<std::vector<uint8_t>> heard;
  int on = -1, off = -1;
  auto judge = [&] {
    on = off = -1;
    for (size_t m = 0; m < heard.size(); ++m) {
      auto& msg = heard[m];
      if (msg.size() != 3) continue;
      if ((msg[0] & 0xf0) == 0x90 && msg[2] > 0) on = on < 0 && msg[1] == 38 && msg[2] == 96 ? (int) m : 1000;
      else if (((msg[0] & 0xf0) == 0x80 || (msg[0] & 0xf0) == 0x90) && msg[1] == 38) off = (int) m;
    }
  };
  waitFor([&] {
    for (auto& msg : e.takeMidiOut()) heard.push_back(msg);
    judge();
    return off > on && on >= 0;
  });
  // whatever the queue still held behind them
  for (auto& msg : drained(e)) heard.push_back(msg);
  judge();
  nrpn(e, 37 + 100 * s, 7);
  // a pad above the highest note has none: rows sixteen semitones apart, the octave's own offset
  // replaced by a custom one
  int rowOffset = f.nrpn(227), custom = f.nrpn(253);
  nrpn(e, 253, 32);
  nrpn(e, 227, 12);
  CHECK(waitFor([&f] { return f.nrpn(227) == 12 && f.nrpn(253) == 32; }));
  CHECK(f.padNote(s, 1, 7) == -1 && f.padNote(s, 1, 0) >= 0);
  nrpn(e, 227, rowOffset);
  nrpn(e, 253, custom);
  CHECK(waitFor([&f, rowOffset, custom] { return f.nrpn(227) == rowOffset && f.nrpn(253) == custom; }));
  CHECK(on >= 0 && on < 1000 && off > on);
  nrpn(e, 35, special == firmware::Instance::nrpnUnknown ? 0 : special);
  CHECK(waitFor([&f] { return f.screen() == firmware::noScreen; }));
}

// the patterns and their settings as the pattern selector, the step size cells, the navigation and
// the muter set them, a pattern's data kept and given back, and the rows' notes per view
void the_bridge_sets_the_sequencers_patterns_and_settings() {
  auto& e = engine();
  auto& f = e.firmware();
  int special = f.nrpn(35);
  nrpn(e, 35, 4);
  CHECK(waitFor([&f] { return f.screen() == firmware::sequencerScreen; }));
  int s = f.sequencerShown(), first = f.sequencerState(s).pattern, other = (first + 1) % 4;
  auto kept = f.sequencerPatternData(s, other);
  CHECK(!kept.empty());
  // scales from the scale's notes, drums from the drum notes
  CHECK(f.sequencerRowNote(s, 0) == 48 && f.sequencerRowNote(s, 1) == 50 && f.sequencerRowNote(s, 7) == 60 && f.sequencerRowNote(s, 14) == -1);
  // without the notes left out of the rows, as the firmware's scale view skips them
  nrpn(e, 278, 1);
  CHECK(waitFor([&f, s] { return f.sequencerRowNote(s, 1) == 52; }) && f.sequencerRowNote(s, 0) == 48);
  nrpn(e, 278, 0);
  CHECK(waitFor([&f, s] { return f.sequencerRowNote(s, 1) == 50; }));
  e.onFirmware([s](firmware::Instance& i) { i.setSequencerView(s, 2); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).view == 2; }));
  CHECK(f.sequencerRowNote(s, 0) == f.drumNote(s, 0) && f.sequencerRowNote(s, 6) == f.drumNote(s, 6));
  e.onFirmware([s](firmware::Instance& i) { i.showSequencerPage(s, 0, 7); });
  // the rows counted from the bottom of all of them whichever are shown
  CHECK(waitFor([&f, s] { return f.sequencerState(s).rowOffset == 7; }) && f.sequencerRowNote(s, 0) == f.drumNote(s, 0) && f.sequencerRowNote(s, 13) == f.drumNote(s, 13));
  // the notes view selects the first step, as the view cells do
  e.onFirmware([s](firmware::Instance& i) { i.showSequencerPage(s, 0, 0); i.setSequencerView(s, 0); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).view == 0; }) && f.sequencerState(s).selectedStep == 0 && f.sequencerRowNote(s, 0) == -1);
  e.onFirmware([s](firmware::Instance& i) { i.setSequencerView(s, 1); i.selectSequencerNote(s, -1, -1); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).view == 1; }));
  // the second page, only at a page's first step
  int shown = f.sequencerStepsShown();
  // only at a page's first step
  auto settled = std::make_shared<std::atomic<bool>>(false);
  e.onFirmware([s, shown, settled](firmware::Instance& i) { i.showSequencerPage(s, shown + 1, 0); settled->store(true); });
  CHECK(waitFor([settled] { return settled->load(); }) && f.sequencerState(s).pageStart == 0);
  e.onFirmware([s, shown](firmware::Instance& i) { i.showSequencerPage(s, shown, 0); });
  CHECK(waitFor([&f, s, shown] { return f.sequencerState(s).pageStart == shown; }));
  e.onFirmware([s](firmware::Instance& i) { i.showSequencerPage(s, 0, 0); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).pageStart == 0; }));
  // a note on the other pattern, chosen while stopped at once, copied to the other split, cleared
  e.onFirmware([s, other](firmware::Instance& i) { i.selectSequencerPattern(s, other); i.addSequencerNote(s, 0, 50, 1, 90, 0); });
  CHECK(waitFor([&f, s, other] { return f.sequencerState(s).pattern == other && f.sequencerStep(s, other, 0)[0].used; }));
  auto otherKept = f.sequencerPatternData(1 - s, 3);
  e.onFirmware([s, other](firmware::Instance& i) { i.copySequencerPattern(s, other, 1 - s, 3); });
  CHECK(waitFor([&f, s] { return f.sequencerStep(1 - s, 3, 0)[0].note == 50; }));
  // its settings: step size with swing, a dotted size without, direction, loop and length
  e.onFirmware([s](firmware::Instance& i) {
    i.setSequencerStepSize(s, 6, true);
    i.setSequencerDirection(s, 2);
    i.setSequencerLoopPage(s, true);
    i.setSequencerLength(s, 5);
    i.setSequencerLength(s, 33);
    i.setSequencerStepSize(s, 7, false);
  });
  CHECK(waitFor([&f, s, other] { return f.sequencerPattern(s, other).length == 5; }));
  auto settings = f.sequencerPattern(s, other);
  CHECK(settings.stepSize == 6 && settings.swing && settings.direction == 2 && settings.loopPage);
  e.onFirmware([s](firmware::Instance& i) { i.setSequencerStepSize(s, 18, true); });
  CHECK(waitFor([&f, s, other] { return f.sequencerPattern(s, other).stepSize == 18; }) && !f.sequencerPattern(s, other).swing);
  // muted and running, as the muter and Play/Stop do, and a pattern chosen while running waits
  e.onFirmware([s](firmware::Instance& i) { i.muteSequencer(s, true); i.playSequencer(s, true); });
  // once its first step has played, before which a pattern chosen takes over at once
  CHECK(waitFor([&f, s] { return f.sequencerState(s).running && f.sequencerState(s).muted && f.sequencerState(s).position >= 0; }));
  e.onFirmware([s, first](firmware::Instance& i) { i.selectSequencerPattern(s, first); });
  CHECK(waitFor([&f, s, first] { return f.sequencerState(s).nextPattern == first; }) && f.sequencerState(s).pattern == other);
  // where it plays next, as Switch 2 held with a step moves it, going forward
  // the step it plays next is the one moved to, not the one after where it was
  auto from = std::make_shared<std::atomic<int>>(-2);
  e.onFirmware([s, from](firmware::Instance& i) {
    i.setSequencerDirection(s, 0);
    int at = i.sequencerState(s).position, to = (at + 3) % 5;
    i.moveSequencerPlayhead(s, to);
    from->store(at * 10 + to);
  });
  CHECK(waitFor([from] { return from->load() >= 0; }));
  int was = from->load() / 10, to = from->load() % 10;
  CHECK(waitFor([&f, s, was] { return f.sequencerState(s).position != was; }) && f.sequencerState(s).position == to && f.sequencerState(s).forward);
  e.onFirmware([s](firmware::Instance& i) { i.playSequencer(s, false); i.muteSequencer(s, false); });
  CHECK(waitFor([&f, s] { return !f.sequencerState(s).running && !f.sequencerState(s).muted; }));
  // asked for what it already is, it stays so
  auto asked = std::make_shared<std::atomic<bool>>(false);
  e.onFirmware([s, asked](firmware::Instance& i) { i.muteSequencer(s, false); i.playSequencer(s, false); asked->store(true); });
  CHECK(waitFor([asked] { return asked->load(); }) && !f.sequencerState(s).muted && !f.sequencerState(s).running);
  // the data given back as it was, and the copy cleared
  e.onFirmware([s, other, kept](firmware::Instance& i) { i.setSequencerPatternData(s, other, kept); i.clearSequencerPattern(1 - s, 3); });
  CHECK(waitFor([&f, s, other, kept] { return f.sequencerPatternData(s, other) == kept; }));
  CHECK(waitFor([&f, s] { return !f.sequencerStep(1 - s, 3, 0)[0].used; }));
  e.onFirmware([s, otherKept](firmware::Instance& i) { i.setSequencerPatternData(1 - s, 3, otherKept); });
  CHECK(waitFor([&f, s, otherKept] { return f.sequencerPatternData(1 - s, 3) == otherKept; }));
  e.onFirmware([s, first](firmware::Instance& i) { i.selectSequencerPattern(s, first); });
  CHECK(waitFor([&f, s, first] { return f.sequencerState(s).pattern == first; }));
  // the other split shown, as a tap on SPLIT shows it, which has no sequencer on, then this one again
  e.onFirmware([s](firmware::Instance& i) { i.showSequencerSplit(1 - s); });
  CHECK(waitFor([&f, s] { return f.shownSplit() == 1 - s; }) && f.sequencerShown() == -1);
  e.onFirmware([s](firmware::Instance& i) { i.showSequencerSplit(s); });
  CHECK(waitFor([&f, s] { return f.sequencerShown() == s; }));
  nrpn(e, 35, special == firmware::Instance::nrpnUnknown ? 0 : special);
  CHECK(waitFor([&f] { return f.screen() == firmware::noScreen; }));
}

// a tap through the bridge timed as the Tap Tempo switch times it, the tempo shown at once on Global
// Settings, as the switch shows it
void the_bridge_taps_the_tempo_as_its_switch_does() {
  auto& e = engine();
  auto& f = e.firmware();
  int before = f.tempo();
  auto tapCell = [&e](int row) {
    e.press(0, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(0, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  tapCell(0);
  CHECK(waitFor([&f] { return f.screen() == firmware::globalScreen; }));
  auto lights = [&f] {
    std::vector<int> all;
    for (int col = 0; col < f.columns(); ++col)
      for (int row = 0; row < 8; ++row) all.push_back(f.led(col, row).color * 16 + f.led(col, row).display);
    return all;
  };
  e.onFirmware([](firmware::Instance& i) { i.setNrpn(238, 60); });
  CHECK(waitFor([&f] { return f.tempo() == 60; }));
  auto shown = lights();
  for (int k = 0; k < 3; ++k) {
    e.onFirmware([](firmware::Instance& i) { i.tapTempo(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
  CHECK(f.tempo() > 80 && lights() != shown);
  e.onFirmware([before](firmware::Instance& i) { i.setNrpn(238, before); });
  CHECK(waitFor([&f, before] { return f.tempo() == before; }));
  tapCell(0);
  CHECK(waitFor([&f] { return f.screen() == firmware::noScreen; }));
}

// the projects in the flash as the projects screen loads and saves them: the one played saved with
// its tempo, loaded back with both sequencers stopped, another project stored in a slot with its
// own tempo leaving the one played alone, and the one played given back with the slot it came from
void the_bridge_loads_saves_and_stores_projects() {
  auto& e = engine();
  auto& f = e.firmware();
  int special = f.nrpn(35);
  nrpn(e, 35, 4);
  CHECK(waitFor([&f] { return f.screen() == firmware::sequencerScreen; }));
  // none loaded, whatever an earlier test left
  e.onFirmware([](firmware::Instance& i) { i.restoreSequencerProject(i.currentProject(), -1); });
  CHECK(waitFor([&f] { return f.loadedProject() == -1; }));
  int s = f.sequencerShown(), loaded = f.loadedProject(), tempo = f.tempo();
  CHECK(f.sequencerProjects() == 16);
  auto kept5 = f.storedProject(5), kept6 = f.storedProject(6);
  CHECK(!kept5.empty());
  // every slot as the firmware keeps it taken, never bytes it couldn't have stored
  bool slotsValid = true;
  for (int slot = 0; slot < 16; ++slot) slotsValid = slotsValid && f.sequencerProjectValid(f.storedProject(slot));
  CHECK(slotsValid && f.sequencerProjectValid(f.currentProject()) && !f.sequencerProjectValid({ 1, 2, 3 }));
  // on an empty pattern, whatever the tests before left on it
  e.onFirmware([s](firmware::Instance& i) { i.clearSequencerPattern(s, i.sequencerState(s).pattern); i.addSequencerNote(s, 0, 60, 1, 99, 0); i.setNrpn(238, 140); });
  CHECK(waitFor([&f] { return f.tempo() == 140; }));
  auto played = f.currentProject();
  CHECK(f.projectTempo(played) == 140 && f.projectStep(played, s, f.sequencerState(s).pattern, 0)[0].note == 60);
  CHECK(f.projectPattern(played, s, 0).length == f.sequencerPattern(s, 0).length);
  // a project with a pattern longer than the firmware's steps, a step size it doesn't have, a note
  // on the steps' row or no tempo refused, the one played and the slot left as they were
  {
    size_t patternSize = f.sequencerPatternData(0, 0).size(), steps = (size_t) (f.sequencerSteps() * f.sequencerNotesPerStep() * 6);
    size_t pattern = (size_t) s * (played.size() / 2 & ~(size_t) 3) + (size_t) f.sequencerState(s).pattern * patternSize;
    auto bad = [&](std::function<void(std::vector<uint8_t>&)> spoil, std::function<bool(const std::vector<uint8_t>&)> spoilt) {
      auto blob = played;
      spoil(blob);
      CHECK(spoilt(blob) && !f.sequencerProjectValid(blob));
      return blob;
    };
    auto longer = bad([&](std::vector<uint8_t>& b) { b[pattern + steps + 10] = 40; }, [&](const std::vector<uint8_t>& b) { return f.projectPattern(b, s, f.sequencerState(s).pattern).length == 40; });
    auto sizeless = bad([&](std::vector<uint8_t>& b) { b[pattern + steps] = 0; }, [&](const std::vector<uint8_t>& b) { return f.projectPattern(b, s, f.sequencerState(s).pattern).stepSize == 0; });
    auto lowRow = bad([&](std::vector<uint8_t>& b) { b[pattern] &= 0xfe; b[pattern + 1] = 0; b[pattern + 2] &= 0x7f; }, [&](const std::vector<uint8_t>& b) { return f.projectStep(b, s, f.sequencerState(s).pattern, 0)[0].length == 0; });
    // a note on the low row taken, which Notes view's painting can move it to
    auto onLowRow = played;
    onLowRow[pattern + 4] &= 0xfe;
    onLowRow[pattern + 5] &= 0x3f;
    CHECK(f.projectStep(onLowRow, s, f.sequencerState(s).pattern, 0)[0].row == 0 && f.sequencerProjectValid(onLowRow));
    // the tempo's two bytes, wherever the padding puts them near the end
    size_t at = played.size() - 2;
    while (at > played.size() - 8 && !(played[at] == 140 && played[at + 1] == 0)) --at;
    auto still = bad([&](std::vector<uint8_t>& b) { b[at] = b[at + 1] = 0; }, [&](const std::vector<uint8_t>& b) { return f.projectTempo(b) == 0; });
    // a tempo taps or a MIDI clock took past the settings' 360 taken
    auto fast = played;
    fast[at] = (uint8_t) (365 & 0xff);
    fast[at + 1] = (uint8_t) (365 >> 8);
    CHECK(f.projectTempo(fast) == 365 && f.sequencerProjectValid(fast));
    // the left split's first drum note, after its four patterns
    bad([&](std::vector<uint8_t>& b) { b[4 * patternSize] = 200; }, [](const std::vector<uint8_t>&) { return true; });
    auto data = f.sequencerPatternData(s, f.sequencerState(s).pattern), longPattern = data;
    longPattern[steps + 10] = 40;
    auto kept0 = f.storedProject(0);
    e.onFirmware([longer, sizeless, lowRow, still, longPattern, s](firmware::Instance& i) {
      i.storeSequencerProject(0, longer);
      i.restoreSequencerProject(sizeless, 3);
      i.restoreSequencerProject(lowRow, 3);
      i.restoreSequencerProject(still, 3);
      i.setSequencerPatternData(s, i.sequencerState(s).pattern, longPattern);
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(f.storedProject(0) == kept0 && f.currentProject() == played && f.loadedProject() == -1 && f.sequencerPatternData(s, f.sequencerState(s).pattern) == data);
  }
  // saved, then changed, then loaded back
  e.onFirmware([](firmware::Instance& i) { i.saveSequencerProject(5); });
  CHECK(waitFor([&f, played] { return f.storedProject(5) == played; }) && f.loadedProject() == loaded);
  e.onFirmware([s](firmware::Instance& i) { i.clearSequencerPattern(s, i.sequencerState(s).pattern); i.setNrpn(238, 100); i.playSequencer(s, true); });
  CHECK(waitFor([&f, s] { return f.tempo() == 100 && f.sequencerState(s).running; }));
  auto other = f.currentProject();
  e.onFirmware([](firmware::Instance& i) { i.loadSequencerProject(5); });
  CHECK(waitFor([&f] { return f.loadedProject() == 5 && f.tempo() == 140; }));
  CHECK(f.settingsVersion() == 18);
  CHECK(f.currentProject() == played && !f.sequencerState(s).running);
  // another project stored with its own tempo, the one played left as it was
  e.onFirmware([other](firmware::Instance& i) { i.storeSequencerProject(6, other); });
  CHECK(waitFor([&f, other] { return f.storedProject(6) == other; }) && f.projectTempo(f.storedProject(6)) == 100);
  CHECK(f.currentProject() == played && f.tempo() == 140);
  // a note selected let go of where the project loaded has none in its place, so that the step's
  // faders never make one of nothing
  int shownPattern = f.sequencerState(s).pattern;
  e.onFirmware([s](firmware::Instance& i) { i.selectSequencerNote(s, 0, 0); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).selectedNote == 0; }));
  e.onFirmware([](firmware::Instance& i) { i.loadSequencerProject(6); });
  CHECK(waitFor([&f] { return f.loadedProject() == 6; }) && f.sequencerState(s).selectedNote == -1 && f.sequencerState(s).selectedStep == -1 && f.sequencerState(s).pattern == shownPattern);
  e.onFirmware([played](firmware::Instance& i) { i.restoreSequencerProject(played, 5); });
  CHECK(waitFor([&f, played] { return f.currentProject() == played; }));
  e.onFirmware([s](firmware::Instance& i) { i.selectSequencerNote(s, 0, 0); });
  CHECK(waitFor([&f, s] { return f.sequencerState(s).selectedNote == 0; }));
  // the one played before the load given back, with the slot it came from
  e.onFirmware([other, loaded](firmware::Instance& i) { i.restoreSequencerProject(other, loaded); });
  CHECK(waitFor([&f, other] { return f.currentProject() == other; }) && f.loadedProject() == loaded && f.tempo() == 100 && f.sequencerState(s).selectedNote == -1 && f.sequencerState(s).selectedStep == -1);
  // the slots and the tempo as they were
  e.onFirmware([kept5, kept6, tempo](firmware::Instance& i) { i.storeSequencerProject(5, kept5); i.storeSequencerProject(6, kept6); i.setNrpn(238, tempo); });
  CHECK(waitFor([&f, kept5, kept6] { return f.storedProject(5) == kept5 && f.storedProject(6) == kept6; }));
  nrpn(e, 35, special == firmware::Instance::nrpnUnknown ? 0 : special);
  CHECK(waitFor([&f] { return f.screen() == firmware::noScreen; }));
}

// the sequencer has no screen of its own in the firmware: it takes over the playing display
void the_bridge_reports_the_sequencer_and_its_settings() {
  auto& e = engine();
  auto tap = [&e](int col, int row) {
    e.press(col, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  // Per-Split Settings, then SEQUENCER in the Special column, then back to the playing display
  tap(0, 7);
  tap(14, 4);
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerScreen; }));
  CHECK(!e.firmware().showingSettings());
  CHECK(!e.firmware().sequencerNoteSelected());
  // a note put on the grid is selected, for its faders
  tap(1, 3);
  CHECK(waitFor([&e] { return e.firmware().sequencerNoteSelected(); }));
  tap(9, 3);
  CHECK(waitFor([&e] { return !e.firmware().sequencerNoteSelected(); }));
  // Switch 1 opens the sequencer's settings on its projects page
  tap(0, 3);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerProjectsScreen; }));
  tap(0, 3);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::sequencerScreen; }));
  // the note taken out again and the sequencer off, for the tests that follow
  tap(1, 3);
  tap(0, 7);
  tap(14, 4);
  tap(0, 7);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// a screen's touches land where the default calibration puts them, so every unit counts as
// calibrated, its CALIBRATE cell in Global Settings lit green
void every_unit_is_calibrated() {
  auto& e = engine();
  CHECK(e.firmware().calibrated());
  // the shared engine is a 128, whose default calibration a later boot would otherwise reject
  CHECK(e.firmware().calibrationHolds());
  auto tap = [&e](int row) {
    e.press(0, row, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    e.release(0, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  tap(0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::globalScreen; }));
  CHECK(e.firmware().led(16, 3).color == 3);
  tap(0);
  CHECK(waitFor([&e] { return e.firmware().screen() == firmware::noScreen; }));
}

// the name as each model's panel prints it, with its rule and line under it, far longer than high
void the_nameplate_is_the_panels() {
  for (int model : { 128, 200 }) {
    auto plate = Surface::nameplate(model), alone = Surface::name(model);
    CHECK(plate.isValid() && alone.isValid());
    CHECK(plate.getWidth() > 6 * plate.getHeight());
    // the name alone is as wide and only as high as the name
    CHECK(alone.getWidth() == plate.getWidth());
    CHECK(alone.getHeight() < plate.getHeight() * 2 / 3);
  }
  // the 128's name carries its number, so it's longer for its height
  auto aspect = [](const juce::Image& image) { return (float) image.getWidth() / (float) image.getHeight(); };
  CHECK(aspect(Surface::name(128)) > aspect(Surface::name(200)) * 1.15f);
  CHECK(aspect(Surface::nameplate(128)) > aspect(Surface::nameplate(200)) * 1.1f);
}

void the_engines_ports_are_listed_by_their_identifiers() {
  auto& e = engine();
  if (!e.hasVirtualPorts()) return;
  auto has = [&](const juce::Array<juce::MidiDeviceInfo>& ports, const juce::String& id) {
    return std::any_of(ports.begin(), ports.end(), [&](auto& port) { return port.identifier == id && port.name == e.portName(); });
  };
  // JUCE lists a new port once CoreMIDI tells the main thread's run loop about it
  bool listed = false;
  for (int tries = 0; tries < 100 && !listed; ++tries) {
    listed = has(juce::MidiInput::getAvailableDevices(), e.outputIdentifier()) && has(juce::MidiOutput::getAvailableDevices(), e.inputIdentifier());
#if JUCE_MAC
    if (!listed) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
#else
    if (!listed) std::this_thread::sleep_for(std::chrono::milliseconds(10));
#endif
  }
  CHECK(listed);
}

void painted_bold_text_is_mulish_bold() {
  auto* lf = dynamic_cast<LinnLookAndFeel*>(&juce::LookAndFeel::getDefaultLookAndFeel());
  CHECK(lf != nullptr);
  CHECK(LinnLookAndFeel::boldFont(13).getTypefacePtr() == lf->bold);
  CHECK(Surface::labelFontOfHeight(13).getTypefacePtr() == lf->bold);
}

void the_bridge_reports_the_bend_range() {
  engine();
  CHECK(engine().firmware().bendRange() == 2);
}

// Switch 1 on Latch or Legato, tapped on, holds an arpeggio after the finger lifts, until the bridge
// switches it off: its light goes out, and the next arpeggio stops with its finger; Both Pedals too
void the_bridge_releases_a_latch_switched_on() {
  auto& e = engine();
  int was = e.firmware().switchAssignment(3);
  nrpn(e, 35, 1);
  for (int assignment : { 9, 8 }) {
    e.onFirmware([assignment](firmware::Instance& i) { i.assignSwitch(3, assignment); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    e.press(0, 3, 0.5f, 0.5f);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    e.release(0, 3);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(e.firmware().led(0, 3).display != 0);
    e.press(3, 3, 0.5f, 0.5f);
    CHECK(waitFor([&e] { return e.firmware().arpeggiating(); }));
    e.release(3, 3);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(e.firmware().arpeggiating());
    e.onFirmware([](firmware::Instance& i) { i.releaseLatches(); });
    CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
    CHECK(waitFor([&e] { return e.firmware().led(0, 3).display == 0; }));
    e.press(3, 3, 0.5f, 0.5f);
    CHECK(waitFor([&e] { return e.firmware().arpeggiating(); }));
    e.release(3, 3);
    CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
  }
  // Both Pedals, the fifth switch, on Latch while both are down, each pedal on CC 65, which leaves the
  // arpeggiator as it is
  int leftWas = e.firmware().switchAssignment(0), rightWas = e.firmware().switchAssignment(1), bothWas = e.firmware().switchAssignment(4);
  e.onFirmware([](firmware::Instance& i) { i.assignSwitch(0, 3); i.assignSwitch(1, 3); i.assignSwitch(4, 9); });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  e.setFootSwitch(0, true);
  e.setFootSwitch(1, true);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  e.press(3, 3, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().arpeggiating(); }));
  e.release(3, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(e.firmware().arpeggiating());
  e.onFirmware([](firmware::Instance& i) { i.releaseLatches(); });
  CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
  e.setFootSwitch(0, false);
  e.setFootSwitch(1, false);
  e.onFirmware([leftWas, rightWas, bothWas](firmware::Instance& i) { i.assignSwitch(0, leftWas); i.assignSwitch(1, rightWas); i.assignSwitch(4, bothWas); });
  // back as it was, for the tests after
  e.onFirmware([was](firmware::Instance& i) { i.assignSwitch(3, was); });
  nrpn(e, 35, 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

// NRPN 230 assigns the left foot switch, 231 the right
void the_bridge_reports_which_foot_switches_latch() {
  auto& e = engine();
  // the defaults: the arpeggiator on the left and sustain on the right
  CHECK(e.firmware().footSwitchLatches(0) && e.firmware().footSwitchLatches(1));
  // octave up, which acts once
  nrpn(e, 230, 1);
  CHECK(waitFor([&] { return !e.firmware().footSwitchLatches(0); }));
  CHECK(e.firmware().footSwitchLatches(1));
  // back to the arpeggiator, for the tests after
  nrpn(e, 230, 4);
  CHECK(waitFor([&] { return e.firmware().footSwitchLatches(0); }));
}

// NRPN 35 turns the left split's arpeggiator on, and NRPN 231 9 makes the right foot switch Latch
void the_bridge_reports_an_arpeggio_playing() {
  auto& e = engine();
  nrpn(e, 35, 1);
  nrpn(e, 231, 9);
  CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
  e.press(3, 3, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().arpeggiating(); }));
  e.release(3, 3);
  CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
  // latched by the pedal after the finger lifts, until the pedal comes up
  e.setFootSwitch(1, true);
  e.press(3, 3, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().arpeggiating(); }));
  e.release(3, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(e.firmware().arpeggiating());
  e.setFootSwitch(1, false);
  CHECK(waitFor([&e] { return !e.firmware().arpeggiating(); }));
  // back to sustain and no arpeggiator, for the tests after, a held note then no arpeggio
  nrpn(e, 231, 2);
  nrpn(e, 35, 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  e.press(3, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(!e.firmware().arpeggiating());
  e.release(3, 3);
}

// NRPN 238 sets the tempo, as an editor would
void a_note_sent_on_a_splits_note_channel_lights_its_pads() {
  auto& e = engine();
  auto lights = [&e] {
    std::vector<int> colours;
    for (int col = 1; col < e.columnCount(); ++col)
      for (int row = 0; row < 8; ++row) colours.push_back(e.firmware().led(col, row).color);
    return colours;
  };
  int reference = -1;
  auto rowsLit = [&](const std::vector<int>& before) {
    std::set<int> rows;
    auto now = lights();
    for (size_t i = 0; i < now.size(); ++i) {
      if (now[i] != before[i]) rows.insert((int) i % 8);
    }
    return (int) rows.size();
  };
  // ending on one channel, the default, for the tests after
  for (int mode : { 1, 2, 0 }) {
    // the left split's MIDI mode, NRPN 0
    uint8_t set[] = { 0xB0, 99, 0, 0xB0, 98, 0, 0xB0, 6, 0, 0xB0, 38, (uint8_t) mode, 0xB0, 101, 127, 0xB0, 100, 127 };
    e.sendMidi(set, sizeof(set));
    drained(e);
    auto before = lights();
    auto channels = e.firmware().noteChannels(0);
    CHECK(!channels.empty());
    // every channel the split plays on, its main one first, then its per-note or per-row ones, each
    // once: the left split's defaults, main channel 1, per-note channels 2 to 8 and rows from channel
    // 1, which no NRPN query answers
    std::vector<int> expected = mode == 1 ? std::vector<int> { 1, 2, 3, 4, 5, 6, 7, 8 }
                              : mode == 2 ? std::vector<int> { 1, 2, 3, 4, 5, 6, 7, 8 } : std::vector<int> { 1 };
    auto midi = e.firmware().splitMidi(0);
    CHECK(midi.channels() == expected && midi.mode == mode && midi.main == 1 && midi.mainSends && midi.bendRange == e.firmware().bendRangeOf(0));
    for (int channel : channels) {
      uint8_t on[] = { (uint8_t) (0x90 | (channel - 1)), 60, 100 };
      e.sendMidi(on, sizeof(on));
    }
    // as many rows as channel per note lights, where it's every possible pad
    CHECK(waitFor([&] { return rowsLit(before) >= juce::jmax(2, reference); }));
    if (reference < 0) reference = rowsLit(before);
    for (int channel : channels) {
      uint8_t off[] = { (uint8_t) (0x80 | (channel - 1)), 60, 0 };
      e.sendMidi(off, sizeof(off));
    }
    CHECK(waitFor([&] { return lights() == before; }));
  }
  // whether split is on, as NRPN 200 sets it
  CHECK(!e.firmware().splitMidi(0).splitOn);
  nrpn(e, 200, 1);
  CHECK(waitFor([&e] { return e.firmware().splitMidi(0).splitOn && e.firmware().splitMidi(1).splitOn; }));
  nrpn(e, 200, 0);
  CHECK(waitFor([&e] { return !e.firmware().splitMidi(0).splitOn; }));
}

// the velocity of a press on a cell, struck that hard with that pressure to rise to, the cell
// held so that the next one can be pressed at once
int velocityOf(Engine& e, int col, int row, int strength, int pressure) {
  e.setStrike(strength);
  e.setPressure(pressure);
  e.takeMidiOut();
  e.press(col, row, 0.5f, 0.5f);
  for (int i = 0; i < 200; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    for (auto& m : e.takeMidiOut()) if (m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] > 0) return m[2];
  }
  return -1;
}

void a_strike_sets_the_velocity_whatever_the_pressure() {
  auto& e = engine();
  std::vector<int> light, firm;
  int col = 2;
  for (int strength : { 1, 4, 8, 12 }) {
    light.push_back(velocityOf(e, col++, 3, strength, 300));
    firm.push_back(velocityOf(e, col++, 3, strength, 1500));
  }
  for (int c = 2; c < col; ++c) e.release(c, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  e.setStrike(10);
  e.setPressure(600);
  // from the softest a touch can be to the hardest velocity there is, in even steps
  CHECK(light == std::vector<int>({ 20, 46, 87, 127 }));
  CHECK(firm == light);
}

// each strike is a touch by itself, so that its velocity is measured before its pressure rises
void the_softest_strike_is_felt_at_once() {
  auto& e = engine();
  for (int strength : { 1, 2 }) CHECK(velocityOf(e, 1 + strength, 3, strength, (int) Engine::strikeLevel(strength)) > 0);
  for (int c : { 2, 3 }) e.release(c, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  e.setStrike(10);
  e.setPressure(600);
}

void every_cell_strikes_alike() {
  auto& e = engine();
  int last = e.columnCount() - 1;
  std::vector<std::pair<int, int>> cells { { 1, 0 }, { last, 0 }, { last / 2, 4 }, { 1, 7 }, { last, 7 } };
  // one at a time, since the firmware takes the fourth corner of a rectangle for a phantom
  std::vector<int> velocities;
  for (auto [col, row] : cells) {
    velocities.push_back(velocityOf(e, col, row, 6, 600));
    e.release(col, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(60));
  }
  e.setStrike(10);
  for (int v : velocities) CHECK(v == velocities.front() && v > 0);
}

void letting_go_lowers_the_pressure_before_the_note_ends() {
  auto& e = engine();
  e.setPressure(1500);
  e.press(5, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  drained(e);
  e.release(5, 3);
  auto lifted = juce::Time::getMillisecondCounterHiRes();
  std::vector<int> pressures;
  double ended = -1;
  for (int i = 0; i < 100 && ended < 0; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    for (auto& m : e.takeMidiOut()) {
      int status = m[0] & 0xf0;
      if (m.size() == 3 && status == 0xa0) pressures.push_back(m[2]);
      if (m.size() == 2 && status == 0xd0) pressures.push_back(m[1]);
      if (m.size() == 3 && (status == 0x80 || (status == 0x90 && m[2] == 0))) ended = juce::Time::getMillisecondCounterHiRes();
    }
  }
  e.setPressure(600);
  CHECK(ended - lifted >= 25);
  // the firmware sends fewer pressures than scans, and a 0 just before the note off
  CHECK(pressures.size() >= 3 && pressures.back() == 0);
  for (size_t i = 1; i < pressures.size(); ++i) CHECK(pressures[i] < pressures[i - 1]);
}

void a_soft_press_rises_slowly_and_a_hard_one_at_once() {
  auto& e = engine();
  Engine::TouchView view;
  // a soft press is still well short of its pressure after 150 ms, however late a busy machine wakes
  // this test up
  e.setPressure(600);
  e.setStrike(1);
  e.press(5, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  double landed = Engine::strikeLevel(1);
  CHECK(e.touchAt(5, 3, view) && (view.z - landed) / (600 - landed) < 0.6);
  e.release(5, 3);
  CHECK(waitFor([&] { return !e.touchAt(5, 3, view); }));
  // and a higher pressure is reached sooner, which the rate sets whatever the clock does
  auto millisTo = [](double pressure) { return pressure / Engine::riseRate(1, pressure); };
  CHECK(millisTo(600) > 600 && millisTo(2400) < millisTo(600) / 1.5);
  e.setPressure(1500);
  e.setStrike(12);
  // some 30 ms of scans, since a slow machine makes fewer in that time
  int pressed = e.scanCount();
  e.press(5, 3, 0.5f, 0.5f);
  CHECK(waitFor([&] { return e.scanCount() >= pressed + 15; }));
  CHECK(e.touchAt(5, 3, view) && std::abs(view.z - 1500) < 60);
  e.release(5, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  e.setStrike(10);
  e.setPressure(600);
}

void lifted_sensor_limits_let_a_fourth_touch_into_a_column() {
  auto& e = engine();
  for (bool lifted : { false, true }) {
    e.firmware().liftSensorLimits(lifted);
    e.takeMidiOut();
    for (int row = 1; row <= 4; ++row) e.press(5, row, 0.5f, 0.5f);
    int sounding = 0;
    for (int i = 0; i < 50 && sounding < 4; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(4));
      sounding += noteOns(e.takeMidiOut());
    }
    for (int row = 1; row <= 4; ++row) e.release(5, row);
    std::this_thread::sleep_for(std::chrono::milliseconds(80));
    CHECK(sounding == (lifted ? 4 : 3));
  }
  e.firmware().liftSensorLimits(false);
}

// MIDI Through answers with what came in, so an answer given at once is out by the time the call
// returns, without the gaps around notes, each message with its own time, and nothing after it
void midi_is_answered_at_once_with_the_times_asked_for() {
  auto& e = engine();
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 1); });
  // along with what an earlier test's boot is still sending
  drained(e);
  double now = juce::Time::getMillisecondCounterHiRes();
  Engine::Timed notes[3] = { { { 0x90, 60, 100 }, 3, now - 9 }, { { 0x80, 60, 0 }, 3, now - 6 }, { { 0x90, 62, 100 }, 3, now - 3 } };
  CHECK(e.answerNow(notes, 3, 100000));
  auto out = e.takeTimedMidiOut();
  CHECK(out.size() == 3);
  for (size_t i = 0; i < out.size() && i < 3; ++i) {
    CHECK(out[i].second[1] == notes[i].bytes[1]);
    CHECK(std::abs(out[i].first * 1000 - notes[i].millis) < 0.01);
  }
  // what it sends by itself is stamped with the time it's sent again
  uint8_t off[] = { 0x80, 62, 0 };
  e.sendMidi(off, 3);
  CHECK(waitFor([&] { return !(out = e.takeTimedMidiOut()).empty(); }));
  CHECK(out.size() == 1 && out[0].first * 1000 >= now);
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 0); });
  e.takeMidiOut();
}

// clock ticks answered at once don't count in the tempo: the first tick after one, 8 ms later, which
// would count as 312 beats a minute, leaves it exactly as it was, however evenly the others came
void ticks_answered_at_once_are_no_tempo() {
  auto& e = engine();
  uint8_t start = 0xFA, tick = 0xF8, stop = 0xFC;
  auto taken = [&e] {
    CHECK(waitFor([&e] { return !e.firmware().midiInPending(); }));
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  };
  e.sendMidi(&start, 1);
  for (int i = 0; i < 24; ++i) {
    e.sendMidi(&tick, 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  taken();
  int before = e.firmware().tempo();
  for (int i = 0; i < 4; ++i) {
    double now = juce::Time::getMillisecondCounterHiRes();
    Engine::Timed moved[2] = { { { 0xF2, 0, 0 }, 3, now }, { { 0xF8 }, 1, now } };
    CHECK(e.answerNow(moved, 2, 100000));
    std::this_thread::sleep_for(std::chrono::milliseconds(8));
    e.sendMidi(&tick, 1);
    taken();
    CHECK(e.firmware().tempo() == before);
  }
  e.sendMidi(&stop, 1);
  taken();
  e.takeMidiOut();
}

// the firmware's thread and one that has it answer at once never run it at the same time: a clock
// started, ticked and stopped that way over and over loses and doubles nothing
void answering_at_once_and_the_firmwares_own_loop_take_turns() {
  auto& e = engine();
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 1); });
  // along with what an earlier test's boot is still sending
  drained(e);
  int given = 0;
  for (int i = 0; i < 300; ++i) {
    double now = juce::Time::getMillisecondCounterHiRes();
    uint8_t note = (uint8_t) (i % 128);
    Engine::Timed pair[2] = { { { 0x90, note, 100 }, 3, now }, { { 0x80, note, 0 }, 3, now } };
    if (e.answerNow(pair, 2, 100000)) ++given;
    std::this_thread::sleep_for(std::chrono::microseconds(i % 7 * 100));
  }
  auto out = e.takeMidiOut();
  CHECK(given > 250);
  CHECK((int) out.size() == 2 * given);
  for (size_t i = 0; i + 1 < out.size(); i += 2) CHECK(out[i].size() == 3 && out[i][0] == 0x90 && out[i + 1][0] == 0x80 && out[i][1] == out[i + 1][1]);
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 0); });
  e.takeMidiOut();
}

// nothing is answered at once while the firmware's own thread runs it, in a loop or for a change
// between two, or while it has no thread: the caller hears so after the time it had to wait
void nothing_is_answered_at_once_while_the_firmware_is_busy() {
  auto& e = engine();
  e.stop();
  std::atomic<int> sent { 0 };
  std::atomic<bool> hold { true };
  auto wait = [&hold] { for (int i = 0; i < 2000 && hold; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1)); };
  Engine::Timed on { { 0x90, 60, 100 }, 3, juce::Time::getMillisecondCounterHiRes() }, off { { 0x80, 60, 0 }, 3, on.millis };
  CHECK(!e.answerNow(&on, 1, 1000));
  // only the notes, since what a boot sends can still be on its way
  e.onMidiOut = [&](const juce::MidiMessage& m) { if (m.isNoteOnOrOff() && ++sent == 1) wait(); };
  e.start(128);
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 1); });
  // sent by a loop, which it's held in
  e.sendMidi(on.bytes, 3);
  CHECK(waitFor([&] { return sent == 1; }));
  double before = juce::Time::getMillisecondCounterHiRes();
  CHECK(!e.answerNow(&off, 1, 2000));
  double waited = juce::Time::getMillisecondCounterHiRes() - before;
  CHECK(waited >= 2 && waited < 500);
  CHECK(sent == 1);
  hold = false;
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(e.answerNow(&off, 1, 100000));
  CHECK(sent == 2);
  // held in a change
  hold = true;
  std::atomic<bool> changing { false };
  e.onFirmware([&](firmware::Instance&) { changing = true; wait(); });
  CHECK(waitFor([&] { return changing.load(); }));
  CHECK(!e.answerNow(&on, 1, 2000));
  CHECK(sent == 2);
  hold = false;
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  CHECK(e.answerNow(&on, 1, 100000));
  CHECK(e.answerNow(&off, 1, 100000));
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(254, 0); });
  e.stop();
  e.onMidiOut = nullptr;
  e.start(128);
  e.takeMidiOut();
}

// MIDI Through sends a note off and the next note on out back to back, as the arpeggiator and
// the sequencer do on a step, timed by when the firmware wrote them, its loops run one right after
// the other, since the engine's pauses between them take several milliseconds on a slow machine. A
// busy one holding the firmware's thread up still moves them either way: the gaps count from a time the firmware took before
// writing, so a hold-up before the first narrows them and one in between widens them. Each side
// takes the best of up to twenty tries in its own direction, counting only tries that heard all
// three, since MIDI Through comes on with the firmware's next pass.
void lifted_midi_note_gaps_send_back_to_back_notes_together() {
  auto& e = engine();
  e.onFirmware([](firmware::Instance& i) { i.setNrpn(254, 1); });
  for (bool lifted : { false, true }) {
    e.firmware().liftMidiNoteGaps(lifted);
    double best = lifted ? 1e9 : 0;
    int heard = 0;
    for (int attempt = 0; attempt < 20 && !(lifted ? best < 3 : best >= 3.8); ++attempt) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      e.takeMidiOut();
      std::vector<double> sent;
      changeNow(e, [&](firmware::Instance& i) {
        uint8_t in[] = { 0x90, 60, 100, 0x80, 60, 0, 0x90, 62, 100, 0x80, 62, 0 };
        i.feedMidi(in, sizeof(in));
        double until = juce::Time::getMillisecondCounterHiRes() + 100;
        while (sent.size() < 3 && juce::Time::getMillisecondCounterHiRes() < until) {
          for (int loops = 0; loops < 20; ++loops) i.loopOnce();
          for (auto& [time, m] : e.takeTimedMidiOut())
            if (m.size() == 3 && ((m[0] & 0xf0) == 0x90 || (m[0] & 0xf0) == 0x80)) sent.push_back(time);
        }
      });
      if (sent.size() < 3) continue;
      ++heard;
      double spread = (sent[2] - sent[0]) * 1000;
      best = lifted ? std::min(best, spread) : std::max(best, spread);
    }
    CHECK(heard > 0);
    CHECK(lifted ? best < 3 : best >= 3.8);
  }
  e.firmware().liftMidiNoteGaps(false);
  e.onFirmware([](firmware::Instance& i) { i.setNrpn(254, 0); });
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  e.takeMidiOut();
}

void the_bridge_reports_the_tempo() {
  auto& e = engine();
  auto set = [&e](int bpm) {
    uint8_t m[] = { 0xB0, 99, 1, 0xB0, 98, 238 - 128, 0xB0, 6, (uint8_t) (bpm >> 7), 0xB0, 38, (uint8_t) (bpm & 127),
                    0xB0, 101, 127, 0xB0, 100, 127 };
    e.sendMidi(m, sizeof(m));
  };
  set(97);
  CHECK(waitFor([&e] { return e.firmware().tempo() == 97; }));
  set(120);
  CHECK(waitFor([&e] { return e.firmware().tempo() == 120; }));
}

void a_fresh_flash_starts_with_the_settings_given_and_a_saved_one_without() {
  auto& e = engine();
  int calls = 0;
  e.onFreshFlash = [&e, &calls] {
    ++calls;
    configureMpe(e);
  };
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  CHECK(calls == 1);
  // by the time it has started, for a sound that takes its bend range from it before the first note
  CHECK(e.firmware().bendRange() == 48);
  // stopping waits for the MIDI the MPE settings queued to go out, and no longer
  auto stopping = juce::Time::getMillisecondCounterHiRes();
  e.stop();
  CHECK(juce::Time::getMillisecondCounterHiRes() - stopping < 900);
  // a flash saved before is no fresh flash
  testFlash().createDirectory();
  auto image = e.firmware().flashImage();
  testFlash().getChildFile("flash-128.bin").replaceWithData(image.data(), image.size());
  e.start(128);
  CHECK(calls == 1);
  e.onFreshFlash = nullptr;
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  CHECK(e.firmware().bendRange() == 2);
  // nothing the last boot queued for MPE comes out after this one, which sends no RPNs
  e.takeMidiOut();
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  for (auto& m : e.takeMidiOut()) CHECK(!(m.size() == 3 && (m[0] & 0xf0) == 0xb0 && (m[1] == 100 || m[1] == 101)));
}

void a_reset_brings_back_the_first_settings_and_keeps_the_projects() {
  auto& e = engine();
  auto& f = e.firmware();
  e.stop();
  testFlash().deleteRecursively();
  e.saveLive = true;
  e.onFreshFlash = [&e] { configureMpe(e); };
  e.start(128);
  CHECK(waitFor([&f] { return f.bendRange() == 48; }));
  // every setting the bridge reads by its NRPN, and those that have none
  auto settings = [&] {
    std::vector<int> all;
    changeNow(e, [&](firmware::Instance& i) {
      for (int p = 0; p < 300; ++p) all.push_back(i.nrpn(p));
      for (int s = 0; s < 5; ++s) all.insert(all.end(), { i.switchAssignment(s), (int) i.switchBothSplits(s), i.switchCC(s, true), i.switchCC(s, false) });
      auto range = i.pressureRange();
      all.insert(all.end(), { range.start, range.full, i.shownSplit(), (int) i.calibrated() });
    });
    return all;
  };
  auto first = settings();
  auto port = e.outputIdentifier();
  auto message = f.audienceMessage(2);
  changeNow(e, [](firmware::Instance& i) {
    i.setNrpn(238, 97);
    i.saveSequencerProject(4);
    i.setNrpn(238, 143);
    i.loadSequencerProject(4);
    i.setNrpn(238, 111);
    i.setBendRange(0, 7);
    i.setNrpn(200, 1);
    i.setNrpn(227, 3);
    i.setAudienceMessage(2, "changed");
    i.assignSwitch(1, 9);
    i.setSwitchCC(3, true, 66);
  });
  CHECK(settings() != first && f.audienceMessage(2) == "changed");
  auto stored = f.storedProject(4), played = f.currentProject();
  // a pad held, and the sustain a tap on Switch 1 keeps on
  e.takeMidiOut();
  e.press(12, 5, 0.5f, 0.5f);
  e.press(0, 3, 0.5f, 0.5f);
  int noteOns = 0, noteOffs = 0;
  bool sustained = false;
  auto listen = [&] {
    for (auto& m : e.takeMidiOut()) {
      if (m.size() != 3) continue;
      if ((m[0] & 0xf0) == 0x90 && m[2] > 0) ++noteOns;
      if ((m[0] & 0xf0) == 0x80) ++noteOffs;
      if ((m[0] & 0xf0) == 0xb0 && m[1] == 66) sustained = m[2] > 0;
    }
  };
  CHECK(waitFor([&] { listen(); return noteOns == 1 && sustained; }));
  e.resetSettings();
  CHECK(waitFor([&] { listen(); return noteOffs == 1 && !sustained && f.bendRange() == 48; }));
  CHECK(noteOns == 1 && !e.isTouched(12, 5) && !e.isTouched(0, 3));
  CHECK(settings() == first);
  // the tempo is the project's, which stays
  CHECK(f.tempo() == 111);
  CHECK(f.audienceMessage(2) == message);
  CHECK(f.storedProject(4) == stored && f.currentProject() == played && f.loadedProject() == 4);
  // the port stays open, still plays, and the settings are in the file at once
  CHECK(e.hasVirtualPorts() && e.outputIdentifier() == port);
  e.press(12, 5, 0.5f, 0.5f);
  CHECK(waitFor([&] { listen(); return noteOns == 2; }));
  e.release(12, 5);
  juce::MemoryBlock saved;
  CHECK(testFlash().getChildFile("flash-128.bin").loadFileAsData(saved));
  e.stop();
  testFlash().getChildFile("flash-128.bin").replaceWithData(saved.getData(), saved.getSize());
  e.start(128);
  CHECK(f.bendRange() == 48 && f.audienceMessage(2) == message && f.storedProject(4) == stored);
  // out of a mode that sends no MIDI too
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(271, 1); });
  CHECK(f.serialMode());
  e.resetSettings();
  CHECK(waitFor([&f] { return !f.serialMode() && f.bendRange() == 48; }));
  e.onFreshFlash = nullptr;
  e.saveLive = false;
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
}

// what plays without a finger: a sequencer, an arpeggio and a note a switch on Legato holds
void a_reset_leaves_no_note_sounding() {
  auto& e = engine();
  auto& f = e.firmware();
  std::map<std::pair<int, int>, int> sounding;
  int heard = 0;
  bool stopped = false;
  auto listen = [&] {
    for (auto& m : e.takeMidiOut()) {
      stopped = stopped || m[0] == 0xfc;
      if (m.size() != 3) continue;
      bool on = (m[0] & 0xf0) == 0x90 && m[2] > 0, off = (m[0] & 0xf0) == 0x80 || ((m[0] & 0xf0) == 0x90 && m[2] == 0);
      if (on) sounding[{ m[0] & 0x0f, m[1] }] = 1, ++heard;
      if (off) sounding.erase({ m[0] & 0x0f, m[1] });
    }
  };
  // the sequencer, an arpeggio, a note held by Legato and an arpeggio held by Latch
  for (int what = 0; what < 4; ++what) {
    bool arpeggio = what != 0 && what != 2;
    e.stop();
    testFlash().deleteRecursively();
    e.start(128);
    e.takeMidiOut();
    sounding.clear();
    heard = 0;
    stopped = false;
    changeNow(e, [what, arpeggio](firmware::Instance& i) {
      i.setNrpn(238, what == 3 ? 180 : 60);
      if (what == 0) {
        i.setNrpn(35, 4);
        i.addSequencerNote(0, 0, 60, 3, 100, 64);
        i.setSequencerNoteValue(0, 0, 0, firmware::Instance::NoteValue::length, 96);
        i.playSequencer(0, true);
      }
      if (arpeggio) {
        i.setNrpn(35, 1);
        // the latched one a step every 28 ms, sooner than its note offs are all sent
        if (what == 3) i.setNrpn(236, 7);
        // an octave up too, which no finger holds
        i.setNrpn(237, 1);
      }
      if (what >= 2) i.assignSwitch(3, what == 2 ? 8 : 9);
    });
    if (what >= 2) {
      e.press(0, 3, 0.5f, 0.5f);
      CHECK(waitFor([&e] { return e.firmware().cellHeld(0, 3); }));
      e.release(0, 3);
      CHECK(waitFor([&e] { return !e.firmware().cellHeld(0, 3) && e.firmware().led(0, 3).display != 0; }));
    }
    if (what > 0) e.press(6, 4, 0.5f, 0.5f);
    CHECK(waitFor([&] { listen(); return heard > 0 && sounding.size() >= (arpeggio ? 2u : 1u); }));
    if (what == 2) {
      e.release(6, 4);
      CHECK(waitFor([&e] { return !e.firmware().cellHeld(6, 4); }));
      listen();
      CHECK(!sounding.empty());
    }
    if (arpeggio) {
      // more notes to let go of than are sent before the boot by themselves
      for (int col = 7; col < 15; ++col) e.press(col, 4, 0.5f, 0.5f);
      CHECK(waitFor([&e] { return e.firmware().cellHeld(14, 4); }));
      if (what > 2) {
        for (int col = 6; col < 15; ++col) e.release(col, 4);
        CHECK(waitFor([&e] { return !e.firmware().cellHeld(14, 4) && !e.firmware().cellHeld(6, 4); }) && f.arpeggiating());
      }
    }
    e.resetSettings();
    changeNow(e, [](firmware::Instance&) {});
    listen();
    CHECK(sounding.empty());
    int before = heard;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    listen();
    CHECK(heard == before && !f.arpeggiating());
    // what follows the sequencer's clock told to stop
    CHECK(stopped == (what == 0));
    // nor does the sequencer play on once it's shown again
    changeNow(e, [](firmware::Instance& i) { i.setNrpn(35, 4); });
    CHECK(f.sequencerState(0).on && !f.sequencerState(0).running);
  }
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
}

// a pad caught between its touch and its note, whose note would otherwise start once all is let go
// of
void letting_go_waits_for_a_strike_being_measured() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  bool caught = false, held = true;
  changeNow(e, [&](firmware::Instance& i) {
    i.setSensor(6, 4, 2000, 2000, 900);
    for (int loops = 0; loops < 1000 && !i.cellHeld(6, 4); ++loops) i.loopOnce();
    caught = i.cellHeld(6, 4);
    i.setSensor(6, 4, 0, 0, 0);
    i.letGoOfEverything();
    held = i.cellHeld(6, 4);
  });
  CHECK(caught && !held);
}

// a pad that never lets go, as while the firmware leaves its pads unread, holds the reset up only
// briefly
void letting_go_gives_up_on_a_held_pad() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  e.press(6, 4, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().cellHeld(6, 4); }));
  double took = 0;
  bool held = false;
  changeNow(e, [&](firmware::Instance& i) {
    double start = juce::Time::getMillisecondCounterHiRes();
    i.letGoOfEverything();
    took = juce::Time::getMillisecondCounterHiRes() - start;
    held = i.cellHeld(6, 4);
  });
  CHECK(held && took > 150 && took < 1500);
  e.release(6, 4);
  CHECK(waitFor([&e] { return !e.firmware().cellHeld(6, 4); }));
}

// asleep, the firmware sends no MIDI, a note its sequencer started before that among what it owes
void a_reset_wakes_a_sleeping_firmware() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  e.takeMidiOut();
  changeNow(e, [](firmware::Instance& i) {
    i.setNrpn(238, 30);
    i.setNrpn(35, 4);
    i.addSequencerNote(0, 0, 60, 3, 100, 64);
    i.setSequencerNoteValue(0, 0, 0, firmware::Instance::NoteValue::length, 96);
    i.playSequencer(0, true);
  });
  int ons = 0, offs = 0;
  auto listen = [&] {
    for (auto& m : e.takeMidiOut()) {
      ons += (m[0] & 0xf0) == 0x90 && m[2] > 0;
      offs += (m[0] & 0xf0) == 0x80;
    }
  };
  CHECK(waitFor([&] { listen(); return ons > 0; }));
  Engine::Timed tick;
  tick.bytes[0] = 0xfe;
  tick.size = 1;
  CHECK(tapSleep(e, [&] { return !e.answerNow(&tick, 1, 100000); }));
  listen();
  CHECK(ons > offs);
  double start = juce::Time::getMillisecondCounterHiRes();
  e.resetSettings();
  CHECK(juce::Time::getMillisecondCounterHiRes() - start < 900);
  listen();
  CHECK(ons == offs);
  CHECK(e.answerNow(&tick, 1, 100000));
}

// a script's sleep lasts until the firmware has run for as long too, here with its thread kept busy
// for part of it, as a busy computer does
void a_scripts_sleep_waits_for_the_firmware() {
  struct Target : CommandTarget {
    Engine& getEngine() override { return engine(); }
    bool saveScreenshot(const juce::File&, float) override { return false; }
    void setModel(int) override {}
    void setFootSwitch(int, bool) override {}
  } target;
  auto& e = engine();
  juce::TemporaryFile script(".txt");
  script.getFile().replaceWithText("press 5 3\nsleep 0.3\nrelease 5 3\n");
  auto slept = [&](int busy) {
    changeNow(e, [](firmware::Instance&) {});
    if (busy > 0) e.onFirmware([busy](firmware::Instance&) { std::this_thread::sleep_for(std::chrono::milliseconds(busy)); });
    double before = juce::Time::getMillisecondCounterHiRes();
    Commands commands(target, script.getFile().getFullPathName());
    CHECK(waitFor([&] { return e.isTouched(5, 3); }));
    CHECK(waitFor([&] { return !e.isTouched(5, 3); }));
    return juce::Time::getMillisecondCounterHiRes() - before;
  };
  CHECK(slept(0) >= 295);
  CHECK(slept(400) >= 600);
}

// a sleep animation keeps the firmware in one loop until a touch ends it, and neither a stop, a
// flash saved while it plays nor a reset waits for one
void a_sleep_animation_ends() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  Engine::Timed tick;
  tick.bytes[0] = 0xfe;
  tick.size = 1;
  auto plays = [&] { return e.firmware().sleepAnimating(); };
  auto ended = [&] { return !plays() && e.answerNow(&tick, 1, 60000); };
  auto lit = [&] {
    for (int col = 1; col < 17; ++col)
      for (int row = 0; row < 8; ++row)
        if (e.firmware().led(col, row).display != 0) return true;
    return false;
  };
  auto start = [&] {
    CHECK(tapSleep(e, plays));
    CHECK(!e.answerNow(&tick, 1, 60000));
    CHECK(waitFor(lit));
  };
  // SLEEP held there for its settings, slid to STR
  tapNow(e, 0, 0);
  tapNow(e, 15, 2, 1200);
  slideValue(e, { { 5, 3 }, { 6, 3 } });
  start();
  // the firmware's time runs on, for a script that waits for it
  double run = e.runMillis();
  CHECK(waitFor([&] { return e.runMillis() > run + 100; }));
  e.press(5, 5, 0.5f, 0.5f);
  CHECK(waitFor(ended));
  e.release(5, 5);
  CHECK(waitFor([&e] { return !e.firmware().cellHeld(5, 5); }));

  start();
  double before = juce::Time::getMillisecondCounterHiRes();
  e.stop();
  CHECK(juce::Time::getMillisecondCounterHiRes() - before < 900);
  e.start(128);
  CHECK(waitFor(ended));

  start();
  before = juce::Time::getMillisecondCounterHiRes();
  e.saveNow();
  CHECK(juce::Time::getMillisecondCounterHiRes() - before < 900);
  auto file = testFlash().getChildFile("flash-128.bin");
  juce::MemoryBlock playing;
  CHECK(file.loadFileAsData(playing));
  e.stop();
  juce::MemoryBlock stopped;
  CHECK(file.loadFileAsData(stopped) && stopped != playing);
  file.replaceWithData(playing.getData(), playing.getSize());
  std::atomic<bool> booted { false };
  std::thread boot([&] {
    e.start(128);
    booted = true;
  });
  bool byItself = waitFor([&] { return booted.load(); });
  CHECK(byItself);
  // so that a boot that stays in the animation fails the test instead of holding it up
  while (!booted) {
    e.firmware().endAnimation();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  boot.join();
  if (!byItself) {
    e.stop();
    testFlash().deleteRecursively();
    e.start(128);
    return;
  }
  CHECK(waitFor(ended));

  // what only reads waits for its end
  start();
  // most of its time is spent waiting
  auto worked = std::clock();
  before = juce::Time::getMillisecondCounterHiRes();
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  double share = 1000.0 * (double) (std::clock() - worked) / CLOCKS_PER_SEC / (juce::Time::getMillisecondCounterHiRes() - before);
  CHECK(share < 0.6);
  // thousands of readings on, what's counted of them stays small, or it would run over after a
  // while
  CHECK(plays() && e.firmware().sensorReadings() > 0 && e.firmware().sensorReadings() <= 2048);
  std::atomic<bool> looked { false }, changed { false }, reset { false };
  e.onFirmware([&looked](firmware::Instance&) { looked = true; }, Engine::Ends::nothing);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK(!looked && plays());
  e.onFirmware([&changed](firmware::Instance&) { changed = true; });
  CHECK(waitFor([&] { return changed.load(); }) && waitFor(ended));
  e.stop();
  e.onReset = [&reset] { reset = true; };
  e.start(128);
  start();
  e.resetSettings();
  CHECK(reset && waitFor(ended));
  e.stop();
  e.onReset = nullptr;
  e.start(128);
}

// OS update mode sends no MIDI, so a note still on as it's switched on is let go of once it's left
void a_reset_out_of_os_update_mode_lets_go_of_a_note() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  drained(e);
  e.press(6, 4, 0.5f, 0.5f);
  int on = 0, off = 0;
  auto listen = [&] {
    for (auto& m : e.takeMidiOut()) {
      if (m.size() != 3) continue;
      if ((m[0] & 0xf0) == 0x90 && m[2] > 0) ++on;
      else if ((m[0] & 0xf0) == 0x80 || (m[0] & 0xf0) == 0x90) ++off;
    }
  };
  CHECK(waitFor([&] { listen(); return on == 1; }));
  changeNow(e, [](firmware::Instance& i) { i.setNrpn(271, 1); });
  CHECK(e.firmware().serialMode() && off == 0);
  e.resetSettings();
  listen();
  CHECK(on == 1 && off == 1 && !e.firmware().serialMode());
}

// a scrolling text goes on to its end whatever change waits, unless it's touched or everything is
// reset
void a_scrolling_text_isnt_cut_short() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  std::atomic<bool> changed { false };
  auto show = [&] {
    changed = false;
    e.onFirmware([](firmware::Instance& i) {
      i.setAudienceMessage(0, "A LONG LINE");
      i.showAudienceMessage(0);
    });
    CHECK(waitFor([&e] { return e.firmware().animating(); }));
    e.onFirmware([&changed](firmware::Instance&) { changed = true; });
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    CHECK(!changed && e.firmware().animating());
  };
  show();
  e.press(5, 5, 0.5f, 0.5f);
  double before = juce::Time::getMillisecondCounterHiRes();
  CHECK(waitFor([&] { return changed.load(); }));
  CHECK(juce::Time::getMillisecondCounterHiRes() - before < 500);
  e.release(5, 5);
  CHECK(waitFor([&e] { return !e.firmware().cellHeld(5, 5); }));
  show();
  before = juce::Time::getMillisecondCounterHiRes();
  e.resetSettings();
  CHECK(changed && juce::Time::getMillisecondCounterHiRes() - before < 900);
  // nor does one started by a change just ahead of the reset hold it up
  e.onFirmware([](firmware::Instance& i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    i.setAudienceMessage(0, "A LONG LINE");
  });
  e.onFirmware([](firmware::Instance& i) { i.setNrpn(19, 12); });
  e.onFirmware([](firmware::Instance& i) { i.showAudienceMessage(0); });
  before = juce::Time::getMillisecondCounterHiRes();
  e.resetSettings();
  CHECK(e.firmware().bendRange() != 12 && juce::Time::getMillisecondCounterHiRes() - before < 900);
  // and once it's done, a text isn't cut short again
  show();
  e.press(5, 5, 0.5f, 0.5f);
  CHECK(waitFor([&] { return changed.load(); }));
  e.release(5, 5);
  CHECK(waitFor([&e] { return !e.firmware().cellHeld(5, 5); }));
}

// what a settings screen shows first is no setting that a boot reads back
void a_boot_shows_the_first_lights() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  tapNow(e, 0, 0);
  tapNow(e, 1, 2);
  CHECK(waitFor([&e] { return e.firmware().scaleSelectShown(); }));
  e.resetSettings();
  CHECK(!e.firmware().scaleSelectShown());
  // the switch chosen in Global Settings, and VIEW and a page of the settings screens, by their
  // lights
  auto shown = [&] {
    std::vector<std::vector<int>> screens;
    tapNow(e, 0, 7);
    screens.push_back(padColours(e));
    tapNow(e, 0, 7);
    tapNow(e, 0, 0);
    tapNow(e, 15, 2, 1200);
    screens.push_back(padColours(e));
    tapNow(e, 0, 0);
    return screens;
  };
  int chosen = e.firmware().selectedSwitch();
  auto first = shown();
  tapNow(e, 0, 7);
  tapNow(e, 2, 5);
  tapNow(e, 0, 7);
  tapNow(e, 0, 0);
  tapNow(e, 7, 2);
  tapNow(e, 15, 2, 1200);
  slideValue(e, { { 8, 5 }, { 8, 4 }, { 8, 3 } });
  tapNow(e, 0, 0);
  CHECK(e.firmware().selectedSwitch() != chosen);
  auto turned = shown();
  CHECK(turned[0] != first[0] && turned[1] != first[1]);
  // again when the machine stalled in the middle of a tap
  bool same = false;
  for (int n = 0; n < 3 && !same; ++n) {
    e.resetSettings();
    CHECK(e.firmware().selectedSwitch() == chosen);
    same = shown() == first;
  }
  CHECK(same);
}

// what the caller does next comes after the note offs and the boot
void a_reset_is_done_when_it_returns() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  std::atomic<int> resets { 0 };
  e.onReset = [&resets] { ++resets; };
  e.start(128);
  changeNow(e, [](firmware::Instance& i) { i.assignSwitch(3, 9); });
  e.press(6, 4, 0.5f, 0.5f);
  CHECK(waitFor([&e] { return e.firmware().cellHeld(6, 4); }));
  // the reset waits behind this one
  e.onFirmware([](firmware::Instance&) { std::this_thread::sleep_for(std::chrono::milliseconds(50)); });
  e.resetSettings();
  CHECK(resets == 1 && !e.firmware().cellHeld(6, 4) && e.firmware().switchAssignment(3) != 9);
  e.stop();
  e.onReset = nullptr;
  e.start(128);
}

// a switch on the MIDI clock starts off after a boot, so its clock has ended too: after a reset,
// with a Stop for what follows it, and after a start
void a_boot_ends_the_midi_clock_a_switch_runs() {
  auto& e = engine();
  int ticks = 0, stops = 0;
  auto listen = [&] {
    for (auto& m : e.takeMidiOut()) {
      ticks += m[0] == 0xf8;
      stops += m[0] == 0xfc;
    }
  };
  for (bool reset : { true, false }) {
    e.stop();
    testFlash().deleteRecursively();
    e.start(128);
    changeNow(e, [](firmware::Instance& i) { i.assignSwitch(3, 16); });
    e.takeMidiOut();
    ticks = stops = 0;
    e.press(0, 3, 0.5f, 0.5f);
    CHECK(waitFor([&] { listen(); return ticks > 2; }));
    e.release(0, 3);
    CHECK(waitFor([&e] { return !e.firmware().cellHeld(0, 3); }));
    if (reset) e.resetSettings();
    else {
      e.stop();
      e.start(128);
    }
    changeNow(e, [](firmware::Instance&) {});
    listen();
    CHECK(stops == (reset ? 1 : 0));
    ticks = 0;
    // some seven ticks' time
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    listen();
    CHECK(ticks == 0);
  }
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
}

// JUCE picks a port's identifier out of 1024 for a program without a bundle, as this one is
void the_ports_open_while_half_the_identifiers_are_taken() {
 #if JUCE_MAC
  std::vector<std::unique_ptr<juce::MidiOutput>> outputs;
  auto& e = engine();
  for (int tries = 0; tries < 2000 && outputs.size() < 512; ++tries)
    if (auto output = juce::MidiOutput::createNewDevice(e.portName())) outputs.push_back(std::move(output));
  CHECK(outputs.size() == 512);
  for (int starts = 0; starts < 6; ++starts) {
    e.start(e.firmware().columns() == 17 ? 128 : 200);
    CHECK(e.hasVirtualPorts());
  }
 #endif
}

void an_engine_without_ports_opens_none_and_keeps_its_flash_out_of_files() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  // the app's flash, which an engine without a file never boots from
  e.start(128);
  nrpn(e, 19, 12);
  const uint8_t keep[] = { 0xb0, 23, 0 };
  e.sendMidi(keep, sizeof(keep));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  e.stop();
  juce::MemoryBlock appFlash;
  CHECK(testFlash().getChildFile("flash-128.bin").loadFileAsData(appFlash));
  e.virtualPorts = false;
  e.flashInFile = false;
  e.bootFlash.clear();
  int fresh = 0;
  e.onFreshFlash = [&e, &fresh] {
    ++fresh;
    configureMpe(e);
  };
  e.start(128);
  CHECK(!e.hasVirtualPorts());
  CHECK(!e.status().contains("MIDI port"));
  CHECK(fresh == 1);
  CHECK(waitFor([&e] { return e.firmware().bendRange() == 48; }));
  // nothing stored yet, so a fresh flash stays fresh, its starting settings given again
  CHECK(e.currentFlash().empty());
  e.stop();
  CHECK(e.bootFlash.empty());
  e.start(128);
  CHECK(fresh == 2);
  // a change stored, as saving a light pattern stores everything, is kept, read while it runs
  nrpn(e, 19, 24);
  const uint8_t store[] = { 0xb0, 23, 0 };
  e.sendMidi(store, sizeof(store));
  // read once the firmware has taken the store in, which a busy machine's engine may not have yet:
  // it answers a query sent after the store only once it has
  e.takeMidiOut();
  nrpn(e, 299, 19);
  bool answered = false;
  CHECK(waitFor([&] {
    for (auto& m : e.takeMidiOut()) answered = answered || (m.size() == 3 && (m[0] & 0xf0) == 0xb0 && m[1] == 98 && m[2] == 19);
    return answered;
  }));
  CHECK(e.firmware().bendRange() == 24);
  std::vector<uint8_t> running = e.currentFlash();
  CHECK(running.size() == firmware::flashSize());
  e.stop();
  CHECK(e.bootFlash == running);
  CHECK(e.currentFlash() == running);
  e.start(128);
  CHECK(fresh == 2);
  CHECK(e.firmware().bendRange() == 24);
  e.stop();
  CHECK(e.bootFlash == running);
  juce::MemoryBlock still;
  CHECK(testFlash().getChildFile("flash-128.bin").loadFileAsData(still) && still == appFlash);
  testFlash().deleteRecursively();
  e.onFreshFlash = nullptr;
  e.bootFlash.clear();
  e.virtualPorts = true;
  e.flashInFile = true;
  e.start(128);
  CHECK(e.hasVirtualPorts());
  CHECK(e.firmware().bendRange() == 2);
}

// OS update (serial) mode, which plays nothing over MIDI, and User Firmware Mode left again
void the_bridge_goes_back_to_midi_from_update_and_user_firmware_mode() {
  auto& e = engine();
  nrpn(e, 271, 1);
  CHECK(waitFor([&e] { return e.firmware().serialMode(); }));
  e.onFirmware([](firmware::Instance& f) { f.backToMidi(); });
  CHECK(waitFor([&e] { return !e.firmware().serialMode(); }));
  nrpn(e, 245, 1);
  CHECK(waitFor([&e] { return e.firmware().userFirmwareMode(); }));
  e.onFirmware([](firmware::Instance& f) { f.backToMidi(); });
  CHECK(waitFor([&e] { return !e.firmware().userFirmwareMode(); }));
}

// a flash file saved with what the firmware plays with, which it hasn't stored, as while a
// sequencer runs, at once when asked and when the engine stops
void a_flash_file_saved_live_keeps_the_settings_the_firmware_hasnt_stored() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.saveLive = true;
  e.start(128);
  nrpn(e, 19, 24);
  CHECK(waitFor([&e] { return e.firmware().bendRange() == 24; }));
  e.saveNow();
  juce::MemoryBlock saved;
  CHECK(testFlash().getChildFile("flash-128.bin").loadFileAsData(saved));
  nrpn(e, 19, 12);
  CHECK(waitFor([&e] { return e.firmware().bendRange() == 12; }));
  e.stop();
  e.saveLive = false;
  e.start(128);
  CHECK(e.firmware().bendRange() == 12);
  e.stop();
  juce::MemoryBlock block = saved;
  testFlash().getChildFile("flash-128.bin").replaceWithData(block.getData(), block.getSize());
  e.start(128);
  CHECK(e.firmware().bendRange() == 24);
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
}

// the flash taken while the instrument plays with settings it hasn't stored, as one
// changed over MIDI is until a settings screen is left
void a_flash_kept_in_memory_holds_the_settings_the_firmware_hasnt_stored() {
  auto& e = engine();
  // the settings as they play kept for the start from the file at the end, as
  // a_flash_kept_in_memory_keeps_the_tempo_it_plays_at keeps them
  e.saveLive = true;
  e.stop();
  e.saveLive = false;
  e.virtualPorts = false;
  e.flashInFile = false;
  e.bootFlash.clear();
  e.onFreshFlash = [&e] { configureMpe(e); };
  e.start(128);
  CHECK(e.firmware().bendRange() == 48);
  CHECK(e.currentFlash().empty());
  nrpn(e, 19, 24);
  CHECK(waitFor([&e] { return e.firmware().bendRange() == 24; }));
  auto changed = e.currentFlash();
  CHECK(changed.size() == firmware::flashSize());
  e.stop();
  CHECK(e.bootFlash == changed);
  e.start(128);
  CHECK(e.firmware().bendRange() == 24);
  // unchanged since, the same flash
  CHECK(e.currentFlash() == changed);
  e.onFreshFlash = nullptr;
  e.stop();
  e.bootFlash.clear();
  e.virtualPorts = true;
  e.flashInFile = true;
  e.start(128);
}

// a flash saved by a firmware that kept its settings in another layout, elsewhere in the
// flash: they're converted as the Updater's restore converts them, or the flash starts fresh
void a_boot_flash_of_another_layout_gives_its_settings_converted() {
  auto& e = engine();
  // the settings as they play kept for the start from the file at the end, as
  // a_flash_kept_in_memory_keeps_the_tempo_it_plays_at keeps them
  e.saveLive = true;
  e.stop();
  e.saveLive = false;
  e.virtualPorts = false;
  e.flashInFile = false;
  e.onFreshFlash = [&e] { configureMpe(e); };
  auto flashWith = [&e](int range) {
    e.stop();
    e.bootFlash.clear();
    e.start(128);
    nrpn(e, 19, range);
    return e.currentFlash();
  };
  // wanted's split a sequencer, which a project put back mustn't stop as the conversion starts
  e.stop();
  e.bootFlash.clear();
  e.start(128);
  nrpn(e, 19, 24);
  nrpn(e, 35, 4);
  auto wanted = e.currentFlash();
  auto other = flashWith(5);
  CHECK(e.firmware().bendRange() == 5);
  // a project of its own in the third slot, which the conversion keeps as the Updater does
  int drum = e.firmware().drumNote(0, 0) == 61 ? 62 : 61;
  e.onFirmware([drum](firmware::Instance& i) {
    i.setDrumNote(0, 0, drum);
    i.saveSequencerProject(3);
  });
  CHECK(waitFor([&e, drum] { return e.firmware().drumNote(0, 0) == drum; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  auto third = e.firmware().storedProject(3);
  other = e.currentFlash();
  size_t size = e.firmware().settingsSize(), offset = e.firmware().settingsOffset();
  size_t moved = offset + sizeof(unsigned long) + 2 * size;
  CHECK(moved + sizeof(unsigned long) + 2 * size <= other.size());
  // wanted's settings, in the first of two copies at another place, in a flash that holds others
  // where this firmware keeps them
  auto from = wanted.begin() + (long) (offset + sizeof(unsigned long) + (wanted[offset] == 0 ? 0 : size));
  other[moved] = 0;
  std::copy(from, from + (long) size, other.begin() + (long) (moved + sizeof(unsigned long)));
  e.stop();
  e.setBootFlash(other, size, moved);
  // set while the engine's thread is stopped, which calls it, and taken away again only then
  auto stops = std::make_shared<std::atomic<int>>(0);
  e.onMidiOut = [stops](const juce::MidiMessage& m) { if (m.getRawDataSize() == 1 && m.getRawData()[0] == 0xFC) ++*stops; };
  e.start(128);
  // with nothing a fresh flash is given after
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  CHECK(e.firmware().bendRange() == 24);
  CHECK(e.firmware().nrpn(35) == 4);
  CHECK(e.firmware().storedProject(3) == third);
  CHECK(stops->load() <= 1);
  CHECK(e.currentFlash().size() == firmware::flashSize());
  // kept since in this firmware's layout
  nrpn(e, 19, 12);
  e.stop();
  e.start(128);
  CHECK(e.firmware().bendRange() == 12);
  // a size no layout of the firmware's has
  e.stop();
  e.setBootFlash(other, size + 1, moved);
  e.start(128);
  CHECK(e.firmware().bendRange() == 48);
  // its projects put back all the same, and kept in the flash the host saves
  CHECK(e.firmware().storedProject(3) == third);
  CHECK(!e.currentFlash().empty());
  e.onFreshFlash = nullptr;
  e.stop();
  e.onMidiOut = nullptr;
  e.bootFlash.clear();
  e.virtualPorts = true;
  e.flashInFile = true;
  e.start(128);
}

// a flash file saved by the firmware before its settings went to version 18 (1453647^, the left
// split's bend range set to 24) boots with them converted as after an update and its projects put
// back by number, then as it is; with the marker on its first copy too, and when a build of this
// layout from before the conversion had booted that copy as it was and stored a second one after
// it; one whose version no firmware wrote, or a zeroed one, boots at the defaults, the file kept
// beside them, every time, and only valid projects put back
void a_flash_file_of_another_version_gives_its_settings_converted() {
  auto& e = engine();
  juce::MemoryBlock block;
  {
    juce::FileInputStream file(juce::File(TESTS_FOLDER).getChildFile("flash-128-v17.bin.gz"));
    juce::GZIPDecompressorInputStream unzipped(&file, false, juce::GZIPDecompressorInputStream::gzipFormat);
    unzipped.readIntoMemoryBlock(block);
  }
  std::vector<uint8_t> older((const uint8_t*) block.getData(), (const uint8_t*) block.getData() + block.getSize());
  CHECK(older.size() == firmware::flashSize());
  if (older.size() != firmware::flashSize()) return;
  size_t projects = 4, settings = e.firmware().settingsOffset(), first = settings + sizeof(unsigned long);
  juce::File file = e.flashFolder.getChildFile("flash-128.bin");
  auto keptCopies = [&file] { return file.getParentDirectory().findChildFiles(juce::File::findFiles, false, "flash-128.bin*.unreadable"); };
  auto bootFrom = [&e, &file, &keptCopies](const std::vector<uint8_t>& image) {
    e.stop();
    for (auto& kept : keptCopies()) kept.deleteFile();
    file.getParentDirectory().createDirectory();
    file.replaceWithData(image.data(), image.size());
    e.start(128);
  };
  bootFrom(older);
  CHECK(e.firmware().settingsVersion() == 18);
  CHECK(e.firmware().bendRangeOf(0) == 24);
  CHECK(keptCopies().isEmpty());
  // a project of its own in the third slot, its projects moved into the older file
  int drum = e.firmware().drumNote(0, 0) == 61 ? 62 : 61;
  e.onFirmware([drum](firmware::Instance& i) {
    i.setDrumNote(0, 0, drum);
    i.saveSequencerProject(3);
  });
  CHECK(waitFor([&e, drum] { return e.firmware().drumNote(0, 0) == drum; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  auto third = e.firmware().storedProject(3);
  auto donor = e.currentFlash();
  std::vector<uint8_t> withProject = older;
  std::copy(donor.begin() + (long) projects, donor.begin() + (long) settings, withProject.begin() + (long) projects);
  bootFrom(withProject);
  CHECK(e.firmware().bendRangeOf(0) == 24);
  CHECK(e.firmware().storedProject(3) == third);
  // saved in this firmware's layout, which boots as it is
  e.stop();
  juce::MemoryBlock saved;
  file.loadFileAsData(saved);
  CHECK(e.firmware().storedSettings(std::vector<uint8_t>((const uint8_t*) saved.getData(), (const uint8_t*) saved.getData() + saved.getSize())).empty());
  e.start(128);
  CHECK(e.firmware().bendRangeOf(0) == 24);
  // the version 17 copy first, the marker on it
  auto copy17 = e.firmware().storedSettings(withProject);
  CHECK(!copy17.empty() && copy17[0] == 17);
  std::vector<uint8_t> markedFirst = withProject;
  std::copy(copy17.begin(), copy17.end(), markedFirst.begin() + (long) first);
  markedFirst[settings] = 0;
  bootFrom(markedFirst);
  CHECK(e.firmware().bendRangeOf(0) == 24);
  // then a version 18 build's copy after it, its first bytes read as they were and still marked 17,
  // at the size version 18's settings have whatever this firmware's are
  const size_t size18 = 12368;
  std::vector<uint8_t> storedOver = markedFirst;
  std::copy(markedFirst.begin() + (long) first, markedFirst.begin() + (long) (first + size18), storedOver.begin() + (long) (first + size18));
  storedOver[settings] = 1;
  bootFrom(storedOver);
  CHECK(e.firmware().bendRangeOf(0) == 24);
  CHECK(keptCopies().isEmpty());
  // the first copy of the settings, the one the marker picks, of a version no firmware wrote
  std::vector<uint8_t> unknown = withProject;
  unknown[settings] = 0;
  unknown[first] = 178;
  bootFrom(unknown);
  CHECK(e.firmware().settingsVersion() == 18);
  CHECK(e.firmware().bendRangeOf(0) == 2);
  CHECK(e.firmware().storedProject(3) == third);
  auto kept = keptCopies();
  juce::MemoryBlock left;
  if (kept.size() == 1) kept[0].loadFileAsData(left);
  CHECK(kept.size() == 1 && left.getSize() == unknown.size() && std::memcmp(left.getData(), unknown.data(), unknown.size()) == 0);
  // the next unreadable one kept beside it, not over it
  e.stop();
  file.replaceWithData(unknown.data(), unknown.size());
  e.start(128);
  CHECK(keptCopies().size() == 2);
  // saved with what the first start sends, so that a start from that file alone plays it
  e.stop();
  file.replaceWithData(unknown.data(), unknown.size());
  e.onFreshFlash = [&e] { configureMpe(e); };
  // as the app saves, with the settings as they play
  e.saveLive = true;
  e.start(128);
  juce::MemoryBlock justSaved;
  file.loadFileAsData(justSaved);
  e.stop();
  e.saveLive = false;
  e.onFreshFlash = nullptr;
  file.replaceWithData(justSaved.getData(), justSaved.getSize());
  e.start(128);
  CHECK(e.firmware().bendRangeOf(0) == 48);
  for (auto& copy : keptCopies()) copy.deleteFile();
  // every byte zero: no settings to read, and projects that would play at no tempo left out
  std::vector<uint8_t> zeroed(older.size(), 0);
  bootFrom(zeroed);
  CHECK(e.firmware().settingsVersion() == 18);
  bool valid = true;
  for (int slot = 0; slot < 16; ++slot) valid = valid && e.firmware().sequencerProjectValid(e.firmware().storedProject(slot));
  CHECK(valid);
  // replaced at once with the defaults, so that the next start keeps no other copy
  e.stop();
  e.start(128);
  CHECK(keptCopies().size() == 1);
  // erased, every byte 255, and erased but for a projects marker, whose indexes point past the flash
  std::vector<uint8_t> erased(older.size(), 255);
  bootFrom(erased);
  CHECK(e.firmware().settingsVersion() == 18);
  erased[projects] = 0;
  bootFrom(erased);
  CHECK(e.firmware().settingsVersion() == 18);
  e.stop();
  for (auto& copy : keptCopies()) copy.deleteFile();
  file.deleteFile();
  e.start(128);
}

// the flash taken on one thread while the engine starts or stops on another
void a_flash_kept_in_memory_is_whole_and_prompt_while_the_engine_starts_and_stops() {
  auto& e = engine();
  e.stop();
  e.virtualPorts = false;
  e.flashInFile = false;
  e.bootFlash.clear();
  e.start(128);
  nrpn(e, 19, 24);
  CHECK(waitFor([&e] { return !e.currentFlash().empty(); }));
  std::atomic<bool> done { false };
  std::thread loads([&] {
    for (int i = 0; i < 15; ++i) {
      e.stop();
      e.start(128);
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    done = true;
  });
  double slowest = 0;
  int torn = 0;
  while (!done) {
    auto asked = juce::Time::getMillisecondCounterHiRes();
    auto flash = e.currentFlash();
    slowest = juce::jmax(slowest, juce::Time::getMillisecondCounterHiRes() - asked);
    torn += flash.size() == firmware::flashSize() ? 0 : 1;
  }
  loads.join();
  CHECK(torn == 0);
  CHECK(slowest < 500);
  e.stop();
  e.bootFlash.clear();
  e.virtualPorts = true;
  e.flashInFile = true;
  testFlash().deleteRecursively();
  e.start(128);
}

// ticks at a tempo, in real time, after a start or without one
void clockAt(Engine& e, double bpm, int ticks, bool start) {
  const uint8_t go[] = { 0xfa }, tick[] = { 0xf8 };
  if (start) e.sendMidi(go, 1);
  auto next = std::chrono::steady_clock::now();
  for (int i = 0; i < ticks; ++i) {
    e.sendMidi(tick, 1);
    next += std::chrono::microseconds((long long) (60.0e6 / bpm / 24));
    std::this_thread::sleep_until(next);
  }
}

void a_copy_booted_again_forgets_the_clock_it_followed() {
  auto& e = engine();
  e.stop();
  testFlash().deleteRecursively();
  e.start(128);
  // until the firmware follows it away from the 120 it boots with: a busy machine's late ticks can
  // keep its average from settling on 100, and what's checked is what a boot forgets
  clockAt(e, 100, 48, true);
  for (int beat = 0; beat < 10 && std::abs(e.firmware().tempo() - 120) < 10; ++beat) clockAt(e, 100, 24, false);
  CHECK(std::abs(e.firmware().tempo() - 120) >= 10);
  e.stop();
  e.start(128);
  CHECK(e.firmware().tempo() == 120);
  // ticks without a start are no clock to follow
  clockAt(e, 90, 36, false);
  CHECK(e.firmware().tempo() == 120);
  // nor a parameter chosen before, an NRPN's or an RPN's, which a data entry alone would change
  for (bool registered : { false, true }) {
    const uint8_t choose[] = { 0xb0, (uint8_t) (registered ? 101 : 99), 0, 0xb0, (uint8_t) (registered ? 100 : 98), (uint8_t) (registered ? 0 : 19) };
    e.sendMidi(choose, sizeof(choose));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    e.stop();
    e.start(128);
    int range = e.firmware().bendRange();
    int other = range == 24 ? 12 : 24;
    const uint8_t value[] = { 0xb0, 6, (uint8_t) (registered ? other : 0), 0xb0, 38, (uint8_t) (registered ? 0 : other) };
    e.sendMidi(value, sizeof(value));
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(e.firmware().bendRange() == range);
  }
}

// as storing the settings would, which the firmware doesn't while its clock runs
void a_flash_kept_in_memory_keeps_the_tempo_it_plays_at() {
  auto& e = engine();
  // the settings as they play, stored or not, for the start from the file at the end, so that the
  // tests after this one find them as the ones before left them
  e.saveLive = true;
  e.stop();
  e.saveLive = false;
  e.virtualPorts = false;
  e.flashInFile = false;
  e.bootFlash.clear();
  e.start(128);
  clockAt(e, 100, 48, true);
  for (int beat = 0; beat < 10 && std::abs(e.firmware().tempo() - 120) < 10; ++beat) clockAt(e, 100, 24, false);
  const uint8_t halt[] = { 0xfc };
  e.sendMidi(halt, 1);
  // the engine takes its MIDI in on its own pace, so the ticks still on their way and the stop can
  // move the tempo after this: it's read once it holds still
  int tempo = e.firmware().tempo();
  for (int wait = 0; wait < 40; ++wait) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    int now = e.firmware().tempo();
    if (now == tempo && wait >= 2) break;
    tempo = now;
  }
  CHECK(std::abs(tempo - 120) >= 10);
  e.stop();
  e.start(128);
  CHECK(e.firmware().tempo() == tempo);
  e.stop();
  e.bootFlash.clear();
  e.virtualPorts = true;
  e.flashInFile = true;
  e.start(128);
}

// ---------------------------------------------------------------------------------------------
// the instrument's pace

void a_scan_takes_as_long_as_on_the_instrument() {
  // measured on a LinnStrument 200: 5459 us idle, 6.10, 6.61, 7.22 and 7.70 ms with 1 to 4 touches
  CHECK_NEAR(Engine::scanMicros(201, 0), 5459, 10);
  const double measured[] = { 6100, 6610, 7220, 7700 };
  for (int touches = 1; touches <= 4; ++touches) CHECK_NEAR(Engine::scanMicros(201, touches), measured[touches - 1], 120);
}

// a busy machine only ever slows the engine down, never speeds it up, so the fastest of a few
// half seconds is its pace
double scansPerSecond(Engine& e, double expected) {
  double fastest = 0;
  for (int window = 0; window < 3 && std::abs(fastest - expected) > expected * 0.1; ++window) {
    int before = e.scanCount();
    auto start = juce::Time::getMillisecondCounterHiRes();
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    fastest = std::max(fastest, (e.scanCount() - before) * 1000.0 / (juce::Time::getMillisecondCounterHiRes() - start));
  }
  return fastest;
}

void the_engine_scans_at_the_instruments_rate() {
  auto& e = engine();
  double idle = 1e6 / Engine::scanMicros(129, 0);
  CHECK_NEAR(scansPerSecond(e, idle), idle, idle * 0.1);
  e.press(5, 3, 0.5f, 0.5f);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  double touched = 1e6 / Engine::scanMicros(129, 1);
  CHECK_NEAR(scansPerSecond(e, touched), touched, touched * 0.1);
  e.release(5, 3);
  drained(e);
}

// ---------------------------------------------------------------------------------------------
// the surface: the whole instrument, drawn to fit

struct Whole {
  Surface surface { engine() };
  Whole() { surface.setBounds(0, 0, 1000, 400); }
};

void a_touch_lands_on_the_pad_under_it() {
  Whole l;
  for (int col = 1; col < engine().columnCount(); ++col) {
    for (int row = 0; row < 8; ++row) {
      auto c = l.surface.cellAt(l.surface.padBounds(col, row).getCentre());
      CHECK(c.col == col && c.row == row);
    }
  }
  for (int row = 0; row < 8; ++row) {
    auto c = l.surface.cellAt(l.surface.padBounds(0, row).getCentre());
    CHECK(c.col == 0 && c.row == row);
  }
}

// what a window onto the pads draws in front of them, labels over a pad, under a finger on it
struct Fronted : Surface {
  using Surface::Surface;
  void paintInFront(juce::Graphics& g) override {
    g.setColour(juce::Colours::white);
    g.fillRect(padBounds(5, 3));
  }
};

void a_fingertip_shows_over_what_is_drawn_in_front_of_the_pads() {
  Fronted surface { engine() };
  surface.setBounds(0, 0, 1000, 400);
  auto centre = surface.padBounds(5, 3).getCentre().toInt();
  engine().press(5, 3, 0.5f, 0.5f, 900);
  CHECK(waitFor([] { Engine::TouchView t; return engine().touchAt(5, 3, t); }));
  auto shot = surface.createComponentSnapshot(surface.getLocalBounds());
  CHECK(shot.getPixelAt(centre.x, centre.y).getPerceivedBrightness() < 0.5f);
  engine().release(5, 3);
  CHECK(waitFor([] { Engine::TouchView t; return !engine().touchAt(5, 3, t); }));
}

// the front panel's printed headings: on each model every settings column under one heading above
// and below, and on a 200 the sequencer's columns under one more and its slider rows under one
// right of them; each in the panel's room and over neither a pad nor a switch, the nameplate moved
// aside for the one on the right, and printed only while they're shown
void the_headings_print_over_the_settings_columns() {
  using P = Surface::Place;
  int was = engine().firmware().columns() == 17 ? 128 : 200;
  for (int model : { 200, 128 }) {
    engine().start(model);
    Whole l;
    auto printed = l.surface.headingsPrinted();
    for (auto place : { P::above, P::below, P::right }) {
      std::vector<int> under(26, 0);
      for (auto& h : printed)
        if (h.place == place)
          for (int i = h.from; i <= h.to; ++i) ++under[(size_t) i];
      for (int i = 0; i < 26; ++i) {
        bool settings = (place == P::above || place == P::below) && i >= 1 && i <= 16;
        bool sequencer = model == 200 && ((place == P::above && i >= 20 && i <= 25) || (place == P::right && i <= 3));
        CHECK(under[(size_t) i] == (settings || sequencer ? 1 : 0));
      }
    }
    auto plain = l.surface.brandArea();
    l.surface.setHeadingsShown(true);
    auto brand = l.surface.brandArea();
    CHECK(juce::exactlyEqual(brand.getRight(), plain.getRight()) && (model == 200 ? brand.getX() > plain.getX() : brand == plain));
    auto plate = l.surface.nameplateArea();
    CHECK(brand.contains(plate) && std::abs(plate.getCentreX() - brand.getCentreX()) < 0.01f);
    std::vector<juce::Rectangle<float>> areas;
    for (auto& h : printed) {
      auto area = l.surface.headingArea(h);
      CHECK(area.getWidth() >= 9 && area.getHeight() >= 9 && l.surface.getLocalBounds().toFloat().contains(area) && !area.intersects(brand));
      CHECK(!area.intersects(l.surface.nameplateArea()));
      for (int col = 0; col < engine().firmware().columns(); ++col)
        for (int row = 0; row < 8; ++row) CHECK(!area.intersects(l.surface.padBounds(col, row)));
      if (h.place == P::above || h.place == P::below) {
        auto first = l.surface.padBounds(h.from, 0), end = l.surface.padBounds(h.to, 0);
        CHECK(area.getX() <= first.getX() && area.getRight() >= end.getRight());
        CHECK(h.place == P::above ? area.getBottom() < l.surface.padBounds(h.from, 7).getY() : area.getY() > first.getBottom());
      }
      else {
        auto high = l.surface.padBounds(1, h.to), low = l.surface.padBounds(1, h.from);
        CHECK(area.getY() <= high.getY() + 0.01f && area.getBottom() >= low.getBottom() - 0.01f);
      }
      for (auto& other : areas) CHECK(!area.reduced(0.5f).intersects(other));
      areas.push_back(area);
    }
    l.surface.setHeadingsShown(false);
    CHECK(l.surface.brandArea() == plain);
    auto lit = [&](juce::Rectangle<float> where) {
      auto image = l.surface.createComponentSnapshot(where.toNearestInt(), true, 1.0f);
      int bright = 0;
      for (int y = 0; y < image.getHeight(); ++y)
        for (int x = 0; x < image.getWidth(); ++x) bright += image.getPixelAt(x, y).getBrightness() > 0.6f ? 1 : 0;
      return bright;
    };
    CHECK(!l.surface.headingsShown());
    for (auto& h : printed) CHECK(lit(l.surface.headingArea(h)) == 0);
    l.surface.setHeadingsShown(true);
    CHECK(l.surface.headingsShown());
    for (auto& h : printed) CHECK(lit(l.surface.headingArea(h)) > 8);
  }
  engine().start(was);
}

// the window's model and headings kept between launches, unless the launch says otherwise, and
// never read or written by a run driven by a script or taking a screenshot
void the_window_keeps_its_model_and_headings_between_launches() {
  auto file = juce::File::createTempFile("choices.xml");
  auto launch = [&file](const juce::String& line) { return Choices(juce::StringArray::fromTokens(line, true), file); };
  {
    auto first = launch("");
    CHECK(first.keeps() && first.model() == 200 && !first.headings());
    juce::ComboBox box;
    box.addItem("200", 200);
    box.addItem("128", 128);
    box.setSelectedId(200, juce::dontSendNotification);
    juce::TextButton button;
    button.setClickingTogglesState(true);
    first.follow(box, button);
    box.setSelectedId(128, juce::sendNotificationSync);
    CHECK(launch("").model() == 128 && !launch("").headings());
    button.setToggleState(true, juce::sendNotificationSync);
    CHECK(launch("").headings());
  }
  auto second = launch("");
  CHECK(second.model() == 128 && second.headings());
  CHECK(launch("--model 200").model() == 200 && launch("--model 200").headings());
  for (auto line : { "--script -", "--screenshot shot.png" }) {
    auto scripted = launch(line);
    CHECK(!scripted.keeps() && scripted.model() == 200 && !scripted.headings());
    juce::ComboBox box;
    box.addItem("200", 200);
    box.addItem("128", 128);
    box.setSelectedId(128, juce::dontSendNotification);
    juce::TextButton button;
    button.setClickingTogglesState(true);
    button.setToggleState(true, juce::dontSendNotification);
    scripted.follow(box, button);
    box.setSelectedId(200, juce::sendNotificationSync);
    button.setToggleState(false, juce::sendNotificationSync);
  }
  CHECK(launch("").model() == 128 && launch("").headings());
  CHECK(launch("--script - --model 128 --headings").model() == 128 && launch("--script - --headings").headings());
  {
    auto third = launch("");
    juce::ComboBox box;
    box.addItem("200", 200);
    box.addItem("128", 128);
    box.setSelectedId(128, juce::dontSendNotification);
    juce::TextButton button;
    button.setClickingTogglesState(true);
    button.setToggleState(true, juce::dontSendNotification);
    third.follow(box, button);
    box.setSelectedId(200, juce::sendNotificationSync);
    button.setToggleState(false, juce::sendNotificationSync);
  }
  CHECK(launch("").model() == 200 && !launch("").headings());
  file.deleteFile();
}

// an idle surface left as it is between timer ticks, repainted once a light or a touch changes
void an_idle_surface_isnt_repainted() {
  Whole l;
  l.surface.repaintIfChanged();
  CHECK(l.surface.repaintIfChanged().isEmpty());
  engine().press(5, 3, 0.5f, 0.5f);
  CHECK(waitFor([&l] { return !l.surface.repaintIfChanged().isEmpty(); }));
  // a held finger moving, its light as it was, once its pressure has settled
  CHECK(waitFor([&l] { return l.surface.repaintIfChanged().isEmpty(); }));
  engine().move(5, 3, 0.8f, 0.5f);
  CHECK(waitFor([&l] { return !l.surface.repaintIfChanged().isEmpty(); }));
  engine().release(5, 3);
  CHECK(waitFor([&l] { return !l.surface.repaintIfChanged().isEmpty(); }));
  CHECK(waitFor([&l] { return l.surface.repaintIfChanged().isEmpty(); }));
  // a light sent over MIDI
  const uint8_t light[] = { 0xb0, 20, 5, 0xb0, 21, 2, 0xb0, 22, 1 };
  engine().sendMidi(light, sizeof(light));
  CHECK(waitFor([] { return engine().firmware().led(5, 2).color == 1; }));
  CHECK(!l.surface.repaintIfChanged().isEmpty());
  // the same red a little brighter, with NRPN 288
  const uint8_t dim[] = { 0xb0, 99, 2, 0xb0, 98, 32, 0xb0, 6, 6, 0xb0, 38, 0 };
  engine().sendMidi(dim, sizeof(dim));
  CHECK(waitFor([] { return engine().firmware().led(5, 2).rgb == 0x300; }));
  l.surface.repaintIfChanged();
  CHECK(waitFor([&l] { return l.surface.repaintIfChanged().isEmpty(); }));
  const uint8_t brighter[] = { 0xb0, 6, 8, 0xb0, 38, 0 };
  engine().sendMidi(brighter, sizeof(brighter));
  CHECK(waitFor([] { return engine().firmware().led(5, 2).rgb == 0x400; }));
  CHECK(!l.surface.repaintIfChanged().isEmpty());
  const uint8_t off[] = { 0xb0, 20, 5, 0xb0, 21, 2, 0xb0, 22, 0 };
  engine().sendMidi(off, sizeof(off));
  CHECK(waitFor([] { return engine().firmware().led(5, 2).color == 0; }));
}

// a light that changes repaints its column of pads and a switch's light or label its switch, not
// the whole surface; anything else, such as the screen, everything
void a_changed_light_repaints_only_its_column() {
  Whole l;
  auto before = l.surface.shownState();
  int columns = engine().columnCount();
  size_t first = before.size() - 2 * 8 * (size_t) columns - 8;
  auto at = [&](int col, int row) { return first + 2 * (size_t) (col * 8 + row); };
  auto covers = [](const juce::RectangleList<int>& area, juce::Rectangle<float> pad) { return area.containsRectangle(pad.getSmallestIntegerContainer()); };
  // no further than the gap to the pads beside it
  auto touches = [](const juce::RectangleList<int>& area, juce::Rectangle<float> pad) { return area.intersectsRectangle(pad.reduced(1).getSmallestIntegerContainer()); };
  auto now = before;
  now[at(5, 2)] ^= 1;
  auto area = l.surface.changedArea(before, now);
  for (int row = 0; row < 8; ++row) CHECK(covers(area, l.surface.padBounds(5, row)));
  CHECK(!touches(area, l.surface.padBounds(4, 2)) && !touches(area, l.surface.padBounds(6, 2)) && !touches(area, l.surface.padBounds(0, 2)));
  // a touch too, with the pads its fingertip reaches into whole, never cut, however small or large the
  // pads are, where it is now and where it was
  for (int width : { 400, 1000, 1777, 3000 }) {
    l.surface.setBounds(0, 0, width, width * 2 / 5);
    float reach = l.surface.padBounds(7, 4).getWidth() * 0.27f;
    for (uint32_t x : { 0u, 512u, 1023u }) {
      auto touched = before;
      touched[at(7, 4) + 1] = 0x80000000u | 1023u << 20 | 512u << 10 | x;
      for (bool lifted : { false, true }) {
        area = lifted ? l.surface.changedArea(touched, before) : l.surface.changedArea(before, touched);
        auto pad = l.surface.padBounds(7, 4);
        CHECK(covers(area, pad.withSizeKeepingCentre(2 * reach, 2 * reach).withCentre({ pad.getX() + pad.getWidth() * (float) x / 1023, pad.getCentreY() }).reduced(1)));
        for (int col = 5; col <= 9; ++col)
          for (int row = 0; row < 8; ++row) {
            bool shown = col == 7 || (col == 6 && x == 0) || (col == 8 && x == 1023);
            CHECK(shown ? covers(area, l.surface.padBounds(col, row)) : !touches(area, l.surface.padBounds(col, row)));
          }
      }
    }
  }
  l.surface.setBounds(0, 0, 1000, 400);
  // a switch's light, and its label, whose print may reach into the first column of pads
  auto wholeOrNot = [&](int col) {
    int whole = 0, reached = 0;
    for (int row = 0; row < 8; ++row) {
      whole += covers(area, l.surface.padBounds(col, row));
      reached += touches(area, l.surface.padBounds(col, row));
    }
    return whole == reached && (col > 0 ? whole == 0 || whole == 8 : whole < 3);
  };
  now = before;
  now[at(0, 3)] ^= 1;
  area = l.surface.changedArea(before, now);
  CHECK(covers(area, l.surface.padBounds(0, 3)) && !touches(area, l.surface.padBounds(0, 1)) && wholeOrNot(0) && wholeOrNot(1) && !touches(area, l.surface.padBounds(2, 3)));
  now = before;
  now[now.size() - 8 + 6] ^= 1;
  area = l.surface.changedArea(before, now);
  CHECK(covers(area, l.surface.padBounds(0, 6)) && !touches(area, l.surface.padBounds(0, 4)) && wholeOrNot(0) && wholeOrNot(1) && !touches(area, l.surface.padBounds(2, 6)));
  // the screen, the whole surface
  now = before;
  now[1] ^= 1;
  CHECK(l.surface.changedArea(before, now).containsRectangle(l.surface.getLocalBounds()));
  // nothing for a column whose pads all lie under what covers them, which repaints itself
  l.surface.hidden = [](int col, int) { return col == 9; };
  now = before;
  now[at(9, 2)] ^= 1;
  CHECK(l.surface.changedArea(before, now).isEmpty());
  l.surface.hidden = nullptr;
  // and a light sent over MIDI, as a timer tick finds it, the surface's own held off meanwhile
  {
    const juce::MessageManagerLock held;
    l.surface.repaintIfChanged();
    const uint8_t light[] = { 0xb0, 20, 9, 0xb0, 21, 1, 0xb0, 22, 5 };
    engine().sendMidi(light, sizeof(light));
    CHECK(waitFor([] { return engine().firmware().led(9, 1).color == 5; }));
    area = l.surface.repaintIfChanged();
  }
  CHECK(covers(area, l.surface.padBounds(9, 1)) && !touches(area, l.surface.padBounds(10, 1)) && !touches(area, l.surface.padBounds(8, 1)));
  const uint8_t off[] = { 0xb0, 20, 9, 0xb0, 21, 1, 0xb0, 22, 0 };
  engine().sendMidi(off, sizeof(off));
  CHECK(waitFor([] { return engine().firmware().led(9, 1).color != 5; }));
}

// a column's repaint reaches into the pads beside it, whose lights and touches it leaves as they were
// until they're repainted too, or a pad would show a strip of its new light
void a_repaint_never_cuts_a_pad() {
  Whole l;
  const juce::MessageManagerLock held;
  auto pad = l.surface.padBounds(9, 1).toNearestInt();
  auto strip = pad.withWidth(pad.getWidth() / 4);
  auto middle = [&l](juce::Rectangle<int> area) {
    return l.surface.createComponentSnapshot(area, true, 1.0f).getPixelAt(area.getWidth() - 2, area.getHeight() / 2);
  };
  auto settle = [&l] { return waitFor([&l] { return l.surface.repaintIfChanged().isEmpty(); }); };
  CHECK(settle());
  auto unlit = middle(strip);
  const uint8_t light[] = { 0xb0, 20, 9, 0xb0, 21, 1, 0xb0, 22, 5 };
  engine().sendMidi(light, sizeof(light));
  CHECK(waitFor([] { return engine().firmware().led(9, 1).color == 5; }));
  CHECK(middle(strip) == unlit);
  // all of the surface at once cuts nothing, and shows what's lit now
  auto all = l.surface.createComponentSnapshot(l.surface.getLocalBounds(), true, 1.0f);
  auto lit = all.getPixelAt(strip.getRight() - 2, strip.getCentreY());
  CHECK(colourDistance(lit, unlit) > 20);
  l.surface.repaintIfChanged();
  CHECK(colourDistance(middle(strip), lit) < 3);
  // a finger that comes down on it
  CHECK(settle());
  auto untouched = middle(strip);
  engine().press(9, 1, 0.2f, 0.5f);
  CHECK(waitFor([] { return engine().isTouched(9, 1); }));
  CHECK(middle(strip) == untouched);
  l.surface.repaintIfChanged();
  CHECK(colourDistance(middle(strip), untouched) > 20);
  engine().release(9, 1);
  CHECK(waitFor([] { return !engine().isTouched(9, 1); }));
  const uint8_t off[] = { 0xb0, 20, 9, 0xb0, 21, 1, 0xb0, 22, 0 };
  engine().sendMidi(off, sizeof(off));
  CHECK(waitFor([] { return engine().firmware().led(9, 1).color != 5; }));
  // a CC fader that moves, and its colour
  l.surface.setDarkMaterial(true);
  auto& f = engine().firmware();
  auto fader = [&f](int value) {
    const uint8_t cc[] = { 0xb0, 2, (uint8_t) value };
    engine().sendMidi(cc, sizeof(cc));
    return waitFor([&f, value] { return f.ccFaders(0).values[1] == value; });
  };
  nrpn(engine(), 35, 2);
  CHECK(waitFor([&f] { return f.ccFaders(0).shown; }) && fader(0) && settle());
  auto low = middle(strip);
  CHECK(fader(127) && middle(strip) == low);
  l.surface.repaintIfChanged();
  auto high = middle(strip);
  CHECK(colourDistance(high, low) > 20);
  int colour = f.nrpn(30), other = colour == 1 ? 5 : 1;
  nrpn(engine(), 30, other);
  CHECK(waitFor([&f, other] { return f.mainColor(0) == other; }) && middle(strip) == high);
  l.surface.repaintIfChanged();
  CHECK(colourDistance(middle(strip), high) > 20);
  nrpn(engine(), 30, colour);
  nrpn(engine(), 35, 0);
  CHECK(waitFor([&f, colour] { return !f.ccFaders(0).shown && f.nrpn(30) == colour; }));
}

juce::MouseEvent mouseAt(Surface& surface, juce::Point<float> at) {
  auto mouse = juce::Desktop::getInstance().getMainMouseSource();
  return juce::MouseEvent(mouse, at, {}, juce::MouseInputSource::defaultPressure, 0, 0, 0, 0, &surface, &surface,
                          juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
}

// a pen presses as hard as it's pressed, full at half its range, each move with its own pressure, beside the mouse at the
// pressure set though JUCE numbers both 0, as it does the first finger, and the mouse's or a
// trackpad's click pressure is no pen's; a cell the pen leaves down, held by another or latched, and
// the keyboard's press after the pen, at the pressure set
void a_pens_pressure_presses_its_touch() {
  juce::Component window;
  window.setBounds(0, 0, 1000, 400);
  Whole l;
  l.surface.setBounds(window.getLocalBounds());
  window.addAndMakeVisible(l.surface);
  window.addToDesktop(0);
  window.setAlpha(0.0f);
  window.setVisible(true);
  // the pen's source, which JUCE makes for a window's first pen event
  window.getPeer()->handleMouseEvent(juce::MouseInputSource::InputSourceType::pen, { -10, -10 }, {}, 0, 0, juce::Time::currentTimeMillis());
  const juce::MouseInputSource* pen = nullptr;
  for (auto& source : juce::Desktop::getInstance().getMouseSources())
    if (source.isPen()) pen = &source;
  CHECK(pen != nullptr);
  if (pen == nullptr) return;
  auto mouse = juce::Desktop::getInstance().getMainMouseSource();
  auto& e = engine();
  e.setPressureLevel(0.2f);
  auto event = [&](const juce::MouseInputSource& source, int col, int row, float pressure, bool latch = false, float x = 0.5f) {
    auto pad = l.surface.padBounds(col, row);
    juce::Point<float> at { pad.getX() + pad.getWidth() * x, pad.getCentreY() };
    return juce::MouseEvent(source, at, latch ? juce::ModifierKeys(juce::ModifierKeys::shiftModifier) : juce::ModifierKeys(), pressure, 0, 0, 0, 0, &l.surface, &l.surface,
                            juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
  };
  Engine::TouchView v;
  auto near = [&](int col, int row, float level) { return e.touchAt(col, row, v) && std::abs(v.z - e.rawZForLevel(level)) <= 15; };
  // the mouse first, then the pen beside it, each moving, neither pressing the other's cell again
  l.surface.mouseDown(event(mouse, 3, 3, 0.7f));
  l.surface.mouseDown(event(*pen, 5, 3, 0.45f));
  CHECK(waitFor([&] { return near(5, 3, 0.9f) && near(3, 3, 0.2f); }));
  l.surface.mouseDrag(event(*pen, 5, 3, 0.2f));
  l.surface.mouseDrag(event(mouse, 3, 3, 0.7f));
  CHECK(waitFor([&] { return near(5, 3, 0.4f) && near(3, 3, 0.2f); }));
  // half the pen's range is full pressure, and more stays full
  l.surface.mouseDrag(event(*pen, 5, 3, 0.8f));
  CHECK(waitFor([&] { return near(5, 3, 1.0f); }));
  // the pen on the mouse's cell, then off it, leaves it at the pressure set
  l.surface.mouseUp(event(*pen, 5, 3, 0));
  l.surface.mouseDown(event(*pen, 3, 3, 0.4f));
  CHECK(waitFor([&] { return near(3, 3, 0.8f) && !e.isTouched(5, 3); }));
  // moved within the cell before it lifts, the cell staying where the pen left it
  l.surface.mouseDrag(event(*pen, 3, 3, 0.4f, false, 0.85f));
  l.surface.mouseUp(event(*pen, 3, 3, 0, false, 0.85f));
  CHECK(waitFor([&] { return near(3, 3, 0.2f) && v.xFraction > 0.75f; }));
  l.surface.mouseUp(event(mouse, 3, 3, 0));
  CHECK(waitFor([&] { return !e.isTouched(3, 3); }));
  // a cell the pen latches, at the pressure set once it lifts, then the keyboard's press after it
  l.surface.mouseDown(event(*pen, 9, 3, 0.4f, true));
  CHECK(waitFor([&] { return near(9, 3, 0.8f); }));
  l.surface.mouseUp(event(*pen, 9, 3, 0));
  CHECK(waitFor([&] { return near(9, 3, 0.2f); }));
  l.surface.mouseDown(event(*pen, 9, 3, 0.4f, true));
  l.surface.mouseUp(event(*pen, 9, 3, 0));
  CHECK(waitFor([&] { return !e.isTouched(9, 3); }));
  l.surface.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
  CHECK(waitFor([&] { return near(9, 3, 0.2f); }));
  l.surface.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey));
  CHECK(waitFor([&] { return !e.isTouched(9, 3); }));
  e.setPressureLevel(Engine::defaultPressureLevel);
  window.removeFromDesktop();
  drained(e);
}

// a finger's press is told to whoever listens, after the engine has it
void a_press_is_told_after_the_engine_has_it() {
  Whole l;
  int col = -1, row = -1;
  bool held = false;
  l.surface.onPress = [&](int c, int r) {
    col = c;
    row = r;
    held = engine().isTouched(c, r);
  };
  auto at = l.surface.padBounds(5, 3).getCentre();
  l.surface.mouseDown(mouseAt(l.surface, at));
  CHECK(col == 5 && row == 3 && held);
  l.surface.mouseUp(mouseAt(l.surface, at));
  drained(engine());
}

// counts the repaints of everything that a component asks for
struct WholeRepaints : juce::CachedComponentImage {
  explicit WholeRepaints(int& toCount) : count(toCount) {}
  void paint(juce::Graphics&) override {}
  bool invalidateAll() override { ++count; return true; }
  bool invalidate(const juce::Rectangle<int>&) override { return true; }
  void releaseResources() override {}
  int& count;
};

void the_focus_ring_shows_only_while_the_keyboard_moves_it() {
  juce::Component window;
  window.setBounds(0, 0, 1000, 400);
  Whole l;
  window.addAndMakeVisible(l.surface);
  window.addToDesktop(0);
  window.setAlpha(0.0f);
  window.setVisible(true);
  l.surface.grabKeyboardFocus();
  l.surface.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
  CHECK(l.surface.showsFocusRing());
  // pads closer together than the ring is wide: a repaint has each of them whole, or none of it
  l.surface.setBounds(0, 0, 600, 240);
  auto before = l.surface.shownState();
  size_t first = before.size() - 2 * 8 * (size_t) engine().columnCount() - 8;
  for (int changed : { 2, 3, 9 }) {
    auto now = before;
    now[first + 2 * (size_t) (changed * 8 + 4)] ^= 1;
    auto area = l.surface.changedArea(before, now);
    int whole = 0;
    for (int col = 1; col < engine().columnCount(); ++col) {
      auto pad = l.surface.padBounds(col, 4);
      bool all = area.containsRectangle(pad.getSmallestIntegerContainer());
      whole += all;
      CHECK(all || !area.intersectsRectangle(pad.toNearestInt()));
    }
    CHECK(whole == (changed == 2 ? 3 : 1));
  }
  l.surface.setBounds(0, 0, 1000, 400);
  // a click takes it away at once, wherever it was
  int repaints;
  l.surface.setCachedComponentImage(new WholeRepaints(repaints));
  repaints = 0;
  auto at = l.surface.padBounds(3, 0).getCentre();
  l.surface.mouseDown(mouseAt(l.surface, at));
  l.surface.mouseUp(mouseAt(l.surface, at));
  CHECK(!l.surface.showsFocusRing());
  CHECK(repaints == 1);
  l.surface.setCachedComponentImage(nullptr);
  window.removeFromDesktop();
}

// JUCE's own test framework: one suite per part of the app; filter, when set, keeps only the
// tests whose name contains it
juce::String filter;
// --shard K/N: every Nth test from the Kth, counted across the suites, so that N of these run side
// by side share the tests out
int shard = 0, shards = 1, counted = 0;

class Suite : public juce::UnitTest {
public:
  Suite(const juce::String& name, std::vector<Case> list) : juce::UnitTest(name, "Virtual LinnStrument"), cases(std::move(list)) {}
  int matching() const {
    int n = 0;
    for (size_t i = 0; i < cases.size(); ++i) n += wanted(i) ? 1 : 0;
    return n;
  }
  void runTest() override {
    current = this;
    for (size_t i = 0; i < cases.size(); ++i) {
      auto& c = cases[i];
      if (!wanted(i)) continue;
      beginTest(juce::String(c.name).replace("_", " "));
      c.run();
    }
  }

  // the first of its tests' places among all of them
  int first = 0;
  int size() const { return (int) cases.size(); }

private:
  bool wanted(size_t i) const { return juce::String(cases[i].name).contains(filter) && (first + (int) i) % shards == shard; }
  std::vector<Case> cases;
};

Suite fingers("Fingers", {
  { "fingers_play_their_own_cells", fingers_play_their_own_cells },
  { "a_slide_presses_the_next_cell_before_letting_go_of_the_last", a_slide_presses_the_next_cell_before_letting_go_of_the_last },
  { "a_cell_stays_down_while_another_finger_is_on_it", a_cell_stays_down_while_another_finger_is_on_it },
  { "sliding_off_a_shared_cell_leaves_it_down", sliding_off_a_shared_cell_leaves_it_down },
  { "moving_into_the_next_cell_of_a_row_slides", moving_into_the_next_cell_of_a_row_slides },
  { "a_move_that_cannot_slide_is_a_press_and_a_release", a_move_that_cannot_slide_is_a_press_and_a_release },
  { "moving_to_another_row_or_further_does_not_slide", moving_to_another_row_or_further_does_not_slide },
  { "a_cell_another_finger_holds_does_not_slide_away", a_cell_another_finger_holds_does_not_slide_away },
  { "a_latched_cell_stays_down_until_touched_again", a_latched_cell_stays_down_until_touched_again },
  { "the_keyboard_toggles_a_cell", the_keyboard_toggles_a_cell },
  { "the_keyboard_lets_go_only_of_a_cell_no_finger_holds", the_keyboard_lets_go_only_of_a_cell_no_finger_holds },
});

Suite slides("Slides through the firmware", {
  { "a_slide_keeps_the_pressure_steady", a_slide_keeps_the_pressure_steady },
  { "a_slide_into_the_next_cell_bends_the_same_note", a_slide_into_the_next_cell_bends_the_same_note },
  { "the_pitch_follows_the_finger_across_a_pad", the_pitch_follows_the_finger_across_a_pad },
  { "a_slide_glides_from_one_note_to_the_next", a_slide_glides_from_one_note_to_the_next },
  { "lifting_and_pressing_the_next_cell_starts_a_new_note", lifting_and_pressing_the_next_cell_starts_a_new_note },
  { "a_slide_into_a_cell_still_lifting_ends_its_note", a_slide_into_a_cell_still_lifting_ends_its_note },
  { "a_quick_double_tap_on_a_switch_opens_and_closes_its_screen", a_quick_double_tap_on_a_switch_opens_and_closes_its_screen },
  { "a_slide_stays_among_the_pads", a_slide_stays_among_the_pads },
});

Suite expression("Expression", {
  { "a_new_pressure_reaches_the_notes_already_held", a_new_pressure_reaches_the_notes_already_held },
  { "a_pressure_level_spans_the_firmwares_whole_pressure", a_pressure_level_spans_the_firmwares_whole_pressure },
});

Suite bridge("Firmware bridge", {
  { "the_bridge_reports_a_settings_screen", the_bridge_reports_a_settings_screen },
  { "the_bridge_reports_the_sequencer_and_its_settings", the_bridge_reports_the_sequencer_and_its_settings },
  { "the_bridge_reads_and_edits_the_sequencers_notes", the_bridge_reads_and_edits_the_sequencers_notes },
  { "the_bridge_sets_the_sequencers_patterns_and_settings", the_bridge_sets_the_sequencers_patterns_and_settings },
  { "the_bridge_loads_saves_and_stores_projects", the_bridge_loads_saves_and_stores_projects },
  { "the_bridge_taps_the_tempo_as_its_switch_does", the_bridge_taps_the_tempo_as_its_switch_does },
  { "the_bridge_reports_the_bend_range", the_bridge_reports_the_bend_range },
  { "a_note_sent_on_a_splits_note_channel_lights_its_pads", a_note_sent_on_a_splits_note_channel_lights_its_pads },
  { "every_unit_is_calibrated", every_unit_is_calibrated },
  { "the_nameplate_is_the_panels", the_nameplate_is_the_panels },
  { "painted_bold_text_is_mulish_bold", painted_bold_text_is_mulish_bold },
  { "the_engines_ports_are_listed_by_their_identifiers", the_engines_ports_are_listed_by_their_identifiers },
  { "the_bridge_reports_an_arpeggio_playing", the_bridge_reports_an_arpeggio_playing },
  { "a_pens_pressure_presses_its_touch", a_pens_pressure_presses_its_touch },
  { "the_bridge_reports_the_tempo", the_bridge_reports_the_tempo },
  { "the_bridge_releases_a_latch_switched_on", the_bridge_releases_a_latch_switched_on },
  { "the_bridge_reports_which_foot_switches_latch", the_bridge_reports_which_foot_switches_latch },
  { "lifted_sensor_limits_let_a_fourth_touch_into_a_column", lifted_sensor_limits_let_a_fourth_touch_into_a_column },
  { "a_reset_brings_back_the_first_settings_and_keeps_the_projects", a_reset_brings_back_the_first_settings_and_keeps_the_projects },
  { "a_reset_leaves_no_note_sounding", a_reset_leaves_no_note_sounding },
  { "letting_go_waits_for_a_strike_being_measured", letting_go_waits_for_a_strike_being_measured },
  { "letting_go_gives_up_on_a_held_pad", letting_go_gives_up_on_a_held_pad },
  { "a_reset_wakes_a_sleeping_firmware", a_reset_wakes_a_sleeping_firmware },
  { "a_scripts_sleep_waits_for_the_firmware", a_scripts_sleep_waits_for_the_firmware },
  { "a_sleep_animation_ends", a_sleep_animation_ends },
  { "a_reset_out_of_os_update_mode_lets_go_of_a_note", a_reset_out_of_os_update_mode_lets_go_of_a_note },
  { "a_scrolling_text_isnt_cut_short", a_scrolling_text_isnt_cut_short },
  { "a_boot_shows_the_first_lights", a_boot_shows_the_first_lights },
  { "a_reset_is_done_when_it_returns", a_reset_is_done_when_it_returns },
  { "a_boot_ends_the_midi_clock_a_switch_runs", a_boot_ends_the_midi_clock_a_switch_runs },
  { "midi_is_answered_at_once_with_the_times_asked_for", midi_is_answered_at_once_with_the_times_asked_for },
  { "ticks_answered_at_once_are_no_tempo", ticks_answered_at_once_are_no_tempo },
  { "answering_at_once_and_the_firmwares_own_loop_take_turns", answering_at_once_and_the_firmwares_own_loop_take_turns },
  { "nothing_is_answered_at_once_while_the_firmware_is_busy", nothing_is_answered_at_once_while_the_firmware_is_busy },
  { "lifted_midi_note_gaps_send_back_to_back_notes_together", lifted_midi_note_gaps_send_back_to_back_notes_together },
  { "a_strike_sets_the_velocity_whatever_the_pressure", a_strike_sets_the_velocity_whatever_the_pressure },
  { "the_softest_strike_is_felt_at_once", the_softest_strike_is_felt_at_once },
  { "every_cell_strikes_alike", every_cell_strikes_alike },
  { "letting_go_lowers_the_pressure_before_the_note_ends", letting_go_lowers_the_pressure_before_the_note_ends },
  { "a_soft_press_rises_slowly_and_a_hard_one_at_once", a_soft_press_rises_slowly_and_a_hard_one_at_once },
  { "the_bridge_reports_which_settings_screen_is_up", the_bridge_reports_which_settings_screen_is_up },
  { "a_switch_label_reads_on_every_light", a_switch_label_reads_on_every_light },
  { "a_mixed_light_is_drawn_as_bright_as_it_is", a_mixed_light_is_drawn_as_bright_as_it_is },
  { "the_colors_are_told_apart", the_colors_are_told_apart },
  { "a_dimmed_palette_color_keeps_its_color", a_dimmed_palette_color_keeps_its_color },
  { "lights_that_are_close_look_close", lights_that_are_close_look_close },
  { "a_dim_light_on_a_dark_pad_has_no_ring", a_dim_light_on_a_dark_pad_has_no_ring },
  { "each_copy_of_the_firmware_is_handed_to_one_engine_at_a_time", each_copy_of_the_firmware_is_handed_to_one_engine_at_a_time },
  { "two_engines_run_their_own_firmware_side_by_side", two_engines_run_their_own_firmware_side_by_side },
  { "a_fresh_flash_starts_with_the_settings_given_and_a_saved_one_without", a_fresh_flash_starts_with_the_settings_given_and_a_saved_one_without },
  { "the_ports_open_while_half_the_identifiers_are_taken", the_ports_open_while_half_the_identifiers_are_taken },
  { "an_engine_without_ports_opens_none_and_keeps_its_flash_out_of_files", an_engine_without_ports_opens_none_and_keeps_its_flash_out_of_files },
  { "the_bridge_reads_a_screens_values_and_the_small_font", the_bridge_reads_a_screens_values_and_the_small_font },
  { "the_bridge_reads_a_splits_cc_faders", the_bridge_reads_a_splits_cc_faders },
  { "the_bridge_reads_whether_scale_select_shows", the_bridge_reads_whether_scale_select_shows },
  { "the_bridge_reads_a_note_light_set", the_bridge_reads_a_note_light_set },
  { "the_bridge_reads_each_pads_note", the_bridge_reads_each_pads_note },
  { "the_bridge_reads_each_pads_light", the_bridge_reads_each_pads_light },
  { "the_bridge_lights_only_the_chosen_steps_notes_in_notes_view", the_bridge_lights_only_the_chosen_steps_notes_in_notes_view },
  { "the_bridge_times_a_hold_as_the_firmware_does", the_bridge_times_a_hold_as_the_firmware_does },
  { "the_engine_sets_the_bend_range_as_its_screen_does", the_engine_sets_the_bend_range_as_its_screen_does },
  { "the_bridge_reads_and_sets_the_panels_settings_as_nrpns_do", the_bridge_reads_and_sets_the_panels_settings_as_nrpns_do },
  { "the_bridge_assigns_the_switches_as_the_grid_does", the_bridge_assigns_the_switches_as_the_grid_does },
  { "the_bridge_reads_and_sets_the_drum_notes", the_bridge_reads_and_sets_the_drum_notes },
  { "the_bridge_edits_and_shows_the_audience_messages", the_bridge_edits_and_shows_the_audience_messages },
  { "a_copy_booted_again_forgets_the_clock_it_followed", a_copy_booted_again_forgets_the_clock_it_followed },
  { "a_flash_kept_in_memory_keeps_the_tempo_it_plays_at", a_flash_kept_in_memory_keeps_the_tempo_it_plays_at },
  { "a_flash_kept_in_memory_holds_the_settings_the_firmware_hasnt_stored", a_flash_kept_in_memory_holds_the_settings_the_firmware_hasnt_stored },
  { "a_flash_file_saved_live_keeps_the_settings_the_firmware_hasnt_stored", a_flash_file_saved_live_keeps_the_settings_the_firmware_hasnt_stored },
  { "the_bridge_goes_back_to_midi_from_update_and_user_firmware_mode", the_bridge_goes_back_to_midi_from_update_and_user_firmware_mode },
  { "a_boot_flash_of_another_layout_gives_its_settings_converted", a_boot_flash_of_another_layout_gives_its_settings_converted },
  { "a_flash_file_of_another_version_gives_its_settings_converted", a_flash_file_of_another_version_gives_its_settings_converted },
  { "a_flash_kept_in_memory_is_whole_and_prompt_while_the_engine_starts_and_stops", a_flash_kept_in_memory_is_whole_and_prompt_while_the_engine_starts_and_stops },
});

Suite surface("The surface", {
  { "a_touch_lands_on_the_pad_under_it", a_touch_lands_on_the_pad_under_it },
  { "a_fingertip_shows_over_what_is_drawn_in_front_of_the_pads", a_fingertip_shows_over_what_is_drawn_in_front_of_the_pads },
  { "the_headings_print_over_the_settings_columns", the_headings_print_over_the_settings_columns },
  { "the_window_keeps_its_model_and_headings_between_launches", the_window_keeps_its_model_and_headings_between_launches },
  { "an_idle_surface_isnt_repainted", an_idle_surface_isnt_repainted },
  { "a_changed_light_repaints_only_its_column", a_changed_light_repaints_only_its_column },
  { "a_repaint_never_cuts_a_pad", a_repaint_never_cuts_a_pad },
  { "a_press_is_told_after_the_engine_has_it", a_press_is_told_after_the_engine_has_it },
  { "the_focus_ring_shows_only_while_the_keyboard_moves_it", the_focus_ring_shows_only_while_the_keyboard_moves_it },
});

Suite pace("The instrument's pace", {
  { "a_scan_takes_as_long_as_on_the_instrument", a_scan_takes_as_long_as_on_the_instrument },
  { "the_engine_scans_at_the_instruments_rate", the_engine_scans_at_the_instruments_rate },
  { "the_bridge_tells_when_the_low_row_bends", the_bridge_tells_when_the_low_row_bends },
  { "the_bridge_reads_each_splits_special_feature", the_bridge_reads_each_splits_special_feature },
  { "the_bridge_lets_go_of_every_note_of_both_splits", the_bridge_lets_go_of_every_note_of_both_splits },
});


}

// runs every test, or with NAME only those whose name contains it, or with --shard K/N its share,
// and fails on any failure
int main(int argc, char* argv[]) {
  juce::ScopedJuceInitialiser_GUI gui;
  LinnLookAndFeel lookAndFeel;
  juce::LookAndFeel::setDefaultLookAndFeel(&lookAndFeel);
  for (int i = 1; i < argc; ++i) {
    juce::String arg(argv[i]);
    if (arg == "--shard" && i + 1 < argc) {
      juce::String part(argv[++i]);
      shard = part.upToFirstOccurrenceOf("/", false, false).getIntValue();
      shards = juce::jmax(1, part.fromFirstOccurrenceOf("/", false, false).getIntValue());
    }
    else filter = arg;
  }
  juce::Array<juce::UnitTest*> chosen;
  int tests = 0;
  for (auto* suite : { &fingers, &slides, &expression, &bridge, &pace, &surface }) {
    suite->first = counted;
    counted += suite->size();
  }
  for (auto* suite : { &fingers, &slides, &expression, &bridge, &pace, &surface }) {
    if (suite->matching() == 0) continue;
    chosen.add(suite);
    tests += suite->matching();
  }
  if (chosen.isEmpty()) {
    // a shard with nothing left to it has nothing to fail
    if (shards > 1 && filter.isEmpty()) {
      std::cout << "0 tests, 0 failed checks" << std::endl;
      return 0;
    }
    std::cout << "no test name contains " << filter << std::endl;
    return 1;
  }
  juce::UnitTestRunner runner;
  runner.setAssertOnFailure(false);
  runner.runTests(chosen);
  int failures = 0;
  for (int i = 0; i < runner.getNumResults(); ++i) failures += runner.getResult(i)->failures;
  if (started != nullptr) started->stop();
  testFlash().deleteRecursively();
  juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
  std::cout << tests << " tests, " << failures << " failed checks" << std::endl;
  return failures == 0 ? 0 : 1;
}
