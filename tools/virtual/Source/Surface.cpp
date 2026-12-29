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
#include "Surface.h"
#include "SourceKey.h"

#include "Firmware/FirmwareBridge.h"
#include "LinnLookAndFeel.h"

namespace {

const char* const controlLabels[8] = {
  "GLOBAL\nSETTINGS", "SPLIT", "SWITCH 2", "SWITCH 1", "OCTAVE/\nTRANSPOSE", "VOLUME", "PRESET", "PER-SPLIT\nSETTINGS"
};

struct Light {
  juce::Colour colour;      // at full strength
  float strength;           // how bright it looks, from 0 to 1
};

using Levels = std::array<float, 3>;

// a light's red, green and blue as they're seen, the highest one 1
Levels seenLevels(int rgb, int highest) {
  auto seen = [highest](int level) { return std::pow((float) (level & 15) / (float) highest, 1.0f / 2.2f); };
  return { seen(rgb >> 8), seen(rgb >> 4), seen(rgb) };
}

int highestLevel(int rgb) { return juce::jmax(rgb >> 8 & 15, rgb >> 4 & 15, rgb & 15); }

Levels channels(juce::Colour colour) { return { (float) colour.getRed(), (float) colour.getGreen(), (float) colour.getBlue() }; }

// between the screen's colors for red, yellow, green, cyan, blue, magenta and white
Levels blended(const Levels& levels) {
  static const int corners[8] = { 0, 5, 3, 4, 1, 6, 2, 8 };
  Levels sum {};
  float total = 0;
  for (int corner = 1; corner < 8; ++corner) {
    float weight = 1;
    for (int i = 0; i < 3; ++i) weight *= (corner >> (2 - i) & 1) != 0 ? levels[(size_t) i] : 1 - levels[(size_t) i];
    auto colour = channels(Surface::ledColourFor(corners[corner]));
    for (size_t i = 0; i < 3; ++i) sum[i] += weight * colour[i];
    total += weight;
  }
  for (auto& channel : sum) channel /= total;
  return sum;
}

// Any light the instrument can show. The screen's colors for the palette aren't the exact mixes, so
// the lights around each one gradually turn into it: a jump would flicker in an animation.
Light mixLight(int rgb) {
  constexpr float reach = 0.25f;
  int highest = highestLevel(rgb);
  if (highest == 0) return { juce::Colours::black, 0 };
  auto levels = seenLevels(rgb, highest);
  auto colour = blended(levels);
  Levels change {};
  float brightest = 0, total = 0, closest = 0;
  for (int color = 1; firmware::paletteRgb(color) != 0 || color == 7; ++color) {
    int full = firmware::paletteRgb(color);
    if (full == 0) continue;
    auto there = seenLevels(full, highestLevel(full));
    float distance = std::hypot(levels[0] - there[0], levels[1] - there[1], levels[2] - there[2]);
    float close = 1 - distance / reach;
    if (close <= 0) continue;
    float weight = close / (distance + 1.0e-6f);
    auto wanted = channels(Surface::ledColourFor(color)), mixed = blended(there);
    for (size_t i = 0; i < 3; ++i) change[i] += weight * (wanted[i] - mixed[i]);
    brightest += weight * (float) (highestLevel(full) - 15);
    total += weight;
    closest = juce::jmax(closest, close);
  }
  float part = total > 0 ? closest / total : 0;
  auto channel = [&](size_t i) { return (juce::uint8) juce::roundToInt(juce::jlimit(0.0f, 255.0f, colour[i] + change[i] * part)); };
  return { juce::Colour(channel(0), channel(1), channel(2)), juce::jmin(1.0f, std::pow((float) highest / (15 + brightest * part), 1.0f / 2.2f)) };
}

const Light& mixedLight(int rgb) {
  static const auto lights = [] {
    std::vector<Light> all;
    for (int each = 0; each < 4096; ++each) all.push_back(mixLight(each));
    return all;
  }();
  return lights[(size_t) (rgb & 0xfff)];
}

// proportions of the instrument in pad widths, measured off the product photo
const float gapUnits = 0.08f;
const float woodUnits = 0.5f;
const float marginUnits = 0.85f;
const float labelUnits = 2.5f;
const float brandUnits = 2.4f;
const float switchWidthUnits = 0.78f;
const float switchHeightUnits = 0.42f;
// the silicone a mid grey and its grooves darker, as Roger Linn Design's pictures of the surface
// draw them, so that a white LED shows against an unlit pad
const juce::Colour plateGrey(0xff9d9d9a);
const char* const colourNames[18] = { "off", "red", "yellow", "green", "cyan", "blue", "magenta", "off", "white", "orange", "lime", "pink",
                                      "amber", "teal", "sky blue", "violet", "rose", "mint" };

// the control switches take the gutter, the plate holds the other columns
float widthUnits(int columns) {
  return labelUnits + (float) (columns - 1) + (float) (columns - 2) * gapUnits + brandUnits + 2 * marginUnits;
}

float heightUnits() {
  return 8 + 7 * gapUnits + 2 * marginUnits + 2 * woodUnits;
}

}

struct Surface::Moment {
  int columns = 0, screen = 0;
  int mainColor[2] = {};
  firmware::Instance::Faders faders[2];
  bool blink[firmware::focusPulse + 1] = {};
  std::vector<firmware::Led> leds;
  std::vector<std::optional<Engine::TouchView>> touches;
};

