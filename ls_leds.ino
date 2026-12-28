/*********************************** ls_leds: LinnStrument LEDS ***********************************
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
These functions handle the low-level communication with LinnStrument's 208 RGB LEDs.
**************************************************************************************************/

/*
 LinnStrument contains an array of 208 RGB LEDs arranged in a 26 by 8 matrix.
 Only one column (8 LEDs) can be turned on at a time and the columns are refreshed one at a time.
 This works out to a duty cycle of 1/26, keeping the total current low enough for USB bus power. 

 These are the various functions that together perform the LED tasks:

 Data is sent to the LED board over a 32-bit SPI channel, arranged as follows:

 Byte 0 (column select):
     7:        6:        5:        4:        3:        2:        1:        0:
 colAdr4Inv colAdr4   colAdr3   colAdr2   colAdr1   colAdr0     n/a       n/a
 Note: colAdr4Inv is inverted state of colAdr4, to save an inverter

 Byte 1 (blue on/off bits for each row):
     7:        6:        5:        4:        3:        2:        1:        0:
  blueRow7  blueRow6  blueRow5  blueRow4  blueRow3  blueRow2  blueRow1  blueRow0

 Byte 2 (green on/off bits for each row):
     7:        6:        5:        4:        3:        2:        1:        0:
 greenRow7 greenRow6 greenRow5 greenRow4  greenRow3 greenRow2  greenRow1 greenRow0

 Byte 3 (red on/off bits for each row):
     7:        6:        5:        4:        3:        2:        1:        0:
  redRow7   redRow6   redRow5   redRow4   redRow3   redRow2   redRow1   redRow0
*/

byte COL_INDEX[MAXCOLS];
const byte COL_INDEX_200[MAXCOLS] = {0, 1, 6, 11, 16, 21, 2, 7, 12, 17, 22, 3, 8, 13, 18, 23, 4, 9, 14, 19, 24, 5, 10, 15, 20, 25};
const byte COL_INDEX_128[MAXCOLS] = {0, 1, 6, 11, 16, 2, 7, 12, 3, 8, 13, 4, 9, 14, 5, 10, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0};

// array holding contents of display
uint16_t leds[2][LED_ARRAY_SIZE];
byte visibleLeds = 0;
byte bufferedLeds = 0;
#define ledBuffered(layer, col, row)  leds[bufferedLeds][layer * LED_LAYER_SIZE + row * MAXCOLS + col]
#define ledVisible(layer, col, row)  leds[visibleLeds][layer * LED_LAYER_SIZE + row * MAXCOLS + col]

#define LED_CELL_DISPLAY_MASK 0x0007u
#define LED_CELL_COLOR_SHIFT  3u
#define LED_CELL_COLOR_MASK   0x7ff8u

// what the DMA engine lights for each color, as 0xRGB with 16 levels for each
static const uint16_t paletteColorToRgb[COLOR_PALETTE_LAST + 1] = {
  0x000, 0xf00, 0xff0, 0x0f0, 0x0ff, 0x00f,
  0xf0f, 0x000, 0x8ff, 0xf80, 0x8f0, 0xf88,
  0xfb0, 0x0f8, 0x08f, 0x80f, 0xf08, 0x4b8
};

static uint16_t packLedCell(uint16_t rgb, CellDisplay disp) {
  return ((rgb << LED_CELL_COLOR_SHIFT) & LED_CELL_COLOR_MASK) | (disp & LED_CELL_DISPLAY_MASK);
}

static uint16_t unpackStoredLedCell(byte data) {
  byte color = data >> LED_CELL_COLOR_SHIFT;
  return packLedCell(color <= COLOR_PALETTE_LAST ? paletteColorToRgb[color] : 0,
                     (CellDisplay)(data & LED_CELL_DISPLAY_MASK));
}

