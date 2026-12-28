#!/usr/bin/env python3
# Copyright 2026 Roger Linn Design (https://www.rogerlinndesign.com)
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
"""Makes videos of the sleep animations and of those around a touch, played by the firmware's own
code on the desktop.

    tools/render_animations.py [NAME ...]     store, christmas, clouds, touches or following
                                              (the ones that stay with a finger), all without a name
        --model 200|128   --out FOLDER (build/animations)
        --seconds N   --from N            for the sleep animations

Needs Go and a C++ compiler as the desktop tests do, ffmpeg, and Python's Pillow. The firmware is
built in a copy under build/, so the sketch isn't touched. The glow is drawn, so judge shapes, colors
and movement by it, and brightness on an instrument."""
import argparse, os, shutil, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
TYPES = {'store': 'animationStore', 'christmas': 'animationChristmas', 'clouds': 'animationClouds'}
TOUCHES = ['Crosses', 'Circles', 'Squares', 'Diamonds', 'Stars', 'Sparkles', 'Curtains', 'Blinds', 'Targets', 'Up', 'Down', 'Left', 'Right', 'Orbits', 'Trail', 'Glow', 'Ripple']
FOLLOWING = ['Trail', 'Glow', 'Ripple']
SECONDS = {'store': 64, 'christmas': 30, 'clouds': 20, 'touches': 4 * len(TOUCHES), 'following': 12 * len(FOLLOWING)}
FPS = 30
CELL = 40

RECORDER = r'''
static FILE* recorded;
static long recordedFrame, recordedFirst, recordedLast;
TEST(record_animation) {
  linn::reset(%(model)d);
  srand(3);
  Device.sleepAnimationType = %(type)s;
  recorded = fopen("%(file)s", "wb");
  recordedFrame = recordedFirst = %(first)d;
  recordedLast = %(last)d;
  host::setMicrosPerRead(100);
  host::setSensorReadHook([] {
    if (!animationActive || (long)millis() * %(fps)d < recordedFrame * 1000) return;
    for (byte row = 0; row < NUMROWS; ++row) {
      for (byte col = 0; col < NUMCOLS; ++col) {
        uint16_t rgb = getLedRgb(col, row, LED_LAYER_COMBINED);
        fwrite(&rgb, 2, 1, recorded);
      }
    }
    if (++recordedFrame >= recordedLast) stopAnimation = true;
  });
  setupDone = true;
  playSleepAnimation();
  setupDone = false;
  host::setSensorReadHook(nullptr);
  host::setMicrosPerRead(1);
  fclose(recorded);
}
'''

# each choice for four seconds: a soft touch that's let go, then a hard one that's held a while
TOUCH_RECORDER = r'''
TEST(record_animation) {
  FILE* recorded = fopen("%(file)s", "wb");
  for (byte mode = playedCrosses; mode <= playedRipple; ++mode) {
    linn::reset(%(model)d);
    Split[LEFT].playedTouchMode = Split[RIGHT].playedTouchMode = mode;
    setDisplayMode(displayNormal);
    updateDisplay();
    for (int frame = 0; frame < 4 * %(fps)d; ++frame) {
      byte second = frame / %(fps)d;
      byte col = second < 2 ? NUMCOLS / 4 : 2 * NUMCOLS / 3;
      byte row = second < 2 ? 2 : 4;
      if (frame == 5 || frame == 2 * %(fps)d) {
        linn::select(col, row);
        sensorCell->touched = touchedCell;
        sensorCell->velocity = second < 2 ? 30 : 120;
        sensorCell->pressureZ = second < 2 ? 200 : 900;
        sensorCell->lastTouch = millis();
        startTouchAnimation(col, row, calcTouchAnimationSpeed(mode, sensorCell->velocity));
      }
      if (frame == %(fps)d || frame == 7 * %(fps)d / 2) cell(col, row).touched = untouchedCell;
      host::advanceMicros(1000000 / %(fps)d);
      performAdvanceTouchAnimations(millis());
      prevTouchAnimTimerCount = millis();
      for (byte r = 0; r < NUMROWS; ++r) {
        for (byte c = 0; c < NUMCOLS; ++c) {
          uint16_t rgb = getLedRgb(c, r, LED_LAYER_COMBINED);
          fwrite(&rgb, 2, 1, recorded);
        }
      }
    }
  }
  fclose(recorded);
}
'''