Surface::Surface(Engine& e) : engine(e) {
  setWantsKeyboardFocus(true);
  setTitle("Playing surface");
  setHelpText("Arrow keys move between the pads, Space or Return presses the pad or lets it go.");
  focusCell.col = 1;
  focusCell.row = 0;
  touches.press = [this](const Cell& c) {
    engine.press(c.col, c.row, c.xFraction, c.yFraction, c.pressure >= 0 ? engine.rawZForLevel(c.pressure) : 0);
    if (onPress) onPress(c.col, c.row);
  };
  touches.move = [this](const Cell& c) { engine.move(c.col, c.row, c.xFraction, c.yFraction, c.pressure >= 0 ? engine.rawZForLevel(c.pressure) : 0); };
  touches.release = [this](int col, int row) { engine.release(col, row); };
  touches.settle = [this](const Cell& c) { engine.move(c.col, c.row, c.xFraction, c.yFraction, -1); };
  touches.slide = [this](const Cell& from, const Cell& to) { return engine.slide(from.col, from.row, to.col, to.yFraction); };
  startTimerHz(Engine::refreshHz);
}

Surface::~Surface() {
  stopTimer();
}

float Surface::aspectRatio() const {
  return widthUnits(engine.firmware().columns()) / heightUnits();
}

void Surface::resized() {
  columns = engine.firmware().columns();
  layOut();
  // called on its own too, as a change of layout that keeps the bounds is, which the timer leaves
  repaint();
}

void Surface::layOut() {
  float wUnits = widthUnits(columns), hUnits = heightUnits();
  padSize = juce::jmin((float) getWidth() / wUnits, (float) getHeight() / hUnits);
  gap = padSize * gapUnits;
  float totalW = wUnits * padSize, totalH = hUnits * padSize;
  panel = juce::Rectangle<float>(((float) getWidth() - totalW) / 2, ((float) getHeight() - totalH) / 2, totalW, totalH);
  steel = panel.reduced(0, padSize * woodUnits);
  padsArea = juce::Rectangle<float>(panel.getX() + (labelUnits + marginUnits) * padSize, steel.getY() + marginUnits * padSize,
                                    (float) (columns - 1) * padSize + (float) (columns - 2) * gap, 8 * padSize + 7 * gap);
}

// column 0 is the small switch under its label in the gutter, the other columns are the pads
juce::Rectangle<float> Surface::padBounds(int col, int row) const {
  if (col == 0) {
    juce::Rectangle<float> label, sw;
    controlSlot(row, label, sw);
    return sw;
  }
  float top = padsArea.getBottom() - (float) (row + 1) * padSize - (float) row * gap;
  return { padsArea.getX() + (float) (col - 1) * (padSize + gap), top, padSize, padSize };
}

void Surface::controlSlot(int row, juce::Rectangle<float>& label, juce::Rectangle<float>& sw) const {
  float top = padsArea.getBottom() - (float) (row + 1) * padSize - (float) row * gap;
  float gutterCentre = steel.getX() + (marginUnits + labelUnits / 2) * padSize;
  sw = { gutterCentre - switchWidthUnits * padSize / 2, top + padSize * 0.52f, switchWidthUnits * padSize, switchHeightUnits * padSize };
  label = { sw.getCentreX() - labelUnits * padSize / 2, top, labelUnits * padSize, sw.getY() - top - padSize * 0.04f };
}

Surface::Cell Surface::cellAt(juce::Point<float> p) const {
  Cell c;
  juce::Rectangle<float> gutter(steel.getX(), padsArea.getY(), padsArea.getX() - steel.getX(), padsArea.getHeight());
  if (!padsArea.contains(p) && !gutter.contains(p)) return c;
  float yFromTop = (p.y - padsArea.getY()) / (padSize + gap);
  c.col = gutter.contains(p) ? 0 : juce::jlimit(1, columns - 1, 1 + (int) ((p.x - padsArea.getX()) / (padSize + gap)));
  c.row = juce::jlimit(0, 7, 7 - (int) yFromTop);
  auto pad = padBounds(c.col, c.row);
  c.xFraction = juce::jlimit(0.0f, 1.0f, (p.x - pad.getX()) / pad.getWidth());
  c.yFraction = juce::jlimit(0.0f, 1.0f, 1.0f - (p.y - pad.getY()) / pad.getHeight());
  return c;
}

juce::Font Surface::labelFontOfHeight(float height) {
  return LinnLookAndFeel::boldFont(height).withExtraKerningFactor(0.04f);
}

juce::Colour Surface::switchInk() {
  return juce::Colour(0xff111111);
}

bool Surface::ledLit(const firmware::Led& led) {
  return led.color != 0 && led.color != 7;
}

float Surface::ledStrength(const firmware::Led& led) {
  return led.mixed ? mixedLight(led.rgb).strength : 1.0f;
}

juce::Colour Surface::ledColourFor(const firmware::Led& led) {
  return led.mixed ? mixedLight(led.rgb).colour : ledColourFor(led.color);
}

