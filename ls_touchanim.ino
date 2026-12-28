/************************* ls_touchanim: Displays animations for touches **************************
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
This displays evolved animations for each touch based on the global settings.
**************************************************************************************************/

#define TOUCH_ANIMATION_STEP    256
#define TOUCH_ANIMATION_DIMMEST 34      // two of the 15 levels, dimmer looks like a hole in the lights
#define TOUCH_ANIMATION_LIGHT   255     // instead of a color: white, which adds up and mixes with the notes

TouchAnimation touchAnimations[MAX_TOUCH_ANIMATIONS];
boolean touchAnimationsActive = false;

void initializeTouchAnimation() {
  initializeLedsLayer(LED_LAYER_PLAYED);
  initializeLedsLayer(LED_LAYER_TOUCHANIM);

  prevTouchAnimTimerCount = millis();

  memset(touchAnimations, 0, sizeof(touchAnimations));
  touchAnimationsActive = false;
}

unsigned long calcTouchAnimationSpeed(byte mode, byte value7Bit) {
  if (mode == playedGlow) return 320 + value7Bit * 218 / 127;

  unsigned long speed = 196 - value7Bit;
  switch (mode) {
    case playedBlinds:
    case playedCurtains:
    case playedTargets:
    case playedUp:
    case playedDown:
    case playedLeft:
    case playedRight:
    case playedOrbits:
      speed = speed / 2;
      break;
    case playedRipple:
      speed = speed * 2 / 3;
      break;
  }
  return speed;
}

// expanding animations, of which only two go on at any given time in order to prevent the whole
// surface to be lit up with animated cells
boolean isExpandingTouchAnimation(byte mode) {
  return mode >= playedCrosses && mode <= playedTargets;
}

boolean isBeamTouchAnimation(byte mode) {
  return mode >= playedTargets && mode <= playedRight;
}

// only along the way that the cells move, behind a line it would make that look thick
boolean leavesTouchAnimationTrail(byte mode) {
  return mode == playedCrosses || mode == playedStars || mode == playedOrbits || isBeamTouchAnimation(mode);
}

// light that stays with the finger, also when that slides to another cell
boolean isFollowingTouchAnimation(byte mode) {
  return mode >= playedTrail;
}

int countTouchAnimationSteps(TouchAnimation& a) {
  switch (a.mode) {
    case playedTargets:
      return max(max(a.row, NUMROWS-a.row), max(a.col, NUMCOLS-a.col)) + 1;
    case playedBlinds:
    case playedUp:
    case playedDown:
      return max(a.row, NUMROWS-a.row) + 1;
    case playedCurtains:
    case playedLeft:
    case playedRight:
      return max(a.col, NUMCOLS-a.col) + 1;
    case playedOrbits:
      return 8;
  }
  return 5;
}

boolean isTouchAnimationHeld(TouchAnimation& a) {
  return !a.dropped && cell(a.col, a.row).touched == touchedCell;
}

TouchAnimation* findTouchAnimation(byte col, byte row) {
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS; ++i) {
    TouchAnimation& a = touchAnimations[i];
    if (a.strength != 0 && a.col == col && a.row == row) return &a;
  }
  return NULL;
}

// which ones make place for a new one first: those that are dropped, then those let go
byte rankTouchAnimation(TouchAnimation& a) {
  return a.dropped ? 0 : isTouchAnimationHeld(a) ? 2 : 1;
}

