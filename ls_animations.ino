/************************ ls_animations: LinnStrument sleep animations ****************************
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
What the sleep animations share, and the clouds. They draw every cell of the main LED layer again
for each picture, with the 16 levels that the DMA engine has for red, green and blue.
**************************************************************************************************/

#define ANIMATION_PICTURE_USEC 25000

void beginSleepAnimation() {
  // a touch that ended a scrolling text leaves it set
  stopAnimation = false;
  Device.sleepAnimationActive = true;
  storeSettings();

  setDisplayMode(displayAnimation);
  clearFullDisplay();
  animationActive = true;
}

void endSleepAnimation() {
  stopAnimation = false;
  animationActive = false;
  clearFullDisplay();
  Device.sleepAnimationActive = false;
  storeSettings();

  lastTouchMoment = millis();
  setDisplayMode(displayNormal);
  updateDisplay();
}

// 0 to 255 over an angle of 256
byte animationSine(int angle) {
  int half = angle & 127;
  int bow = min((half * (128 - half)) >> 5, 127);
  return (angle & 128) ? 127 - bow : 128 + bow;
}

// always the same number for a cell, to tell cells apart
byte animationCellNumber(byte col, byte row) {
  uint32_t number = col * 374761393UL + row * 668265263UL;
  number = (number ^ (number >> 13)) * 1274126177UL;
  return number >> 24;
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

// hue 0 to 1535 from red over green and blue, saturation and brightness 0 to 255 as they're seen
uint16_t hueToRgb(int hue, int saturation, int brightness) {
  hue = ((hue % 1536) + 1536) % 1536;
  int rise = hue & 255;
  int channels[3] = {0, 0, 0};
  int& red = channels[0];
  int& green = channels[1];
  int& blue = channels[2];
  switch (hue >> 8) {
    case 0: red = 255; green = rise; break;
    case 1: red = 255 - rise; green = 255; break;
    case 2: green = 255; blue = rise; break;
    case 3: green = 255 - rise; blue = 255; break;
    case 4: red = rise; blue = 255; break;
    case 5: red = 255; blue = 255 - rise; break;
  }
  uint16_t rgb = 0;
  for (int channel : channels) {
    long seen = (255 - (255 - channel) * saturation / 255) * brightness / 255;
    rgb = (rgb << 4) | (seen * seen * 15 + 32512) / 65025;
  }
  return rgb;
}

void showCloudsPicture(int t) {
  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      int wave = animationSine(col * 12 + t / 3) + animationSine(row * 20 - t / 4) +
                 animationSine((col + row) * 9 + t / 5);
      int brightness = 110 + animationSine(wave / 2 + t / 2) * 120 / 255;
      setLedRgb(col, row, hueToRgb(wave * 2 + t / 2, 235, brightness), cellOn, LED_LAYER_MAIN);
    }
    // the clock and the sequencer can't wait for a whole picture
    performContinuousTasks();
  }
  delayUsecWithScanning(ANIMATION_PICTURE_USEC);
}

void playCloudsAnimation() {
  beginSleepAnimation();
  while (!stopAnimation) showCloudsPicture(millis() >> 4);
  endSleepAnimation();
}
