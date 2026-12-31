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
# flashes. rcodesign signs the Mac app, so that Linux can make it too, with one of these:
#
#   CERTIFICATE=FILE.p12 CERTIFICATE_PWD=PASSWORD   a Developer ID Application identity,
#                                                   with OpenSSL 3
#   KEYCHAIN_CERTIFICATE=SHA-256                    the one in a Mac's keychain with that fingerprint
#
# It's then notarised with the App Store Connect key in NOTARY_KEY (a .p8 file), NOTARY_KEY_ID and
# NOTARY_ISSUER_ID. Both files are given with their full path. Without a certificate it's signed ad
# hoc, and macOS won't open a downloaded copy.
set -e
RELEASE=2.4.1
MAC_SHA=d485b7b8cf602586e15012b240d76d367a9e44542e9474ee06f06c6e752fcd8f
WINDOWS_SHA=07e00a8558432d3e8d980126796b421dd6fc5d6d9d8839163fb4eb60cba5a171
RCODESIGN=0.29.0
RCODESIGN_LINUX_SHA=dbe85cedd8ee4217b64e9a0e4c2aef92ab8bcaaa41f20bde99781ff02e600002
RCODESIGN_MAC_SHA=d98372d5524226ccf9dc0eda03d4e4f5826182dabb2fc3f2bd303ed9113a748d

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
given=$(cd "$(dirname "$firmware")" && pwd)/$file
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# URL SHA-256 FILE
fetch() {
  curl -fsSL --retry 3 -o "$3" "$1"
  echo "$2  $3" | shasum -a 256 -c - >/dev/null || { echo "$1 isn't the file it was" >&2; exit 1; }
}
fetch "https://github.com/rogerlinndesign/linnstrument-firmware/releases/download/$RELEASE/$from" "$sum" "$work/release.zip"

# the only .bin in what's made has to be the one that was given
check() {
  [ "$(find "$1" -name '*.bin' | wc -l | tr -d ' ')" = 1 ] && cmp "$2/$file" "$given" && return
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

case $(uname -sm) in
  Darwin*) fetched=macos-universal; sum=$RCODESIGN_MAC_SHA ;;
  "Linux x86_64") fetched=x86_64-unknown-linux-musl; sum=$RCODESIGN_LINUX_SHA ;;
  *) echo "no rcodesign for $(uname -sm)" >&2; exit 1 ;;
esac
fetch "https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign%2F$RCODESIGN/apple-codesign-$RCODESIGN-$fetched.tar.gz" "$sum" "$work/rcodesign.tar.gz"
tar xzf "$work/rcodesign.tar.gz" -C "$work"
rcodesign="$work/apple-codesign-$RCODESIGN-$fetched/rcodesign"

app="LinnStrument Updater $build.app"
cd "$work"
unzip -q release.zip
mv "LinnStrument Updater.app" "$app"
rm "$app/Contents/Resources/linnstrument-firmware-$RELEASE.bin"
cp "$given" "$app/Contents/Resources/$file"
# the old notarisation ticket
rm -f "$app/Contents/CodeResources"

if [ -n "$CERTIFICATE" ]; then
  # as PEM, since rcodesign can't read every kind of .p12, nor one with more than one identity
  mkdir -m 700 identity
  openssl pkcs12 -legacy -in "$CERTIFICATE" -passin env:CERTIFICATE_PWD -clcerts -nodes -out identity/all.pem
  awk '/^-----BEGIN/ { file = "identity/" (/KEY/ ? "key" : "certificate") ++n } file { print > file } /^-----END/ { file = "" }' identity/all.pem
  for certificate in identity/certificate*; do
    openssl x509 -in "$certificate" -noout -subject | grep -q "Developer ID Application" || continue
    for key in identity/key*; do
      [ "$(openssl pkey -in "$key" -pubout)" = "$(openssl x509 -in "$certificate" -noout -pubkey)" ] || continue
      cat "$certificate" "$key" > identity/chosen.pem
    done
  done
  [ -f identity/chosen.pem ] || { echo "$CERTIFICATE has no Developer ID Application identity" >&2; exit 1; }
  set -- --pem-file identity/chosen.pem
elif [ -n "$KEYCHAIN_CERTIFICATE" ]; then
  set -- --keychain-fingerprint "$KEYCHAIN_CERTIFICATE"
else
  set --
fi
# shallow, so that bossac keeps the signature it has
"$rcodesign" sign --shallow --code-signature-flags runtime "$@" "$app"
if [ $# -gt 0 ]; then
  (umask 077 && "$rcodesign" encode-app-store-connect-api-key -o notary.json "$NOTARY_ISSUER_ID" "$NOTARY_KEY_ID" "$NOTARY_KEY")
  "$rcodesign" notary-submit --api-key-file notary.json --wait --max-wait-seconds 1800 "$app"
  # the ticket reaches Apple's servers a little after the notarisation is accepted
  for attempt in 1 2 3 4 5 6; do
    "$rcodesign" staple "$app" && break
    [ "$attempt" = 6 ] && exit 1
    sleep 20
  done
  [ -s "$app/Contents/CodeResources" ] || { echo "$app has no notarisation ticket" >&2; exit 1; }
fi
zip -qrX "$zip" "$app"
mkdir made
unzip -q "$zip" -d made
if [ "$(uname)" = Darwin ]; then
  codesign --verify --deep --strict "made/$app"
  [ $# -eq 0 ] || spctl --assess --type execute -vv "made/$app"
fi
check made "made/$app/Contents/Resources"
echo "$zip"
