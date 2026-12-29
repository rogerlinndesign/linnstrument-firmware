#!/bin/sh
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
#
#
# Makes a LinnStrument Updater with a firmware build in it, from the one of the last release, for
# whoever tries a build: with the .bin beside a release's Updater, macOS can hide it from the app,
# which then installs the release.
#
#   tools/updater.sh mac FILE.bin OUTDIR       linnstrument-updater-BUILD-macos.zip
#   tools/updater.sh windows FILE.bin OUTDIR   linnstrument-updater-BUILD-windows.zip
#
# FILE.bin is named linnstrument-firmware-BUILD.bin, and BUILD is what the Updater shows before it
# flashes. IDENTITY names the Developer ID that signs the Mac app, which is then notarised with the
# notarytool options in NOTARY (--keychain-profile notary when it isn't set). Without IDENTITY it's
# signed ad hoc, which only runs on the Mac that made it.
set -e
RELEASE=2.4.0
MAC_SHA=696df4f652341ab4824e4c35518a5a189117792f915d910da02f040a94523e6e
WINDOWS_SHA=ab9fcf2433380c778cb33a989b8ac6a092b0802bc0ff273fb83ac85ed8aecea5

system=$1
firmware=$2
[ $# -eq 3 ] && [ -f "$firmware" ] || { sed -n 's/^#   \(tools.*\)/\1/p' "$0" >&2; exit 2; }
case $system in
  mac) sum=$MAC_SHA; from=linnstrument-firmware-$RELEASE-macos.zip ;;
  windows) sum=$WINDOWS_SHA; from=linnstrument-firmware-$RELEASE-windows.zip ;;
  *) echo "mac or windows, not $system" >&2; exit 2 ;;
esac
file=$(basename "$firmware")
build=${file#linnstrument-firmware-}
build=${build%.bin}
[ "$file" = "linnstrument-firmware-$build.bin" ] || { echo "$file isn't named linnstrument-firmware-BUILD.bin" >&2; exit 2; }
mkdir -p "$3"
out=$(cd "$3" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

curl -fsSL --retry 3 -o "$work/release.zip" \
  "https://github.com/rogerlinndesign/linnstrument-firmware/releases/download/$RELEASE/$from"
echo "$sum  $work/release.zip" | shasum -a 256 -c - >/dev/null || { echo "$from isn't the file it was" >&2; exit 1; }

# the only .bin in what's made has to be the one that was given
check() {
  [ "$(find "$1" -name '*.bin' | wc -l | tr -d ' ')" = 1 ] && cmp "$2/$file" "$firmware" && return
  echo "$zip doesn't have $file as its only firmware" >&2
  rm -f "$zip"
  exit 1
}

zip=$out/linnstrument-updater-$build-$system.zip
[ "$system" = mac ] && zip=$out/linnstrument-updater-$build-macos.zip
rm -f "$zip"

if [ "$system" = windows ]; then
  folder="LinnStrument Firmware $build"
  unzip -q "$work/release.zip" -d "$work"
  mv "$work/LinnStrument Firmware $RELEASE" "$work/$folder"
  rm "$work/$folder/linnstrument-firmware-$RELEASE.bin"
  cp "$firmware" "$work/$folder/$file"
  (cd "$work" && zip -qr "$zip" "$folder")
  mkdir "$work/made"
  unzip -q "$zip" -d "$work/made"
  check "$work/made" "$work/made/$folder"
  echo "$zip"
  exit
fi

app="$work/LinnStrument Updater $build.app"
ditto -x -k "$work/release.zip" "$work"
mv "$work/LinnStrument Updater.app" "$app"
rm "$app/Contents/Resources/linnstrument-firmware-$RELEASE.bin"
cp "$firmware" "$app/Contents/Resources/$file"
# the old notarisation ticket
rm -f "$app/Contents/CodeResources"
# bossac keeps the signature it has
if [ -n "$IDENTITY" ] && [ "$IDENTITY" != - ]; then
  codesign --force --timestamp --options=runtime --sign "$IDENTITY" "$app"
  ditto -c -k --keepParent "$app" "$work/notarise.zip"
  # shellcheck disable=SC2086
  xcrun notarytool submit "$work/notarise.zip" ${NOTARY:---keychain-profile notary} --wait
  # the ticket reaches Apple's servers a little after the notarisation is accepted
  for attempt in 1 2 3 4 5 6; do
    xcrun stapler staple "$app" && break
    [ "$attempt" = 6 ] && exit 1
    sleep 20
  done
  spctl --assess --type execute -vv "$app"
else
  codesign --force --sign - "$app"
fi
ditto -c -k --norsrc --keepParent "$app" "$zip"
mkdir "$work/made"
ditto -x -k "$zip" "$work/made"
codesign --verify --deep --strict "$work/made/$(basename "$app")"
[ "${IDENTITY:--}" = - ] || xcrun stapler validate "$work/made/$(basename "$app")"
check "$work/made" "$work/made/$(basename "$app")/Contents/Resources"
echo "$zip"