juce::Colour Surface::ledColourFor(int color) {
  switch (color) {
    case 1: return juce::Colour(0xffff4a3d);
    case 2: return juce::Colour(0xffffd23a);
    case 3: return juce::Colour(0xff58e07a);
    case 4: return juce::Colour(0xff5fe3f0);
    case 5: return juce::Colour(0xff4f8cff);
    case 6: return juce::Colour(0xffff5cf0);
    case 8: return juce::Colour(0xfff4f7ff);
    case 9: return juce::Colour(0xffff9a2e);
    case 10: return juce::Colour(0xffb8f04a);
    case 11: return juce::Colour(0xffff7ac2);
    case 12: return juce::Colour(0xffffb52e);
    case 13: return juce::Colour(0xff3fd0b0);
    case 14: return juce::Colour(0xff7cc4ff);
    case 15: return juce::Colour(0xffa56bff);
    case 16: return juce::Colour(0xffff5c8a);
    case 17: return juce::Colour(0xff9af5c8);
  }
  return juce::Colours::transparentBlack;
}

// a repaint of a part cuts through the pads at its edge, so it draws the moment that asked for it: a
// newer light would show in only a strip of its pad until the next one
void Surface::paint(juce::Graphics& g) {
  if (kept != nullptr && kept->columns == columns && cutsPads(g)) painted = kept.get();
  paintBehind(g);
  paintPads(g);
  paintInFront(g);
  paintFingertips(g);
  painted = nullptr;
}

// whether it paints some of the pads or of the switches and not all of them whole, each apart as a
// subclass may paint them apart
bool Surface::cutsPads(juce::Graphics& g) const {
  auto clip = g.getClipBounds().toFloat();
  auto cuts = [&](int from, int to) {
    bool some = false, all = true;
    for (int col = from; col < to; ++col)
      for (int row = 0; row < 8; ++row)
        if (auto pad = padBounds(col, row); !pad.isEmpty()) {
          some = some || clip.reduced(1).intersects(pad);
          all = all && clip.contains(pad);
        }
    return some && !all;
  };
  return cuts(0, 1) || cuts(1, columns);
}

// each touch's fingertip, over everything drawn on the pads, within the dark face as the pads are
void Surface::paintFingertips(juce::Graphics& g) {
  float radius = padCorner();
  for (int col = 0; col < columns; ++col) {
    juce::Graphics::ScopedSaveState state(g);
    if (col > 0 && dark) {
      juce::Path face;
      face.addRoundedRectangle(padsArea.expanded(gap * 0.45f), padSize * 0.07f);
      g.reduceClipRegion(face);
    }
    for (int row = 0; row < 8; ++row) {
      auto pad = padBounds(col, row);
      Engine::TouchView touch;
      if (pad.isEmpty() || (col > 0 && hidden && hidden(col, row))) continue;
      if (painted != nullptr) {
        auto& then = painted->touches[(size_t) (col * 8 + row)];
        if (!then) continue;
        touch = *then;
      }
      else if (!engine.touchAt(col, row, touch)) continue;
      float rounding = col == 0 ? switchCorner() : radius;
      g.setColour(juce::Colour(0x99000000));
      g.drawRoundedRectangle(pad.reduced(2.0f), rounding * 0.8f, 2.0f);
      // the fingertip, flattening as it presses harder
      float r = padSize * (0.11f + 0.16f * touch.pressure);
      float cx = pad.getX() + touch.xFraction * pad.getWidth(), cy = pad.getBottom() - touch.yFraction * pad.getHeight();
      juce::ColourGradient tip(juce::Colour(0xbf000000), cx, cy, juce::Colour(0x00000000), cx + r, cy, true);
      tip.addColour(0.6, juce::Colour(0x8c000000));
      g.setGradientFill(tip);
      g.fillEllipse(cx - r, cy - r, 2 * r, 2 * r);
    }
  }
}

void Surface::paintBehind(juce::Graphics& g) {
  paintCase(g);
}

void Surface::paintInFront(juce::Graphics& g) {
  paintBrand(g);
  if (headingsOn) paintHeadings(g);
}

const std::vector<Surface::Heading>& Surface::headings() {
  using P = Place;
  static const std::vector<Heading> all {
    { "MIDI MODE", 1, 1, P::above }, { "VIEW", 2, 2, P::above }, { "MIDI CHANNELS", 3, 6, P::above }, { "BEND RANGE", 7, 7, P::above },
    { "PITCH/X", 8, 8, P::above }, { "TIMBRE/Y", 9, 9, P::above }, { "LOUDNESS/Z", 10, 10, P::above }, { "COLOR", 11, 11, P::above },
    { "LOW ROW", 12, 13, P::above }, { "SPECIAL", 14, 14, P::above }, { "SELECT SPLIT", 15, 16, P::above },
    { "SEQUENCER", 20, 25, P::above, 200 },
    { "VIEW", 1, 1, P::below }, { "NOTE LIGHTS ON/OFF", 2, 4, P::below }, { "ROW OFFSET", 5, 6, P::below }, { "SELECT SW", 7, 7, P::below },
    { "ASSIGN SWITCH", 8, 9, P::below }, { "VELOCITY SENS", 10, 10, P::below }, { "PRESSURE SENS", 11, 11, P::below },
    { "ARPEGGIATOR", 12, 14, P::below }, { "POWER/MIDI", 15, 15, P::below }, { "ACTIONS", 16, 16, P::below },
    { "SEQUENCER", 0, 3, P::right, 200 },
  };
  return all;
}

std::vector<Surface::Heading> Surface::headingsPrinted() const {
  int model = columns == 17 ? 128 : 200;
  std::vector<Heading> printed;
  for (auto& h : headings())
    if (h.model == 0 || h.model == model) printed.push_back(h);
  return printed;
}

void Surface::setHeadingsShown(bool shown) {
  if (shown == headingsOn) return;
  headingsOn = shown;
  repaint();
}

