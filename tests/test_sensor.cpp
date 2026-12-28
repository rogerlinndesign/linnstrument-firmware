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
// The sensor reads over the DMA engine (tta_adc_fast_vet.c). The engine gets to a request in its
// next turn, so how many there are decides how long a scan of the surface takes.
extern bool tta_engine_running;    // in arduino_mock.cpp
extern int tta_sensor_requests;

struct EngineRunning {
  EngineRunning() { tta_engine_running = true; }
  ~EngineRunning() { tta_engine_running = false; }
};

TEST(sensor_scan_requests_every_untouched_cell_once) {
  for (int model : {200, 128}) {
    linn::reset(model);
    EngineRunning engine;
    for (int i = 0; i < CELLCOUNT; ++i) modeLoopPerformance();
    int before = tta_sensor_requests;
    for (int i = 0; i < CELLCOUNT; ++i) modeLoopPerformance();
    // the control switch has a settling time, so it's selected first and read by another request
    CHECK_EQ(tta_sensor_requests - before, CELLCOUNT + 1);
  }
}

TEST(sensor_reads_belong_to_their_cell) {
  linn::reset();
  EngineRunning engine;
  // light enough to be read at once, or in need of a settling time
  auto pressure = [](byte col, byte row) { return col % 5 == 2 && row == 3 ? 500 + col : col * 3 % 70 + row; };
  for (byte col = 0; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) host::setSensor(col, row, 1000 + col, 2000 + row, pressure(col, row));
  }
  rowsInColsTouched[4] = 1 << 6;
  int wrong = 0;
  for (int i = 0; i < 2 * CELLCOUNT; ++i) {
    nextSensorCell();
    readZ();
    wrong += lastReadSensorRawZ != pressure(sensorCol, sensorRow);
    // the scan can read a cell again, or its position, before it moves on
    if (i % 3 == 0) {
      readZ();
      wrong += lastReadSensorRawZ != pressure(sensorCol, sensorRow);
    }
    if (i % 4 == 0) {
      wrong += readX(0) != 1000 + sensorCol;
      wrong += readY(0) != 2000 + sensorRow;
    }
  }
  rowsInColsTouched[4] = 0;
  CHECK_EQ(wrong, 0);
}
