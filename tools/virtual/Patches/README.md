# JUCE patches

The Virtual LinnStrument builds against JUCE 9.0.6 (`JUCE_VERSION_TAG` in `CMakeLists.txt`), fetched
by CMake or taken from `JUCE_PATH`, with the local changes kept as patch files in this folder.
Configuring applies every patch here to that JUCE, leaves a patch that's already applied as it is,
and stops when one doesn't apply.

- **`juce_coremidi-multi-group-endpoints-as-midi-1.patch`**: CoreMIDI describes some devices as
  MIDI 2.0 with a single endpoint that spans several groups and no endpoint for a group alone. The
  network session of macOS is one: its endpoint can send groupless messages and has four groups
  active. JUCE takes such a device as a UMP device and lists a MIDI 1.0 port for each group that
  has an endpoint of its own, which here is none. While a network session is on, JUCE then lists
  no MIDI ports at all, so the app's own port and every other one go missing from
  `MidiInput::getAvailableDevices()` and `MidiOutput::getAvailableDevices()`, and
  `the_engines_ports_are_listed_by_their_identifiers` fails. The patch leaves such a device to
  JUCE's search for endpoints outside a UMP device, which lists its endpoints as MIDI 1.0 ports.

## Updating JUCE

After raising `JUCE_VERSION_TAG`, configure again: a patch that no longer applies stops the
configure with its name. Check whether the new JUCE fixed what the patch is for, and either remove
the patch and its entry here, or make the change again in the new JUCE and save it as the patch,
from the JUCE checkout:

```
git diff -- modules/... > PATH/TO/tools/virtual/Patches/NAME.patch
```

JUCE ships its sources with CRLF line endings and the patches here are LF, so they're applied with
`git apply --ignore-whitespace`. `git apply --ignore-whitespace --reverse --check PATCH`, run in a
JUCE checkout, succeeds when that checkout holds exactly what the patch describes.