namespace {
// the headings' type, and a lane of it on its side
float headingHeight(float padSize) { return juce::jlimit(6.0f, 11.0f, padSize * 0.2f); }
float laneWidth(float padSize) { return headingHeight(padSize) * 1.6f; }
}

juce::Rectangle<float> Surface::headingArea(const Heading& heading) const {
  float rule = gap * 2.5f;
  if (heading.place == Place::right) {
    auto low = padBounds(1, heading.from), high = padBounds(1, heading.to);
    return { padsArea.getRight() + rule + gap, high.getY(), laneWidth(padSize), low.getBottom() - high.getY() };
  }
  auto first = padBounds(heading.from, 0), last = padBounds(heading.to, 0);
  float x = first.getX() - gap / 2, w = last.getRight() + gap / 2 - x;
  if (heading.place == Place::above) return { x, steel.getY() + gap, w, padsArea.getY() - rule - steel.getY() - 2 * gap };
  float y = padsArea.getBottom() + rule + gap;
  return { x, y, w, steel.getBottom() - gap - y };
}

juce::Rectangle<float> Surface::brandArea() const {
  float left = padsArea.getRight() + gap;
  if (headingsOn)
    for (auto& h : headingsPrinted())
      if (h.place == Place::right) left = juce::jmax(left, headingArea(h).getRight() + gap);
  return { left, padsArea.getY(), steel.getRight() - left, padsArea.getHeight() };
}

// printed as the panel prints them: small capitals over a rule as wide as the columns, on two lines
// where a single column is too narrow for one, and sideways beside the rows, reading upwards
void Surface::paintHeadings(juce::Graphics& g) {
  g.setFont(labelFontOfHeight(headingHeight(padSize)));
  auto ink = juce::Colour(0xffe6e6e6);
  for (auto& heading : headingsPrinted()) {
    auto area = headingArea(heading);
    if (heading.place == Place::right) {
      float ruleX = padsArea.getRight() + gap * 2.5f;
      g.setColour(ink.withMultipliedAlpha(0.55f));
      g.fillRect(juce::Rectangle<float>(ruleX, area.getY() + gap, 1, area.getHeight() - 2 * gap));
      g.saveState();
      g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, area.getCentreX(), area.getCentreY()));
      auto turned = area.withSizeKeepingCentre(area.getHeight(), area.getWidth());
      g.setColour(ink);
      g.drawFittedText(heading.text, turned.toNearestInt(), juce::Justification::centred, 1, 0.8f);
      g.restoreState();
      continue;
    }
    float ruleY = heading.place == Place::above ? padsArea.getY() - gap * 2.5f : padsArea.getBottom() + gap * 2.5f;
    auto rule = area.withY(ruleY).withHeight(1).reduced(gap, 0);
    g.setColour(ink.withMultipliedAlpha(0.55f));
    g.fillRect(rule);
    g.setColour(ink);
    g.drawFittedText(heading.text, area.reduced(1, 0).toNearestInt(), heading.place == Place::above ? juce::Justification::centredBottom : juce::Justification::centredTop, 2, 0.8f);
  }
}

firmware::Led Surface::ledShown(int col, int row) const {
  return painted != nullptr ? painted->leds[(size_t) (col * 8 + row)] : engine.firmware().led(col, row);
}

bool Surface::lightOn(const firmware::Led& led) const {
  if (!ledLit(led)) return false;
  return painted != nullptr ? led.display <= firmware::focusPulse && painted->blink[led.display] : engine.firmware().pulseOn(led.display);
}

// the printed labels grow with the pads, as on the instrument
float Surface::switchLabelHeight() const {
  return juce::jlimit(7.0f, 13.0f, padSize * 0.27f);
}

const char* Surface::controlLabel(int row) {
  return controlLabels[row];
}

void Surface::paintCase(juce::Graphics& g) {
  float woodH = padSize * woodUnits;
  auto top = juce::Rectangle<float>(panel.getX(), panel.getY(), panel.getWidth(), woodH);
  auto bottom = juce::Rectangle<float>(panel.getX(), steel.getBottom(), panel.getWidth(), woodH);

  // cherry edges above and below the steel panel, lit from above
  juce::ColourGradient wood(juce::Colour(0xffd08048), 0, top.getY(), juce::Colour(0xff7a3d17), 0, top.getBottom(), false);
  wood.addColour(0.55, linn::cherry);
  g.setGradientFill(wood);
  g.fillRect(top);
  juce::ColourGradient woodBottom(juce::Colour(0xff8a4a1c), 0, bottom.getY(), juce::Colour(0xff5e2e10), 0, bottom.getBottom(), false);
  woodBottom.addColour(0.3, linn::cherry);
  g.setGradientFill(woodBottom);
  g.fillRect(bottom);

  juce::ColourGradient steelFill(juce::Colour(0xff181818), 0, steel.getY(), juce::Colour(0xff0d0d0d), 0, steel.getBottom(), false);
  g.setGradientFill(steelFill);
  g.fillRect(steel);
  g.setColour(juce::Colour(0xff2a2a2a));
  g.drawRect(steel, 1.0f);
  for (float sx : { steel.getX() + padSize * 0.35f, steel.getRight() - padSize * 0.35f }) {
    for (float sy : { steel.getY() + padSize * 0.35f, steel.getBottom() - padSize * 0.35f }) {
      g.setColour(juce::Colour(0xff0a0a0a));
      g.fillEllipse(sx - padSize * 0.11f, sy - padSize * 0.11f, padSize * 0.22f, padSize * 0.22f);
      g.setColour(juce::Colour(0xff3a3a3a));
      g.drawEllipse(sx - padSize * 0.11f, sy - padSize * 0.11f, padSize * 0.22f, padSize * 0.22f, 1.0f);
    }
  }

}