void startTouchAnimation(byte col, byte row, unsigned long speed) {
  byte mode = Split[getSplitOf(col)].playedTouchMode;

  // that of the same cell, a free one, or else the first one to make place
  TouchAnimation* start = findTouchAnimation(col, row);
  TouchAnimation* oldest[2] = {NULL, NULL};
  byte expanding = 0;
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS; ++i) {
    TouchAnimation& a = touchAnimations[i];
    if (&a == start || a.strength == 0 || a.dropped || !isExpandingTouchAnimation(a.mode)) continue;
    expanding += 1;
    // those that aren't touched anymore go first, then the ones that started first
    byte held = isTouchAnimationHeld(a) ? 1 : 0;
    if (!oldest[held] || (short)(a.order - oldest[held]->order) < 0) oldest[held] = &a;
  }
  if (isExpandingTouchAnimation(mode) && expanding >= 2) {
    (oldest[0] ? oldest[0] : oldest[1])->dropped = true;
  }
  if (!start) {
    byte startRank = 0;
    for (byte i = 0; i < MAX_TOUCH_ANIMATIONS; ++i) {
      TouchAnimation& a = touchAnimations[i];
      if (a.strength == 0) {
        start = &a;
        break;
      }
      byte rank = rankTouchAnimation(a);
      if (!start || rank < startRank || (rank == startRank && (short)(a.order - start->order) < 0)) {
        start = &a;
        startRank = rank;
      }
    }
  }

  static unsigned short order = 0;
  start->col = col;
  start->row = row;
  start->mode = mode;
  start->strength = 144 + cell(col, row).velocity * 7 / 8;
  start->speed = speed;
  start->phase = 0;
  start->order = ++order;
  start->looped = false;
  start->dropped = false;

  touchAnimationsActive = true;
  // the rest follows with the next picture, so that starting a note takes no longer
  if (mode != playedOrbits) {
    showTouchAnimationCell(col, row, Split[getSplitOf(col)].colorPlayed, start->strength);
  }
}

void slideTouchAnimation(byte fromCol, byte toCol, byte row) {
  TouchAnimation* from = findTouchAnimation(fromCol, row);
  if (!from || !isFollowingTouchAnimation(from->mode)) return;
  if (from->mode == playedTrail) {
    if (Split[getSplitOf(toCol)].playedTouchMode != playedTrail) return;
    byte strength = from->strength;
    startTouchAnimation(toCol, row, from->speed);
    findTouchAnimation(toCol, row)->strength = strength;
    return;
  }
  TouchAnimation* there = findTouchAnimation(toCol, row);
  if (there) there->strength = 0;
  from->col = toCol;
  showTouchAnimationCell(toCol, row, Split[getSplitOf(toCol)].colorPlayed, from->strength);
}

// white over what the cell shows without the animation, of which little is left in strong light
void showTouchAnimationLight(byte col, byte row, byte light) {
  uint16_t note = (getCombinedLedData(col, row, LED_LAYER_TOUCHANIM) & LED_CELL_COLOR_MASK) >> LED_CELL_COLOR_SHIFT;
  int amount = note != 0 ? 255 - (255 - light) * (255 - light) / 255 : light;
  uint16_t white = mixRgb(0x000, paletteColorToRgb[COLOR_WHITE], 192);
  setLedRgb(col, row, mixRgb(note, white, amount), cellOn, LED_LAYER_TOUCHANIM);
}

// however dim, it hides the light of a note: a shape with gaps in it isn't recognizable
void showTouchAnimationCell(byte col, byte row, byte color, byte strength) {
  uint16_t rgb = mixRgb(0x000, paletteColorToRgb[color], strength);
  setLedRgb(col, row, rgb, strength != 0 ? cellOn : cellOff, LED_LAYER_TOUCHANIM);
}

void plotTouchAnimation(TouchAnimationPicture& picture, int col, int row, byte strength) {
  if (col < 1 || col >= NUMCOLS || row < 0 || row >= NUMROWS) return;
  if (picture.current == TOUCH_ANIMATION_LIGHT && picture.color[col][row] == TOUCH_ANIMATION_LIGHT) {
    picture.strength[col][row] = min(picture.strength[col][row] + strength, 255);
  }
  else if (strength > picture.strength[col][row]) {
    picture.strength[col][row] = strength;
    picture.color[col][row] = picture.current;
  }
}

// each of the four cells around the touch that are this far away
void plotTouchAnimationMirrored(TouchAnimationPicture& picture, TouchAnimation& a, int right, int up,
                                byte strength) {
  // each only once, as light adds up
  plotTouchAnimation(picture, a.col + right, a.row + up, strength);
  if (right != 0) plotTouchAnimation(picture, a.col - right, a.row + up, strength);
  if (up != 0) plotTouchAnimation(picture, a.col + right, a.row - up, strength);
  if (right != 0 && up != 0) plotTouchAnimation(picture, a.col - right, a.row - up, strength);
}

