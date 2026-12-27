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
// MIDI output framing and NRPN handling.

TEST(midi_note_on_leaves_as_three_bytes) {
  linn::reset();
  queueMidiMessage(MIDINoteOn, 60, 100, 2);
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 3);
  if (out.size() == 3) {
    CHECK_EQ(out[0], 0x92);
    CHECK_EQ(out[1], 60);
    CHECK_EQ(out[2], 100);
  }
}

TEST(midi_channel_pressure_leaves_as_two_bytes) {
  linn::reset();
  queueMidiMessage(MIDIChannelPressure, 50, 0, 3);
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 2);
  if (out.size() == 2) {
    CHECK_EQ(out[0], 0xD3);
    CHECK_EQ(out[1], 50);
  }
}

TEST(midi_messages_keep_their_order) {
  linn::reset();
  queueMidiMessage(MIDINoteOn, 60, 100, 0);
  queueMidiMessage(MIDINoteOff, 60, 0, 0);
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 6);
  if (out.size() == 6) {
    CHECK_EQ(out[0], 0x90);
    CHECK_EQ(out[3], 0x80);
  }
}

// the microseconds between the first and the second of two messages leaving the queue
static unsigned long spacingBetween(MIDIStatus first, MIDIStatus second) {
  queueMidiMessage(first, 60, 100, 0);
  queueMidiMessage(second, 64, 100, 0);
  host::clearSerialOutput();
  unsigned long firstSent = 0;
  for (int i = 0; i < 2000; ++i) {
    host::advanceMicros(50);
    unsigned long now = micros();
    handlePendingMidi(now);
    size_t sent = host::serialOutput().size();
    if (firstSent == 0 && sent >= 3) firstSent = now;
    if (firstSent != 0 && sent >= 6) return now - firstSent;
  }
  return 0;
}

TEST(midi_note_ons_keep_a_gap_unless_lifted) {
  for (bool lifted : { false, true }) {
    linn::reset();
    midiNoteGapsLifted = lifted;
    unsigned long spacing = spacingBetween(MIDINoteOn, MIDINoteOn);
    if (lifted) {
      CHECK(spacing > 0 && spacing < 1000);
    }
    else {
      CHECK(spacing >= 2000 + midiMinimumInterval * 3);
    }
  }
}

// a note off keeps the gap on both sides of it too, here each side beside a control change, which
// keeps none of its own
TEST(midi_note_offs_keep_a_gap_on_both_sides_unless_lifted) {
  for (bool lifted : { false, true }) {
    for (bool offFirst : { false, true }) {
      linn::reset();
      midiNoteGapsLifted = lifted;
      unsigned long spacing = offFirst ? spacingBetween(MIDINoteOff, MIDIControlChange) : spacingBetween(MIDIControlChange, MIDINoteOff);
      if (lifted) {
        CHECK(spacing > 0 && spacing < 1000);
      }
      else {
        CHECK(spacing >= 2000 + midiMinimumInterval * 3);
      }
    }
  }
  linn::reset();
  CHECK(spacingBetween(MIDIControlChange, MIDIControlChange) < 1000);
}

// the queue holds 4095 bytes, 1023 messages of four; what does not fit is dropped whole and
// counted, and what fits leaves intact and in order
TEST(midi_queue_drops_whole_messages_when_full_instead_of_lapping_itself) {
  linn::reset();
  midiMessagesDropped = 0;
  for (int i = 0; i < 1100; ++i) {
    queueMidiMessage(MIDINoteOn, (byte)(i % 128), 100, 0);
  }
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 1023 * 3);
  int outOfOrder = 0;
  for (size_t i = 0; i + 2 < out.size(); i += 3) {
    if (out[i] != 0x90 || out[i + 1] != (i / 3) % 128 || out[i + 2] != 100) ++outOfOrder;
  }
  CHECK_EQ(outOfOrder, 0);
  CHECK_EQ(midiMessagesDropped, 77);
}

// with MIDI Through on a SysEx is forwarded whole and nothing stale follows it
TEST(midi_through_forwards_a_sysex_and_nothing_after_it) {
  linn::reset();
  Device.midiThrough = true;
  linn::midiIn({0xF0, 0x7D, 0x01, 0x02, 0xF7});
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 5);
  CHECK(out == std::vector<uint8_t>({0xF0, 0x7D, 0x01, 0x02, 0xF7}));
  linn::midiIn({0x90, 60, 100});
  linn::drainMidi();
  out = host::serialOutput();
  CHECK_EQ(out.size(), 8);
  if (out.size() == 8) CHECK_EQ(out[5], 0x90);
}

TEST(nrpn_sets_left_handed_operation) {
  linn::reset();
  receivedNrpn(246, 1, 0);
  CHECK(Device.otherHanded);
  receivedNrpn(246, 0, 0);
  CHECK(!Device.otherHanded);
}

TEST(nrpn_ignores_out_of_range_values) {
  linn::reset();
  receivedNrpn(246, 5, 0);
  CHECK(!Device.otherHanded);
}

// The reply is the NRPN number, its value, and a null RPN to close the parameter: six CCs.
TEST(nrpn_query_answers_with_the_value_and_a_null_rpn) {
  linn::reset();
  Device.otherHanded = true;
  receivedNrpn(299, 246, 0);
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 18);
  if (out.size() == 18) {
    CHECK_EQ(out[0], 0xB0);
    CHECK_EQ(out[1], 99);
    CHECK_EQ(out[2] * 128 + out[5], 246);
    CHECK_EQ(out[7], 6);
    CHECK_EQ(out[8] * 128 + out[11], 1);
    CHECK_EQ(out[13], 101);
    CHECK_EQ(out[16], 100);
  }
}

TEST(nrpn_sets_the_channel_pressure_source) {
  linn::reset();
  CHECK_EQ(Split[RIGHT].sourceForZ, loudnessSourceLast);
  receivedNrpn(167, 1, 0);
  CHECK_EQ(Split[RIGHT].sourceForZ, loudnessSourceFirst);
  receivedNrpn(67, 2, 0);
  CHECK_EQ(Split[LEFT].sourceForZ, loudnessSourceHighest);
  receivedNrpn(67, 3, 0);
  CHECK_EQ(Split[LEFT].sourceForZ, loudnessSourceHighest);
}

TEST(nrpn_query_answers_the_channel_pressure_source) {
  linn::reset();
  Split[RIGHT].sourceForZ = loudnessSourceFirst;
  receivedNrpn(299, 167, 0);
  linn::drainMidi();
  std::vector<uint8_t> out = host::serialOutput();
  CHECK_EQ(out.size(), 18);
  if (out.size() == 18) {
    CHECK_EQ(out[2] * 128 + out[5], 167);
    CHECK_EQ(out[8] * 128 + out[11], loudnessSourceFirst);
  }
}

// a loop that asks for room more often than a byte drains still sees the port's buffer empty
TEST(the_write_buffer_drains_however_often_its_room_is_asked) {
  linn::reset();
  host::advanceMicros(10000);
  CHECK_EQ(Serial.availableForWrite(), 64);
  uint8_t full[64] = {};
  Serial.write(full, sizeof full);
  CHECK_EQ(Serial.availableForWrite(), 0);
  for (int us = 0; us < 320; ++us) {
    host::advanceMicros(1);
    Serial.availableForWrite();
  }
  CHECK_EQ(Serial.availableForWrite(), 32);
}
