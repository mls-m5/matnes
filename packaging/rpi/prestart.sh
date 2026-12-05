#!/bin/bash
# Runs as root before every start of matnes.service (see matnes.service.in):
#  1. a card updated with tools/pi-sdcard.sh carries a new instance_id in
#     meta-data: switch cloud-init back on and restart, so the first-boot
#     setup runs again with the new packages (cloud-init is off otherwise,
#     it cost about 3 s on every boot);
#  2. waits (at most 5 s) for the HDMI connectors of the display driver, so
#     SDL's kmsdrm finds the TV even when matnes starts very early;
#  3. tells Plymouth to quit but keep its last picture until matnes draws.
# MATNES_TEST_ROOT (tests only) prefixes every path; nothing is run then.
root="${MATNES_TEST_ROOT:-}"
boot="$root/boot/firmware"
seen="$root/var/lib/matnes/instance-id"

instance="$(sed -n 's/^instance_id:[[:space:]]*//p' "$boot/meta-data" 2>/dev/null | tr -d '\r')"
if [ -n "$instance" ] && [ -f "$seen" ] && [ "$instance" != "$(cat "$seen")" ]; then
    echo "matnes: new setup on the card ($instance); restarting into it"
    rm -f "$root/etc/cloud/cloud-init.disabled"
    if [ -z "$root" ]; then
        plymouth display-message --text="Updating matnes: restarting" 2>/dev/null
        systemctl reboot
        sleep 30 # Never start matnes in between.
    fi
    exit 1
fi

for _ in $(seq 50); do
    compgen -G "$root/sys/class/drm/card*-HDMI-A-*" >/dev/null && break
    [ -n "$root" ] && break
    sleep 0.1
done

[ -z "$root" ] && plymouth quit --retain-splash 2>/dev/null
exit 0