// cells that are only partly on the circle are dimmer. It doesn't grow in smaller steps than a cell,
// since in between it covers two rings of cells or hardly any.
void plotTouchAnimationCircle(TouchAnimationPicture& picture, TouchAnimation& a, int ring, byte strength) {
  // the distance from the center of a quarter circle, in 256ths of a cell
  static const unsigned short distances[6][6] = {
    {0, 256, 512, 768, 1024, 1280},
    {256, 362, 572, 810, 1056, 1305},
    {512, 572, 724, 923, 1145, 1379},
    {768, 810, 923, 1086, 1280, 1493},
    {1024, 1056, 1145, 1280, 1448, 1639},
    {1280, 1305, 1379, 1493, 1639, 1810}
  };
  int width = 120 + 26 * ring;
  for (int right = 0; right < 6; ++right) {
    for (int up = 0; up < 6; ++up) {
      int closeness = max(width - abs(distances[right][up] - ring * 256), 0) * 256 / width;
      // squared, since half as much light still looks almost as bright
      int seen = strength * min(closeness * closeness * 3 / 512, 256) / 256;
      if (seen >= TOUCH_ANIMATION_DIMMEST) plotTouchAnimationMirrored(picture, a, right, up, seen);
    }
  }
}

void plotTouchAnimationRing(TouchAnimationPicture& picture, TouchAnimation& a, int ring, byte strength) {
  switch (a.mode) {
    case playedSparkles: {
      // others a few times in each step
      byte number = animationCellNumber(a.order + ring * 7, a.phase >> 6);
      int side = 2 * ring + 1;
      // kept on the surface, so that some are always seen near an edge
      int above = constrain(a.col - ring + number % side, 1, NUMCOLS - 1);
      int below = constrain(a.col - ring + (number >> 2) % side, 1, NUMCOLS - 1);
      int right = constrain(a.row - ring + (number >> 3) % side, 0, NUMROWS - 1);
      int left = constrain(a.row - ring + (number >> 4) % side, 0, NUMROWS - 1);
      plotTouchAnimation(picture, above, a.row + ring, strength);
      plotTouchAnimation(picture, below, a.row - ring, strength);
      plotTouchAnimation(picture, a.col + ring, right, strength);
      plotTouchAnimation(picture, a.col - ring, left, strength);
      break;
    }
    case playedSquares:
      for (int i = 0; i <= ring; ++i) {
        plotTouchAnimationMirrored(picture, a, i, ring, strength);
        plotTouchAnimationMirrored(picture, a, ring, i, strength);
      }
      break;
    case playedCircles:
      plotTouchAnimationCircle(picture, a, ring, strength);
      break;
    case playedDiamonds:
      for (int i = 0; i <= ring; ++i) {
        plotTouchAnimationMirrored(picture, a, i, ring - i, strength);
      }
      break;
    case playedBlinds:
      for (byte c = 1; c < NUMCOLS; ++c) {
        byte seen = max(strength * max(16 - abs(c - a.col), 4) / 16, TOUCH_ANIMATION_DIMMEST);
        plotTouchAnimation(picture, c, a.row + ring, seen);
        plotTouchAnimation(picture, c, a.row - ring, seen);
      }
      break;
    case playedCurtains:
      for (byte r = 0; r < NUMROWS; ++r) {
        byte seen = max(strength * max(8 - abs(r - a.row), 2) / 8, TOUCH_ANIMATION_DIMMEST);
        plotTouchAnimation(picture, a.col + ring, r, seen);
        plotTouchAnimation(picture, a.col - ring, r, seen);
      }
      break;
    case playedCrosses:
    case playedTargets:
      plotTouchAnimationMirrored(picture, a, ring, 0, strength);
      plotTouchAnimationMirrored(picture, a, 0, ring, strength);
      break;
    case playedStars:
      if (ring % 2 == 1) {
        plotTouchAnimationMirrored(picture, a, ring, 0, strength);
        plotTouchAnimationMirrored(picture, a, 0, ring, strength);
      }
      else {
        plotTouchAnimationMirrored(picture, a, ring / 2, ring / 2, strength);
      }
      break;
    case playedUp:
      plotTouchAnimation(picture, a.col, a.row + ring, strength);
      break;
    case playedDown:
      plotTouchAnimation(picture, a.col, a.row - ring, strength);
      break;
    case playedLeft:
      plotTouchAnimation(picture, a.col - ring, a.row, strength);
      break;
    case playedRight:
      plotTouchAnimation(picture, a.col + ring, a.row, strength);
      break;
    case playedOrbits: {
      static const signed char around[4][2] = {{-1, 1}, {0, 1}, {1, 1}, {1, 0}};
      const signed char* at = around[ring % 4];
      plotTouchAnimation(picture, a.col + at[0], a.row + at[1], strength);
      plotTouchAnimation(picture, a.col - at[0], a.row - at[1], strength);
      break;
    }
  }
}