// a stored pattern has room for the colors of the palette, so others become the nearest one
static byte packPersistentLedCell(uint16_t data) {
  uint16_t rgb = (data & LED_CELL_COLOR_MASK) >> LED_CELL_COLOR_SHIFT;
  byte display = data & LED_CELL_DISPLAY_MASK;
  if (rgb == 0) {
    return display == cellOff ? 0 : (COLOR_BLACK << LED_CELL_COLOR_SHIFT) | display;
  }

  byte nearest = COLOR_OFF;
  int nearestDistance = INT_MAX;
  for (byte candidate = COLOR_RED; candidate <= COLOR_PALETTE_LAST && nearestDistance > 0; ++candidate) {
    if (candidate == COLOR_BLACK) continue;
    int distance = 0;
    for (byte shift = 0; shift < 12; shift += 4) {
      int d = ((rgb >> shift) & 15) - ((paletteColorToRgb[candidate] >> shift) & 15);
      distance += d * d;
    }
    if (distance < nearestDistance) {
      nearest = candidate;
      nearestDistance = distance;
    }
  }
  return (nearest << LED_CELL_COLOR_SHIFT) | display;
}

bool ledDisplayEnabled = true;

void initializeLeds() {
  if (LINNMODEL == 200) {
    for (byte i = 0; i < MAXCOLS; ++i) {
      COL_INDEX[i] = COL_INDEX_200[i];
    }
  }
  else if (LINNMODEL == 128) {
    for (byte i = 0; i < MAXCOLS; ++i) {
      COL_INDEX[i] = COL_INDEX_128[i];
    }
  }
}

// hands the SPI port over to the DMA engine, which from then on lights the LEDs and reads the sensor
boolean startLedAndSensorEngine() {
  if (!tta_init(COL_INDEX) || !tta_start()) return false;
  selectSensorCell(0, 0, READ_Z);
  for (byte i = 0; i < 3; ++i) {
    spiAnalogRead();
    delayUsec(24);
  }
  return true;
}

void initializeLedLayers() {
  memset(leds[bufferedLeds], 0, sizeof(leds[bufferedLeds]));
}

void initializeLedsLayer(byte layer) {
  memset(&leds[bufferedLeds][layer * LED_LAYER_SIZE], 0,
         LED_LAYER_SIZE * sizeof(leds[bufferedLeds][0]));
}

int getActiveCustomLedPattern() {
  return Global.activeNotes - 9;
}

void loadCustomLedLayer(int pattern)
{
  if (pattern < 0 || pattern >= LED_PATTERNS) {
    if (customLedPatternActive) {
      memset(&leds[0][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE], 0, LED_LAYER_SIZE * sizeof(leds[0][0]));
      memset(&leds[1][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE], 0, LED_LAYER_SIZE * sizeof(leds[1][0]));
    }
    customLedPatternActive = false;
    return;
  }

  for (uint16_t i = 0; i < LED_LAYER_SIZE; ++i) {
    uint16_t data = unpackStoredLedCell(Device.customLeds[pattern][i]);
    leds[0][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE + i] = data;
    leds[1][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE + i] = data;
  }
  customLedPatternActive = true;
  lightSettings = 2;
  completelyRefreshLeds();
}

void storeCustomLedLayer(int pattern)
{
  if (pattern < 0 || pattern >= LED_PATTERNS) {
    if (customLedPatternActive) {
      memset(&leds[0][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE], 0, LED_LAYER_SIZE * sizeof(leds[0][0]));
      memset(&leds[1][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE], 0, LED_LAYER_SIZE * sizeof(leds[1][0]));
    }
    customLedPatternActive = false;
    return;
  }

  for (uint16_t i = 0; i < LED_LAYER_SIZE; ++i) {
    Device.customLeds[pattern][i] =
        packPersistentLedCell(leds[visibleLeds][LED_LAYER_CUSTOM1 * LED_LAYER_SIZE + i]);
  }
  customLedPatternActive = true;
  lightSettings = 2;
}

void clearStoredCustomLedLayer(int pattern)
{
  if (pattern < 0 || pattern >= LED_PATTERNS) return;

  memset(&Device.customLeds[pattern][0], 0, LED_LAYER_SIZE);
  if (getActiveCustomLedPattern() == pattern) {
    loadCustomLedLayer(pattern);
  }
}

void startBufferedLeds() {
  bufferedLeds = 1;
  memcpy(leds[bufferedLeds], leds[visibleLeds], sizeof(leds[bufferedLeds]));
}

void finishBufferedLeds() {
  memcpy(leds[visibleLeds], leds[bufferedLeds], sizeof(leds[visibleLeds]));
  bufferedLeds = 0;
}