void Surface::setDarkMaterial(bool on) {
  if (on == dark) return;
  dark = on;
  repaint();
}

void Surface::paintDarkPad(juce::Graphics& g, juce::Rectangle<float> pad, float rounding, juce::Colour lit) {
  if (!lit.isOpaque()) {
    g.setGradientFill(juce::ColourGradient(darkPadTop, 0, pad.getY(), darkPadFoot, 0, pad.getBottom(), false));
    g.fillRoundedRectangle(pad, rounding);
  }
  if (!lit.isTransparent()) {
    // the LED under the silicone: a paler shade of its colour at the centre, as coloured silicone
    // lit from below shows it, its colour, fading into the dark; a dim one the same light, but fainter
    float reach = juce::jmax(pad.getWidth(), pad.getHeight()) * 0.72f, strength = lit.getFloatAlpha();
    auto colour = lit.withAlpha(1.0f), centre = colour.interpolatedWith(juce::Colours::white, 0.45f);
    juce::ColourGradient glow(centre, pad.getCentreX(), pad.getCentreY(), darkPadFoot, pad.getCentreX() + reach, pad.getCentreY(), true);
    glow.addColour(0.06, centre.interpolatedWith(colour, 0.25f));
    glow.addColour(0.3, colour);
    glow.addColour(0.72, colour.interpolatedWith(darkPadFoot, 0.55f));
    glow.multiplyOpacity(strength);
    g.setGradientFill(glow);
    g.fillRoundedRectangle(pad, rounding);
  }
  // the light along its top edge, as a raised pad catches it; its foot left to the pad's own shading
  g.setColour(juce::Colour(0x14ffffff));
  g.drawLine(pad.getX() + rounding, pad.getY() + 0.75f, pad.getRight() - rounding, pad.getY() + 0.75f, 1.0f);
}

