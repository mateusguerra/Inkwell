#!/bin/sh
# Fetch the upstream ARMv7 Kindle HID Passthrough release. Its bundled Python
# runtime and dependencies run in Kindle's host root, where its Broadcom
# backend can use Amazon's bsa_server and Bluetooth control tools.
set -e
cd "$(dirname "$0")/.."
D=downloads/bt
V=3.21.0
ARCHIVE="$D/kindle-hid-passthrough-armv7.tar.xz"
RELEASE="$D/khp-release"
URL="https://github.com/zampierilucas/kindle-hid-passthrough/releases/download/v$V/kindle-hid-passthrough-armv7.tar.xz"
ARCHIVE_SHA256=cab8f8adfb54bff8fc3a761932d6ff0fac39d21366f97f5021a261b3626f8382
LICENSE_SHA256=3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986

mkdir -p "$D"
if [ ! -s "$ARCHIVE" ]; then
    echo "fetching Kindle HID Passthrough v$V (ARMv7)"
    curl -fL --retry 3 -o "$ARCHIVE.part" "$URL"
    mv "$ARCHIVE.part" "$ARCHIVE"
fi
echo "$ARCHIVE_SHA256  $ARCHIVE" | shasum -a 256 -c >/dev/null
if [ ! -x "$RELEASE/kindle-hid-passthrough" ] || [ ! -f "$RELEASE/dist/main.bin" ]; then
    rm -rf "$RELEASE"
    mkdir -p "$RELEASE"
    tar -xJf "$ARCHIVE" -C "$RELEASE"
fi
[ -f "$RELEASE/libsyscall_wrapper.so" ]
if [ ! -s "$RELEASE/LICENSE" ]; then
    curl -fL --retry 3 -o "$RELEASE/LICENSE.part" \
        "https://raw.githubusercontent.com/zampierilucas/kindle-hid-passthrough/v$V/LICENSE"
    mv "$RELEASE/LICENSE.part" "$RELEASE/LICENSE"
fi
echo "$LICENSE_SHA256  $RELEASE/LICENSE" | shasum -a 256 -c >/dev/null
[ -x "$RELEASE/kindle-hid-passthrough" ]
[ -f "$RELEASE/dist/main.bin" ]
echo "Kindle HID Passthrough v$V is ready"