inline uint16_t getCombinedLedData(byte col, byte row) {
  return getCombinedLedData(col, row, MAX_LED_LAYERS);
}

// only of the layers below this one
inline uint16_t getCombinedLedData(byte col, byte row, byte layer) {
  uint16_t data = 0;
  do {
    layer -= 1;
    // when custom LED editor is active, only display those LEDs
    if (col > 0 && displayMode == displayCustomLedsEditor) {
      if (layer != LED_LAYER_CUSTOM1) continue;
      data = ledBuffered(layer, col, row);
    }
    // don't show the custom layer 1 in user firmware mode
    if (userFirmwareActive || isVisibleSequencer()) {
      if (layer == LED_LAYER_CUSTOM1) continue;
    }
    // don't show the custom layer 2 in regular firmware mode
    if (!userFirmwareActive) {
      if (layer == LED_LAYER_CUSTOM2) continue;
    }
    if (!isVisibleSequencer()) {
      if (layer == LED_LAYER_SEQUENCER) continue;
    }
    // in normal and split point display mode, show all layers and only show the main in other display modes
    if (displayMode == displayNormal || displayMode == displaySplitPoint || layer == LED_LAYER_MAIN) {
      data = ledBuffered(layer, col, row);
    }    
  }
  while (layer > 0 && (data & LED_CELL_DISPLAY_MASK) == cellOff);

  return data;
}

void setLed(byte col, byte row, byte color, CellDisplay disp) {
  setLed(col, row, color, disp, LED_LAYER_MAIN);
}

void setLed(byte col, byte row, byte color, CellDisplay disp, byte layer) {
  if (color == COLOR_OFF || color > COLOR_PALETTE_LAST) {
    setLedRgb(col, row, 0, cellOff, layer);
  }
  else {
    setLedRgb(col, row, paletteColorToRgb[color], disp, layer);
  }
}

// amount: 0 is all of a, 255 all of b
uint16_t mixRgb(uint16_t a, uint16_t b, int amount) {
  uint16_t rgb = 0;
  for (byte shift = 0; shift < 12; shift += 4) {
    int from = (a >> shift) & 15;
    int to = (b >> shift) & 15;
    rgb |= (from * (255 - amount) + to * amount + 127) / 255 << shift;
  }
  return rgb;
}

// strength: 0 to 255 as it's seen, which is squared since half a level still looks almost as bright
void setLedStrength(byte col, byte row, byte color, byte strength, CellDisplay disp, byte layer) {
  if (color == COLOR_OFF || color > COLOR_PALETTE_LAST) {
    setLed(col, row, COLOR_OFF, cellOff, layer);
  }
  else {
    setLedRgb(col, row, mixRgb(0x000, paletteColorToRgb[color], strength * strength / 255), disp, layer);
  }
}

// rgb: 0xRGB, 16 levels for each of red, green and blue
void setLedRgb(byte col, byte row, uint16_t rgb, CellDisplay disp, byte layer) {
  if (col >= NUMCOLS || row >= NUMROWS || layer > MAX_LED_LAYERS) return;
  if (disp == cellOff) rgb = 0;
  uint16_t data = packLedCell(rgb, disp);
  if (ledBuffered(layer, col, row) != data) {
    ledBuffered(layer, col, row) = data;
    ledBuffered(LED_LAYER_COMBINED, col, row) = getCombinedLedData(col, row);
  }

  if (bufferedLeds == 1) {
    performContinuousTasks();
  }
}

byte getLedColor(byte col, byte row, byte layer) {
  if (col >= NUMCOLS || row >= NUMROWS || layer > MAX_LED_LAYERS) return COLOR_OFF;
  return packPersistentLedCell(ledVisible(layer, col, row)) >> LED_CELL_COLOR_SHIFT;
}

uint16_t getLedRgb(byte col, byte row, byte layer) {
  if (col >= NUMCOLS || row >= NUMROWS || layer > MAX_LED_LAYERS) return 0;
  return (ledVisible(layer, col, row) & LED_CELL_COLOR_MASK) >> LED_CELL_COLOR_SHIFT;
}

