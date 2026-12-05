#!/bin/bash
# Runs as root before every start of matnes.service (see matnes.service.in):
#  1. a card updated with tools/pi-sdcard.sh carries a new instance_id in
#     meta-data: switch cloud-init back on and restart, so the first-boot
#     setup runs again with the new packages (cloud-init is off otherwise,
#     it cost about 3 s on every boot);
#  2. waits (at most 5 s) for the HDMI connectors of the display driver, so
#     SDL's kmsdrm finds the TV even when matnes starts very early;
#  3. tells Plymouth to quit but keep its last picture until matnes draws;
#  4. bootfs/authorized_keys: SSH on with those keys only (see below).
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

# Remote access for testing: an "authorized_keys" file on the boot partition
# (copied there from any PC) turns on SSH with those keys only, never with a
# password. Removing the file turns SSH off again at the next start.
user="$(id -nu 1000 2>/dev/null || echo matnes)"
home="$root$(getent passwd "$user" 2>/dev/null | cut -d: -f6)"
[ "$home" = "$root" ] && home="$root/home/$user"
if [ -f "$boot/authorized_keys" ]; then
    mkdir -p "$home/.ssh" "$root/etc/ssh/sshd_config.d"
    tr -d '\r' < "$boot/authorized_keys" > "$home/.ssh/authorized_keys"
    chmod 700 "$home/.ssh" && chmod 600 "$home/.ssh/authorized_keys"
    [ -z "$root" ] && chown -R "$user:$user" "$home/.ssh"
    printf 'PasswordAuthentication no\nKbdInteractiveAuthentication no\n' > "$root/etc/ssh/sshd_config.d/50-matnes-keys-only.conf"
    [ -z "$root" ] && systemctl enable --now ssh >/dev/null 2>&1
elif [ -f "$root/etc/ssh/sshd_config.d/50-matnes-keys-only.conf" ]; then
    rm -f "$root/etc/ssh/sshd_config.d/50-matnes-keys-only.conf"
    [ -z "$root" ] && systemctl disable --now ssh >/dev/null 2>&1
fi

for _ in $(seq 50); do
    compgen -G "$root/sys/class/drm/card*-HDMI-A-*" >/dev/null && break
    [ -n "$root" ] && break
    sleep 0.1
done

[ -z "$root" ] && plymouth quit --retain-splash 2>/dev/null
exit 0