void Surface::paintPads(juce::Graphics& g) {
  // the plate the pads are raised out of; in the dark material its rim around a dark face
  g.setColour(plateGrey);
  g.fillRoundedRectangle(padsArea.expanded(gap), padSize * 0.08f);
  if (dark) {
    g.setColour(darkFace);
    g.fillRoundedRectangle(padsArea.expanded(gap * 0.45f), padSize * 0.07f);
  }

  // the pads: grey plastic with the LED lighting the whole pad from below
  float radius = padCorner();
  // in the dark material, CC faders lit as far as their values reach, the cell a value ends in partly
  firmware::Instance::Faders faders[2];
  if (dark && (painted != nullptr ? painted->screen : (int) engine.firmware().screen()) == firmware::noScreen)
    for (int split = 0; split < 2; ++split) faders[split] = painted != nullptr ? painted->faders[split] : engine.firmware().ccFaders(split);
  auto faderOf = [&](int col, int row) {
    for (int split = 0; split < 2; ++split) {
      auto& f = faders[split];
      if (f.shown && f.length > 0 && col >= f.left && col <= f.left + f.length && f.values[row] >= 0) return split;
    }
    return -1;
  };
  for (int col = 0; col < columns; ++col) {
    // the pads, never the switches, within the dark face, so that one on its way in never crosses
    // the rim
    if (col == 1 && dark) {
      g.saveState();
      juce::Path face;
      face.addRoundedRectangle(padsArea.expanded(gap * 0.45f), padSize * 0.07f);
      g.reduceClipRegion(face);
    }
    for (int row = 0; row < 8; ++row) {
      auto pad = padBounds(col, row);
      if (pad.isEmpty()) continue;
      // none where what's drawn over the surface covers it anyway
      if (col > 0 && hidden && hidden(col, row)) continue;
      float rounding = col == 0 ? switchCorner() : radius;
      firmware::Led led = ledShown(col, row);
      bool lit = lightOn(led);
      float strength = ledStrength(led);
      juce::Colour colour = lit ? (led.mixed ? ledColourFor(led).withAlpha(strength) : ledColour(led.color)) : juce::Colours::transparentBlack;
      if (int split = col > 0 ? faderOf(col, row) : -1; split >= 0) {
        auto& f = faders[split];
        float level = (float) f.values[row] / 127.0f * (float) f.length;
        float part = juce::jlimit(0.0f, 1.0f, level - (float) (col - f.left) + 1);
        colour = part > 0 ? ledColour(painted != nullptr ? painted->mainColor[split] : engine.firmware().mainColor(split)).withMultipliedAlpha(part) : juce::Colours::transparentBlack;
      }

      if (dark) paintDarkPad(g, pad, rounding, colour);
      else {
      g.setColour(padGrey);
      g.fillRoundedRectangle(pad, rounding);
      }
      if (lit && !dark) {
        // the same light as the console's: white hot centre, the colour, fading into the grey
        juce::ColourGradient glow(padGrey.interpolatedWith(juce::Colours::white, strength), pad.getCentreX(), pad.getCentreY(),
                                  padGrey, pad.getCentreX() + padSize * 0.707f, pad.getCentreY(), true);
        auto light = padGrey.interpolatedWith(colour.withAlpha(1.0f), strength);
        glow.addColour(0.22, light);
        glow.addColour(0.6, light.interpolatedWith(padGrey, 0.45f));
        glow.addColour(0.85, padGrey);
        g.setGradientFill(glow);
        g.fillRoundedRectangle(pad, rounding);
      }
      if (!dark) {
        g.setColour(juce::Colour(0x4cffffff));
        g.drawLine(pad.getX() + rounding, pad.getBottom() - 0.5f, pad.getRight() - rounding, pad.getBottom() - 0.5f, 1.0f);
      }
      if (col == 0 && !dark) {
        g.setColour(juce::Colour(0x2e000000));
        g.drawRoundedRectangle(pad.reduced(0.5f), rounding, 1.0f);
      }

    }
  }
  // each fader's value marked where it ends, the pad's height, from a pad of its row that shows
  for (int split = 0; split < 2; ++split) {
    auto& f = faders[split];
    if (!f.shown || f.length <= 0) continue;
    for (int row = 0; row < 8; ++row) {
      if (f.values[row] < 0) continue;
      float level = (float) f.values[row] / 127.0f * (float) f.length;
      for (int col = f.left; col <= f.left + f.length; ++col) {
        auto pad = padBounds(col, row);
        if (pad.isEmpty()) continue;
        float x = pad.getCentreX() + (level - (float) (col - f.left)) * (padSize + gap);
        g.setColour(juce::Colours::white);
        g.fillRoundedRectangle(juce::Rectangle<float>(juce::jmax(2.0f, padSize * 0.06f), pad.getHeight()).withCentre({ x, pad.getCentreY() }), 1.0f);
        break;
      }
    }
  }
  if (dark && columns > 1) g.restoreState();
  if (showsFocusRing() && focusCell.valid() && focusCell.col < columns && !padBounds(focusCell.col, focusCell.row).isEmpty()) {
    g.setColour(linn::accent);
    g.drawRoundedRectangle(padBounds(focusCell.col, focusCell.row).expanded(1.5f), (focusCell.col == 0 ? switchCorner() : radius) * 1.2f, 3.0f);
  }

  // the printed label of each control switch, above it or, where the surface has it so, on it
  bool onSwitches = labelsOnSwitches();
  g.setFont(labelFontOfHeight(switchLabelHeight()));
  auto printed = onSwitches ? switchInk() : juce::Colour(0xffe6e6e6);
  for (int row = 0; row < 8; ++row) {
    auto ink = printed;
    juce::Rectangle<float> label, sw;
    controlSlot(row, label, sw);
    if (sw.isEmpty()) continue;
    // on the dark material light on an unlit switch, dark on its light
    if (dark && onSwitches) {
      auto led = ledShown(0, row);
      bool on = lightOn(led);
      ink = on ? switchInk() : juce::Colour(0xffe6e5e1);
    }
    g.setColour(ink);
    auto value = switchValue(row);
    if (value.isEmpty()) {
      g.drawFittedText(switchLabel(row), label.toNearestInt(), onSwitches ? juce::Justification::centred : juce::Justification::centredBottom, 2, 1.0f);
      continue;
    }
    // the label and its value as one block, the value lighter, smaller and dimmer
    auto name = switchLabel(row);
    float height = switchLabelHeight(), valueHeight = height * 0.85f, lines = name.containsChar('\n') ? 2.0f : 1.0f;
    float block = 1.1f * (height * lines + valueHeight);
    float top = onSwitches ? label.getCentreY() - block / 2 : label.getBottom() - block;
    g.drawFittedText(name, label.withY(top).withHeight(1.1f * height * lines).toNearestInt(), juce::Justification::centred, 2, 1.0f);
    g.setFont(juce::Font(juce::FontOptions(valueHeight)).withExtraKerningFactor(0.04f));
    g.setColour(ink.withMultipliedAlpha(0.7f));
    g.drawFittedText(value, label.withY(top + 1.1f * height * lines).withHeight(1.1f * valueHeight).toNearestInt(), juce::Justification::centred, 1, 1.0f);
    g.setFont(labelFontOfHeight(height));
  }
}

juce::Image Surface::nameplate(int model) {
  static juce::Image plate128 = juce::ImageCache::getFromMemory(BinaryData::Nameplate128_png, BinaryData::Nameplate128_pngSize);
  static juce::Image plate200 = juce::ImageCache::getFromMemory(BinaryData::Nameplate200_png, BinaryData::Nameplate200_pngSize);
  return model == 128 ? plate128 : plate200;
}

juce::Image Surface::name(int model) {
  static juce::Image alone128 = juce::ImageCache::getFromMemory(BinaryData::Name128_png, BinaryData::Name128_pngSize);
  static juce::Image alone200 = juce::ImageCache::getFromMemory(BinaryData::Name200_png, BinaryData::Name200_pngSize);
  return model == 128 ? alone128 : alone200;
}

void Surface::paintBrand(juce::Graphics& g) {
  // the name, its rule and its line as the panel prints them, sideways at the right end, as long
  // as the plate allows
  g.saveState();
  auto area = nameplateArea();
  g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, area.getCentreX(), area.getCentreY()));
  g.setColour(nameplateGrey);
  g.drawImage(nameplate(columns == 17 ? 128 : 200), area.withSizeKeepingCentre(area.getHeight(), area.getWidth()), juce::RectanglePlacement::stretchToFit, true);
  g.restoreState();
}