byte getLedDisplay(byte col, byte row, byte layer) {
  if (col >= NUMCOLS || row >= NUMROWS || layer > MAX_LED_LAYERS) return cellOff;
  return ledVisible(layer, col, row) & LED_CELL_DISPLAY_MASK;
}

// light up a single LED with the default color
void lightLed(byte col, byte row) {
  setLed(col, row, globalColor, cellOn);
}

// clear a single LED
void clearLed(byte col, byte row) {
  clearLed(col, row, LED_LAYER_MAIN);
  clearLed(col, row, LED_LAYER_LOWROW);
}

void clearLed(byte col, byte row, byte layer) {
  setLed(col, row, COLOR_OFF, cellOff, layer);
}

// Turns all LEDs off
void clearFullDisplay() {
  clearSwitches();
  clearDisplay();
}

// Turns all LEDs off in columns 1 or higher
void clearDisplay() {
  for (byte col = 1; col < NUMCOLS; ++col) {
    clearColumn(col);
  }
}

// Turns all LEDs off in column 0
void clearSwitches() {
  clearColumn(0);
}

void clearColumn(byte col) {
  for (byte row = 0; row < NUMROWS; ++row) {
    clearLed(col, row);
  }
}

void clearRow(byte row) {
  for (byte col = 0; col < NUMCOLS; ++col) {
    clearLed(col, row);
  }
}

void completelyRefreshLeds() {
  for (byte row = 0; row < NUMROWS; ++row) {
    for (byte col = 0; col < NUMCOLS; ++col) {
      ledBuffered(LED_LAYER_COMBINED, col, row) = getCombinedLedData(col, row);
    }
    performContinuousTasks();
  }
}

void clearDisplayImmediately() {
  tta_led_set_enabled(false);
  // the engine would otherwise show the old lights again when the first column is refreshed
  memset(tta_led, 0, sizeof(tta_led));
  tta_led_commit(0xffffffff);
}

void disableLedDisplay() {
  ledDisplayEnabled = false;
  clearDisplayImmediately();
}

void enableLedDisplay() {
  ledDisplayEnabled = true;
  tta_led_set_enabled(true);
}

// refreshLedColumn:
// Called when it's time to refresh the next column of LEDs. Internally increments the column number every time it's called.
void refreshLedColumn(unsigned long now) {
  if (!ledDisplayEnabled) return;

  // keep a steady pulsating going for those leds that need it
  static unsigned long lastPulse = 0;
  static boolean lastPulseOn = true;
  static unsigned long lastSlowPulse = 0;
  static boolean lastSlowPulseOn = true;
  static boolean lastFocusPulseOn = true;

  if (calcTimeDelta(now, lastPulse) > 80000) {
    lastPulse = now;
    lastPulseOn = !lastPulseOn;
  }
  if (calcTimeDelta(now, lastSlowPulse) > 120000) {
    lastSlowPulse = now;
    lastSlowPulseOn = !lastSlowPulseOn;
  }
  if (clock24PPQ < 6) {
    lastFocusPulseOn = false;
  }
  else {
    lastFocusPulseOn = true;
  }

  static byte ledCol = 0;
  byte actualCol = COL_INDEX[ledCol];

  for (byte rowCount = 0; rowCount < NUMROWS; ++rowCount) {       // step through the 8 rows
    uint16_t ledData = ledVisible(LED_LAYER_COMBINED, actualCol, rowCount);
    uint16_t rgb = (ledData & LED_CELL_COLOR_MASK) >> LED_CELL_COLOR_SHIFT;
    byte cellDisplay = ledData & LED_CELL_DISPLAY_MASK;

    switch (cellDisplay) {
      case cellFastPulse:
        cellDisplay = lastPulseOn ? cellOn : cellOff;
        break;
      case cellSlowPulse:
        cellDisplay = lastSlowPulseOn ? cellOn : cellOff;
        break;
      case cellFocusPulse:
        cellDisplay = lastFocusPulseOn ? cellOn : cellOff;
        break;
    }

    tta_led[(uint16_t)actualCol * MAXROWS + rowCount] = cellDisplay ? rgb : 0;
  }

  if (++ledCol >= NUMCOLS) ledCol = 0;
  tta_led_set_low_power(Device.operatingLowPower);
  tta_led_commit(1u << actualCol);
  tta_led_set_enabled(true);
}
