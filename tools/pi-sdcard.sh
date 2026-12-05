#!/bin/sh
# Puts matnes on a card flashed with Raspberry Pi OS Lite (trixie):
#   tools/pi-sdcard.sh /media/$USER/bootfs --payload matnes-VERSION-rpi-boot.zip
# The first start of the Pi installs matnes and restarts into it.
# Windows: python tools\rpi_image.py sdcard E:\ --payload matnes-VERSION-rpi-boot.zip
exec python3 "$(dirname "$0")/rpi_image.py" sdcard "$@"