juce::Rectangle<float> Surface::nameplateArea() const {
  auto brand = brandArea();
  auto plate = nameplate(columns == 17 ? 128 : 200);
  float scale = juce::jmin(brand.getHeight() * 0.9f / (float) plate.getWidth(), brand.getWidth() * 0.85f / (float) plate.getHeight());
  return brand.withSizeKeepingCentre((float) plate.getHeight() * scale, (float) plate.getWidth() * scale);
}

Surface::Moment Surface::look() const {
  auto& f = engine.firmware();
  Moment now;
  now.columns = columns;
  now.screen = (int) f.screen();
  for (int split = 0; split < 2; ++split) {
    now.mainColor[split] = f.mainColor(split);
    now.faders[split] = f.ccFaders(split);
  }
  for (int display = 0; display <= firmware::focusPulse; ++display) now.blink[display] = f.pulseOn(display);
  now.leds.reserve(8 * (size_t) columns);
  now.touches.reserve(8 * (size_t) columns);
  for (int col = 0; col < columns; ++col)
    for (int row = 0; row < 8; ++row) {
      now.leds.push_back(f.led(col, row));
      Engine::TouchView touch;
      now.touches.push_back(engine.touchAt(col, row, touch) ? std::make_optional(touch) : std::nullopt);
    }
  return now;
}

std::vector<uint32_t> Surface::shownState() const { return stateOf(look()); }

std::vector<uint32_t> Surface::stateOf(const Moment& moment) const {
  std::vector<uint32_t> state;
  state.reserve(2 * 8 * (size_t) columns + 64);
  state.push_back((uint32_t) columns);
  state.push_back((uint32_t) moment.screen);
  for (int split = 0; split < 2; ++split) {
    state.push_back((uint32_t) moment.mainColor[split]);
    auto& faders = moment.faders[split];
    state.push_back((uint32_t) (faders.shown ? 1 : 0) | (uint32_t) (faders.left << 8) | (uint32_t) (faders.length << 16));
    for (int value : faders.values) state.push_back((uint32_t) value);
  }
  for (int col = 0; col < columns; ++col) {
    for (int row = 0; row < 8; ++row) {
      auto& led = moment.leds[(size_t) (col * 8 + row)];
      bool lit = ledLit(led) && led.display <= firmware::focusPulse && moment.blink[led.display];
      state.push_back((uint32_t) led.color | (uint32_t) (lit ? 0x100 : 0) | (uint32_t) led.rgb << 16);
      if (auto& touch = moment.touches[(size_t) (col * 8 + row)])
        state.push_back(0x80000000u | (uint32_t) (touch->xFraction * 1023) | (uint32_t) (touch->yFraction * 1023) << 10 | (uint32_t) (touch->pressure * 1023) << 20);
      else state.push_back(0);
    }
  }
  for (int row = 0; row < 8; ++row) state.push_back((uint32_t) (switchLabel(row) + "\n" + switchValue(row)).hashCode());
  return state;
}

// a column of pads at once, as what's drawn over a pad may follow the lights of others in its column
juce::RectangleList<int> Surface::changedArea(const std::vector<uint32_t>& before, const std::vector<uint32_t>& now) const {
  juce::RectangleList<int> area;
  int shown = now.empty() ? 0 : (int) now[0];
  size_t cells = 2 * 8 * (size_t) shown, first = now.size() - cells - 8;
  if (before.size() != now.size() || shown != columns || now.size() < cells + 10 || !std::equal(now.begin(), now.begin() + (long) first, before.begin())) {
    area.add(getLocalBounds());
    return area;
  }
  // the focus ring reaches past its pad, anything else stays short of the pads beside it
  auto ring = [this](int col) { return col == focusCell.col && showsFocusRing() ? 3.0f : juce::jlimit(0.0f, 3.0f, gap - 1); };
  auto columnOf = [this](int col) {
    juce::Rectangle<float> pads;
    for (int r = 0; r < 8 && col >= 0 && col < columns; ++r)
      if (!outOfSight(col, r)) pads = pads.getUnion(padBounds(col, r));
    return pads;
  };
  // a touch's fingertip, which can reach past its pad
  auto tip = [this](int col, int row, uint32_t touch) {
    auto pad = padBounds(col, row);
    if (touch == 0 || pad.isEmpty()) return juce::Rectangle<float>();
    float r = padSize * (0.11f + 0.16f * (float) (touch >> 20 & 1023) / 1023.0f) + 1;
    return juce::Rectangle<float>(2 * r, 2 * r).withCentre({ pad.getX() + pad.getWidth() * (float) (touch & 1023) / 1023.0f,
                                                             pad.getBottom() - pad.getHeight() * (float) (touch >> 10 & 1023) / 1023.0f });
  };
  auto switchArea = [this](int row) {
    juce::Rectangle<float> label, sw;
    controlSlot(row, label, sw);
    return padBounds(0, row).getUnion(label).getUnion(sw);
  };
  // with the pads and the switches it reaches into beside a column whole or not at all: it may be
  // painted only once the lights have moved on, and part of a pad would then show another light than
  // the rest
  auto addWhole = [&](juce::Rectangle<float> reached, int col) {
    area.add(reached.getSmallestIntegerContainer());
    for (int beside : { col - 1, col + 1 })
      if (auto pads = columnOf(beside); reached.intersects(pads)) area.add(pads.expanded(ring(beside)).getSmallestIntegerContainer());
    for (int r = 0; r < 8 && col == 0; ++r)
      if (reached.intersects(padBounds(0, r))) area.add(padBounds(0, r).expanded(ring(0)).getSmallestIntegerContainer());
  };
  for (int col = 0; col < columns; ++col)
    for (int row = 0; row < 8; ++row) {
      size_t at = first + 2 * (size_t) (col * 8 + row);
      if (now[at] == before[at] && now[at + 1] == before[at + 1]) continue;
      juce::Rectangle<float> changed;
      if (col == 0) changed = switchArea(row);
      else changed = columnOf(col);
      if (changed.isEmpty()) continue;
      changed = changed.expanded(ring(col));
      if (now[at + 1] != before[at + 1]) changed = changed.getUnion(tip(col, row, before[at + 1])).getUnion(tip(col, row, now[at + 1]));
      addWhole(changed, col);
    }
  for (int row = 0; row < 8; ++row)
    if (now[first + cells + (size_t) row] != before[first + cells + (size_t) row])
      addWhole(switchArea(row).expanded(ring(0)), 0);
  return area;
}