// one ring for each note, that goes further for a harder one, around a cell that's lit while it's held
void advanceTouchAnimationRipple(TouchAnimationPicture& picture, TouchAnimation& a, int elapsed, boolean held) {
  int reach = 3 + (a.strength - 144) / 37;
  int ring = a.phase / TOUCH_ANIMATION_STEP;
  if (ring >= reach && !held) {
    a.strength = 0;
    return;
  }
  if (held || ring == 0) plotTouchAnimation(picture, a.col, a.row, a.strength);
  if (ring > 0 && ring < reach) plotTouchAnimationCircle(picture, a, ring, a.strength * (reach - ring) / reach);
  a.phase = min(a.phase + elapsed * TOUCH_ANIMATION_STEP / a.speed, reach * TOUCH_ANIMATION_STEP);
}

// the cell itself and for a glow those next to it, which fade away once it's let go
void advanceTouchAnimationFade(TouchAnimationPicture& picture, TouchAnimation& a, int elapsed, boolean held) {
  int duration = a.mode == playedTrail ? 900 : 400;
  a.phase = held ? 0 : a.phase + elapsed;
  int left = max(duration - a.phase, 0) * 256 / duration;
  // squared, since half as much light still looks almost as bright
  int fade = left * left / 256;
  int strength = a.strength * fade / 256;
  // well below that of the finger's cell
  if (a.mode == playedTrail && !held) strength = strength * 5 / 8;
  if (strength < TOUCH_ANIMATION_DIMMEST) {
    a.strength = 0;
    return;
  }

  plotTouchAnimation(picture, a.col, a.row, strength);
  if (a.mode != playedGlow) return;
  int reach = a.speed * a.speed / 256;
  for (int away = 1; away <= 2; ++away) {
    int closeness = max(256 - away * 65536 / reach, 0);
    // by the pressure alone, so that a note that started softly gets there too, and well below
    // the cell itself, as bright they'd make it look thick
    int seen = fade * closeness / 256 * closeness * 3 / (256 * 5);
    if (seen < TOUCH_ANIMATION_DIMMEST) continue;
    if (away == 1) {
      plotTouchAnimationMirrored(picture, a, 1, 0, seen);
      plotTouchAnimationMirrored(picture, a, 0, 1, seen);
    }
    else plotTouchAnimationMirrored(picture, a, 1, 1, seen);
  }
}

// dimmer further away, down to about half
byte calcTouchAnimationStrength(TouchAnimation& a, int ring, int steps) {
  if (a.mode == playedOrbits) return a.strength;
  return max(a.strength - a.strength * ring / (steps * 2), TOUCH_ANIMATION_DIMMEST);
}

