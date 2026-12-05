#!/bin/bash
# matnes first boot (run once as root by cloud-init's runcmd; can also be run
# by hand: sudo bash /boot/firmware/matnes/firstboot.sh USER).
#  1. installs matnes and its libraries from matnes/debs (offline; apt with
#     the network only if that fails),
#  2. sets up the boot splash (Plymouth with the matnes theme; the quiet
#     kernel options are in cmdline.txt already) and shows the remaining
#     steps on it,
#  3. starts matnes on tty1 from its own systemd unit (matnes.service: early,
#     not after the network; getty@tty1 is masked, Ctrl+Alt+F2 logs in),
#  4. creates ~/roms (games from the boot partition's roms folder are linked
#     in at every start, see start.sh),
#  5. switches cloud-init off for later boots (prestart.sh switches it back
#     on when tools/pi-sdcard.sh puts a new setup on the card).
# Everything is logged to matnes/firstboot.log on the boot partition.
# MATNES_TEST_ROOT (tests only) prefixes every path written; nothing is run.
set -u
user="${1:-matnes}"
root="${MATNES_TEST_ROOT:-}"
boot="$root/boot/firmware"
here="$boot/matnes"
# To the log on the boot partition, and to the screen when run by hand.
if [ -t 1 ]; then
    exec > >(tee -a "$here/firstboot.log") 2>&1
else
    exec >> "$here/firstboot.log" 2>&1
fi
echo "== matnes first boot $(date) for user $user"

# Progress for the player: on the splash once Plymouth runs, before that as
# plain text on the TV (tty1), so the long first start never looks hung.
splash=false
step() {
    echo "== $*"
    [ -n "$root" ] && return
    if $splash; then
        plymouth display-message --text="Setting up matnes $*" 2>/dev/null
    else
        printf '\033[2J\033[HSetting up matnes %s\n(the first start takes a few minutes; it restarts by itself)\n' "$*" \
            > /dev/tty1 2>/dev/null
    fi
}

step "1/4: installing packages"
if ! command -v matnes >/dev/null 2>&1 || [ -n "$root" ]; then
    # Plymouth's package rebuilds the initramfs; it is rebuilt once below,
    # with our theme, so skip that (update-initramfs.conf is restored after).
    conf="$root/etc/initramfs-tools/update-initramfs.conf"
    saved=""
    if [ -f "$conf" ] && grep -q '^update_initramfs=yes' "$conf"; then
        saved="$(cat "$conf")"
        sed -i 's/^update_initramfs=yes/update_initramfs=no/' "$conf"
    fi
    if [ -z "$root" ] && ! dpkg -i "$here"/debs/*.deb; then
        echo "offline install incomplete; trying apt with the network"
        apt-get update && apt-get -y -f install
    fi
    [ -n "$saved" ] && printf '%s\n' "$saved" > "$conf"
fi
if [ -z "$root" ]; then
    if ! command -v matnes >/dev/null 2>&1; then
        echo "ERROR: matnes is not installed; see the lines above"
        exit 1
    fi
    matnes --version
fi

if ! getent passwd "$user" >/dev/null; then
    echo "ERROR: user $user does not exist"
    exit 1
fi
home="$(getent passwd "$user" | cut -d: -f6)"
home="$root$home"

# Boot splash: our theme as Plymouth's default and the initramfs rebuilt once,
# so the splash starts early. Shown right away for the remaining steps.
if [ -d "$here/plymouth/matnes" ]; then
    mkdir -p "$root/usr/share/plymouth/themes"
    rm -rf "$root/usr/share/plymouth/themes/matnes"
    cp -r "$here/plymouth/matnes" "$root/usr/share/plymouth/themes/matnes"
    if [ -z "$root" ] && command -v plymouth-set-default-theme >/dev/null 2>&1; then
        plymouth-set-default-theme matnes || echo "warning: splash theme not set"
        if plymouthd --mode=boot --attach-to-session 2>/dev/null && plymouth show-splash 2>/dev/null; then
            splash=true
        fi
        step "2/4: preparing the boot screen"
        update-initramfs -u || echo "warning: initramfs not rebuilt; the splash starts later"
    fi
    rm -rf "$root/etc/systemd/system/plymouth-quit.service.d/matnes.conf" # Older images; prestart.sh quits it now.
fi

step "3/4: console settings"
# matnes.service on tty1 instead of getty and an autologin.
mkdir -p "$root/etc/systemd/system"
sed "s/@USER@/$user/g" "$here/matnes.service.in" > "$root/etc/systemd/system/matnes.service"
mkdir -p "$root/etc/systemd/system/multi-user.target.wants"
ln -sfn /etc/systemd/system/matnes.service "$root/etc/systemd/system/multi-user.target.wants/matnes.service"
ln -sfn /dev/null "$root/etc/systemd/system/getty@tty1.service" # Masked: tty1 belongs to matnes.
rm -f "$root/etc/systemd/system/getty@tty1.service.d/matnes-autologin.conf" # Older images.
if [ -z "$root" ]; then
    systemctl set-default multi-user.target || true
    systemctl daemon-reload || true
fi

# Older images started matnes from ~/.bash_profile on tty1: remove that block.
profile="$home/.bash_profile"
begin="# >>> matnes-autostart >>>"
end="# <<< matnes-autostart <<<"
if [ -f "$profile" ]; then
    awk -v b="$begin" -v e="$end" '$0==b{skip=1} !skip{print} $0==e{skip=0}' "$profile" > "$profile.tmp" &&
        cat "$profile.tmp" > "$profile" && rm -f "$profile.tmp"
fi

mkdir -p "$home/roms"
touch "$home/.hushlogin" # No "last login" and message of the day on tty2.
chown -R "$user:$user" "$home/roms" "$home/.hushlogin"

# cloud-init only for the first boot of each setup (about 3 s on every boot).
instance="$(sed -n 's/^instance_id:[[:space:]]*//p' "$boot/meta-data" 2>/dev/null | tr -d '\r')"
mkdir -p "$root/var/lib/matnes" "$root/etc/cloud"
printf '%s\n' "$instance" > "$root/var/lib/matnes/instance-id"
touch "$root/etc/cloud/cloud-init.disabled"

step "4/4: restarting"
touch "$here/firstboot.done"
echo "== done"
