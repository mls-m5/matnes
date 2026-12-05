#!/bin/sh
# Builds a Raspberry Pi SD card image that boots straight into matnes:
#   tools/pi-image.sh --deb matnes_VERSION_arm64.deb [--image URL|FILE] [--out DIR]
# Writes matnes-VERSION-rpi-arm64.img.xz and matnes-VERSION-rpi-boot.zip.
# Needs python3, mtools, debugfs (e2fsprogs), xz and openssl; no root.
# See docs/raspberry-pi.md and tools/rpi_image.py --help.
exec python3 "$(dirname "$0")/rpi_image.py" image "$@"