# each for twelve seconds: soft and hard notes, one held with the pressure going up and down, a slide
# there and back, and a chord with a slide over it
FOLLOWING_RECORDER = r'''
static void followTouch(byte col, byte row, byte velocity, byte mode) {
  linn::select(col, row);
  sensorCell->touched = touchedCell;
  sensorCell->velocity = velocity;
  sensorCell->pressureZ = velocity * 8;
  sensorCell->lastTouch = millis();
  sensorCell->note = 60;
  startTouchAnimation(col, row, calcTouchAnimationSpeed(mode, velocity));
}
static void followLetGo(byte col, byte row) { cell(col, row).touched = untouchedCell; cell(col, row).note = -1; }
static void followSlide(byte from, byte to, byte row) {
  cell(to, row).touched = touchedCell;
  cell(to, row).velocity = cell(from, row).velocity;
  cell(to, row).pressureZ = cell(from, row).pressureZ;
  cell(to, row).lastTouch = cell(from, row).lastTouch;
  cell(to, row).note = 60;
  slideTouchAnimation(from, to, row);
  followLetGo(from, row);
}
TEST(record_animation) {
  FILE* recorded = fopen("%(file)s", "wb");
  for (byte mode = playedTrail; mode <= playedRipple; ++mode) {
    linn::reset(%(model)d);
    Split[LEFT].playedTouchMode = Split[RIGHT].playedTouchMode = mode;
    setDisplayMode(displayNormal);
    updateDisplay();
    byte left = 3, right = min(NUMCOLS - 3, 18), middle = NUMCOLS / 2;
    byte at = left;
    for (int frame = 0; frame < 12 * %(fps)d; ++frame) {
      if (frame == 6) followTouch(middle - 4, 2, 20, mode);
      if (frame == 18) followLetGo(middle - 4, 2);
      if (frame == 30) followTouch(middle + 3, 5, 70, mode);
      if (frame == 42) followLetGo(middle + 3, 5);
      if (frame == 54) followTouch(middle, 3, 127, mode);
      if (frame == 66) followLetGo(middle, 3);
      if (frame == 90) followTouch(middle, 4, 60, mode);
      if (frame >= 90 && frame < 165) cell(middle, 4).pressureZ = 508 - 500 * cos((frame - 90) * 2 * 3.14159f / 37);
      if (frame == 165) followLetGo(middle, 4);
      if (frame == 180) followTouch(at = left, 3, 100, mode);
      if (frame > 185 && frame < 270 && frame %% 3 == 0) {
        byte next = frame < 230 ? min(at + 1, right) : max(at - 1, left);
        if (next != at) followSlide(at, next, 3);
        at = next;
      }
      if (frame == 275) followLetGo(at, 3);
      if (frame == 290) { followTouch(4, 1, 90, mode); followTouch(6, 2, 90, mode); followTouch(7, 0, 90, mode); followTouch(at = 6, 5, 110, mode); }
      if (frame > 300 && frame < 340 && frame %% 5 == 0 && at < right) { followSlide(at, at + 1, 5); ++at; }
      if (frame == 342) { followLetGo(4, 1); followLetGo(6, 2); followLetGo(7, 0); followLetGo(at, 5); }
      host::advanceMicros(1000000 / %(fps)d);
      performAdvanceTouchAnimations(millis());
      prevTouchAnimTimerCount = millis();
      for (byte r = 0; r < NUMROWS; ++r) {
        for (byte c = 0; c < NUMCOLS; ++c) {
          uint16_t rgb = getLedRgb(c, r, LED_LAYER_COMBINED);
          fwrite(&rgb, 2, 1, recorded);
        }
      }
    }
  }
  fclose(recorded);
}
'''