// moves an animation on and draws it, or frees it when it's over
void advanceTouchAnimation(TouchAnimationPicture& picture, TouchAnimation& a, int elapsed,
                           unsigned long nowMillis) {
  int steps = countTouchAnimationSteps(a);
  int cycle = steps * TOUCH_ANIMATION_STEP;
  boolean held = isTouchAnimationHeld(a);

  // if the cell is still touched without a pending release and at least 100ms have passed since
  // the initial touch, update the speed of the animation based on the current pressure, but apply
  // it with a slew rate
  TouchInfo* c = &cell(a.col, a.row);
  if (held && c->pendingReleaseCount == 0 && calcTimeDelta(nowMillis, c->lastTouch) > 100) {
    a.speed -= a.speed/3;
    a.speed += calcTouchAnimationSpeed(a.mode, scale1016to127(c->pressureZ, true))/3;
  }

  picture.current = Split[getSplitOf(a.col)].colorPlayed;
  if (isFollowingTouchAnimation(a.mode)) {
    boolean off = picture.current == COLOR_OFF;
    picture.current = TOUCH_ANIMATION_LIGHT;
    if (off) a.strength = 0;
    else if (a.mode == playedRipple) advanceTouchAnimationRipple(picture, a, elapsed, held);
    else advanceTouchAnimationFade(picture, a, elapsed, held);
    return;
  }

  a.phase += elapsed * TOUCH_ANIMATION_STEP / a.speed;
  if (a.phase >= cycle && held) {
    a.phase %= cycle;
    a.looped = true;
  }
  if (a.dropped) {
    a.strength = a.strength * 2 / 3;
  }
  boolean trail = leavesTouchAnimationTrail(a.mode);
  if (a.strength < TOUCH_ANIMATION_DIMMEST || a.phase >= cycle + TOUCH_ANIMATION_STEP || picture.current == COLOR_OFF) {
    a.strength = 0;
    return;
  }

  int ring = a.phase / TOUCH_ANIMATION_STEP;
  // the step before fades while the next one is lit
  if (trail && (ring > 0 || a.looped)) {
    int fading = ring > 0 ? ring - 1 : steps - 1;
    int left = TOUCH_ANIMATION_STEP - a.phase % TOUCH_ANIMATION_STEP;
    int strength = calcTouchAnimationStrength(a, fading, steps) * left / (TOUCH_ANIMATION_STEP * 2);
    if (strength >= TOUCH_ANIMATION_DIMMEST) plotTouchAnimationRing(picture, a, fading, strength);
  }
  if (ring >= steps) return;
  // a beam is lit up to its end and shrinks towards it
  int last = isBeamTouchAnimation(a.mode) ? steps - 1 : ring;
  for (; ring <= last; ++ring) {
    plotTouchAnimationRing(picture, a, ring, calcTouchAnimationStrength(a, ring, steps));
  }
}

void performAdvanceTouchAnimations(unsigned long nowMillis) {
  // not while the display is painted, which can come with a change to another one
  if (!touchAnimationsActive || bufferedLeds == 1) return;

  int elapsed = min(calcTimeDelta(nowMillis, prevTouchAnimTimerCount), 100);

  TouchAnimationPicture picture;
  memset(&picture, 0, sizeof(picture));
  touchAnimationsActive = false;
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS; ++i) {
    TouchAnimation& a = touchAnimations[i];
    if (a.strength == 0) continue;
    advanceTouchAnimation(picture, a, elapsed, nowMillis);
    touchAnimationsActive |= a.strength != 0;
  }
  // the light of others doesn't cover the cells under the fingers
  for (byte i = 0; i < MAX_TOUCH_ANIMATIONS; ++i) {
    TouchAnimation& a = touchAnimations[i];
    if (a.strength != 0 && isFollowingTouchAnimation(a.mode) && isTouchAnimationHeld(a)) {
      picture.strength[a.col][a.row] = a.strength;
      picture.color[a.col][a.row] = Split[getSplitOf(a.col)].colorPlayed;
    }
  }

  for (byte col = 1; col < NUMCOLS; ++col) {
    for (byte row = 0; row < NUMROWS; ++row) {
      byte strength = picture.strength[col][row];
      if (strength != 0 && picture.color[col][row] == TOUCH_ANIMATION_LIGHT) {
        showTouchAnimationLight(col, row, strength);
      }
      else if (strength != 0 || ledBuffered(LED_LAYER_TOUCHANIM, col, row) != 0) {
        showTouchAnimationCell(col, row, picture.color[col][row], strength);
      }
    }
  }
}