juce::RectangleList<int> Surface::repaintIfChanged() {
  kept = std::make_unique<Moment>(look());
  auto state = stateOf(*kept);
  auto area = changedArea(lastShown, state);
  for (auto& r : area) repaint(r);
  lastShown = std::move(state);
  return area;
}

void Surface::timerCallback() {
  repaintIfChanged();
}

// a pen reports its force as a fraction of the most it can measure, several times a firm press, so
// half of that is full pressure
static constexpr float penGain = 2.0f;

// a pen's own pressure, where the system reports a pen with one; a finger, a mouse and a trackpad,
// whose click can report a pressure too, press as the pressure set
static float penPressure(const juce::MouseEvent& e) {
  return e.source.isPen() && e.isPressureValid() ? e.pressure * penGain : -1.0f;
}

void Surface::mouseDown(const juce::MouseEvent& e) {
  grabKeyboardFocus();
  if (showsFocusRing()) repaint();
  keyboardNavigating = false;
  Cell c = cellAt(e.position);
  if (!c.valid()) return;
  c.pressure = penPressure(e);
  focusCell = c;
  // the keyboard's own press is at the pressure set, whatever touch last moved the focus
  focusCell.pressure = -1;
  touches.down(sourceKey(e), c, e.mods.isShiftDown() || e.mods.isRightButtonDown());
}

void Surface::mouseDrag(const juce::MouseEvent& e) {
  Cell c = cellAt(e.position);
  c.pressure = penPressure(e);
  if (c.valid()) touches.drag(sourceKey(e), c);
}

void Surface::mouseUp(const juce::MouseEvent& e) {
  touches.up(sourceKey(e));
}

void Surface::moveFocus(int dCol, int dRow) {
  focusCell.col = juce::jlimit(0, columns - 1, focusCell.col + dCol);
  focusCell.row = juce::jlimit(0, 7, focusCell.row + dRow);
  focusCell.xFraction = focusCell.yFraction = 0.5f;
  focusMoved(focusCell);
  if (auto* handler = getAccessibilityHandler()) handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
  repaint();
}

// the keyboard holds a touch until the same key lets it go again, like a shift-click
void Surface::toggleFocusedCell() {
  if (!focusCell.valid()) return;
  Cell centre = focusCell;
  centre.xFraction = centre.yFraction = 0.5f;
  touches.toggle(centre);
  if (auto* handler = getAccessibilityHandler()) handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

bool Surface::keyPressed(const juce::KeyPress& key) {
  if (key == juce::KeyPress::leftKey) moveFocus(-1, 0);
  else if (key == juce::KeyPress::rightKey) moveFocus(1, 0);
  else if (key == juce::KeyPress::upKey) moveFocus(0, 1);
  else if (key == juce::KeyPress::downKey) moveFocus(0, -1);
  else if (key == juce::KeyPress::homeKey) moveFocus(-columns, 0);
  else if (key == juce::KeyPress::endKey) moveFocus(columns, 0);
  else if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey) toggleFocusedCell();
  else return false;
  keyboardNavigating = true;
  repaint();
  return true;
}

void Surface::focusGained(FocusChangeType) {
  repaint();
}

void Surface::focusLost(FocusChangeType) {
  repaint();
}

juce::String Surface::describeFocusedCell() const {
  if (!focusCell.valid()) return {};
  firmware::Led led = engine.firmware().led(focusCell.col, focusCell.row);
  juce::String text = "Column " + juce::String(focusCell.col) + ", row " + juce::String(focusCell.row) + ", " + colourNames[juce::jlimit(0, 17, (int) led.color)];
  if (touches.isLatched(focusCell.col, focusCell.row)) text += ", held";
  else if (engine.isTouched(focusCell.col, focusCell.row)) text += ", pressed";
  return text;
}

std::unique_ptr<juce::AccessibilityHandler> Surface::createAccessibilityHandler() {
  struct FocusedCellValue : public juce::AccessibilityValueInterface {
    explicit FocusedCellValue(Surface& s) : surface(s) {}
    bool isReadOnly() const override { return true; }
    double getCurrentValue() const override { return 0; }
    juce::String getCurrentValueAsString() const override { return surface.describeFocusedCell(); }
    void setValue(double) override {}
    void setValueAsString(const juce::String&) override {}
    AccessibleValueRange getRange() const override { return {}; }
    Surface& surface;
  };
  return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::group,
                                                      juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] { toggleFocusedCell(); }),
                                                      juce::AccessibilityHandler::Interfaces { std::make_unique<FocusedCellValue>(*this) });
}