def record(copy, name, model, first, seconds):
    data = f'{copy}/{name}-{model}.rgb'
    with open(copy + '/tests/test_record_animation.cpp', 'w') as f:
        f.write((RECORDER if name in TYPES else FOLLOWING_RECORDER if name == 'following' else TOUCH_RECORDER) % {'model': model, 'type': TYPES.get(name), 'file': data, 'fps': FPS,
                            'first': first * FPS, 'last': (first + seconds) * FPS})
    run = subprocess.run(['go', 'run', './tools/linnstrument', 'test', 'record_animation'], cwd=copy, capture_output=True, text=True)
    if run.returncode:
        sys.exit(run.stdout + run.stderr)
    return data

def film(data, cols, out, titles=()):
    size = (cols * CELL, 8 * CELL + (40 if titles else 0))
    font = ImageFont.load_default(24) if titles else None
    pads = Image.new('RGB', size, (22, 22, 23))
    draw = ImageDraw.Draw(pads)
    for col in range(cols):
        for row in range(8):
            draw.rounded_rectangle((col * CELL + 1, row * CELL + 1, (col + 1) * CELL - 2, (row + 1) * CELL - 2), 5, fill=(34, 34, 36))
    seen = [round(255 * (level / 15) ** (1 / 2.2)) for level in range(16)]
    ffmpeg = subprocess.Popen(['ffmpeg', '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', '%dx%d' % size,
                               '-r', str(FPS), '-i', '-', '-c:v', 'libx264', '-crf', '18', '-pix_fmt', 'yuv420p',
                               '-movflags', '+faststart', out], stdin=subprocess.PIPE)
    frames = open(data, 'rb').read()
    length = cols * 8 * 2
    for start in range(0, len(frames), length):
        lights = Image.new('RGB', size)
        draw = ImageDraw.Draw(lights)
        for i in range(cols * 8):
            rgb = int.from_bytes(frames[start + i * 2:start + i * 2 + 2], 'little')
            if rgb:
                x, y = i % cols * CELL, (7 - i // cols) * CELL
                draw.ellipse((x + 9, y + 9, x + CELL - 10, y + CELL - 10), fill=(seen[rgb >> 8 & 15], seen[rgb >> 4 & 15], seen[rgb & 15]))
        near, far = (lights.filter(ImageFilter.BoxBlur(radius)) for radius in (4, 11))
        picture = ImageChops.add(ImageChops.add(pads, near), far)
        if titles:
            title = titles[start * len(titles) // len(frames)]
            ImageDraw.Draw(picture).text((CELL + 4, 8 * CELL + 6), title, font=font, fill=(200, 200, 200))
        ffmpeg.stdin.write(picture.tobytes())
    ffmpeg.stdin.close()
    if ffmpeg.wait():
        raise RuntimeError('ffmpeg failed')
    return out

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('names', nargs='*', metavar='NAME', help='store, christmas, clouds, touches or following')
    parser.add_argument('--model', type=int, choices=(200, 128), default=200)
    parser.add_argument('--seconds', type=int)
    parser.add_argument('--from', type=int, default=0, dest='first')
    parser.add_argument('--out', default=ROOT + '/build/animations')
    options = parser.parse_args()
    names = options.names or list(SECONDS)
    for name in names:
        if name not in SECONDS:
            parser.error(name + ' is not store, christmas, clouds, touches or following')
    copy = ROOT + '/build/render/linnstrument-firmware'
    shutil.rmtree(ROOT + '/build/render', ignore_errors=True)
    files = subprocess.run(['git', 'ls-files', '-co', '--exclude-standard'], cwd=ROOT, capture_output=True, text=True, check=True).stdout.split('\n')
    for file in files:
        if file and os.path.isfile(f'{ROOT}/{file}'):
            os.makedirs(os.path.dirname(f'{copy}/{file}'), exist_ok=True)
            shutil.copy2(f'{ROOT}/{file}', f'{copy}/{file}')
    os.makedirs(options.out, exist_ok=True)
    cols = 26 if options.model == 200 else 17
    recorded = [(name, record(copy, name, options.model, options.first, options.seconds or SECONDS[name])) for name in names]
    with ProcessPoolExecutor(3) as pool:
        for out in [pool.submit(film, data, cols, f'{options.out}/{name}-{options.model}.mp4', {'touches': TOUCHES, 'following': FOLLOWING}.get(name, ())) for name, data in recorded]:
            print(out.result())
