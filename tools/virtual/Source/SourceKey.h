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
#pragma once

#include <JuceHeader.h>

// which finger, pen or mouse an event is from: JUCE numbers each finger and gives the pen and the
// mouse 0 each, so they're told apart by their kind too
inline int sourceKey(const juce::MouseEvent& e) {
  return e.source.getIndex() + (e.source.isTouch() ? 0 : e.source.isPen() ? 1000 : 2000);
}
