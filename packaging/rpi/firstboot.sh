#!/bin/bash
# matnes first boot (run once as root by cloud-init's runcmd; can also be run
# by hand: sudo bash /boot/firmware/matnes/firstboot.sh USER).
#  1. installs matnes and its libraries from matnes/debs (offline; apt with
#     the network only if that fails),
#  2. logs USER in automatically on tty1 (console, no desktop),
#  3. starts matnes there in direct mode (KMS/DRM) through start.sh,
#  4. creates ~/roms (games from the boot partition's roms folder are linked
#     in at every start, see start.sh),
#  5. sets up the boot splash (Plymouth with the matnes theme; the quiet
#     kernel options are in cmdline.txt already).
# Everything is logged to matnes/firstboot.log on the boot partition.
# MATNES_TEST_ROOT (tests only) prefixes every path written.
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

if ! command -v matnes >/dev/null 2>&1; then
    if ! dpkg -i "$here"/debs/*.deb; then
        echo "offline install incomplete; trying apt with the network"
        apt-get update && apt-get -y -f install
    fi
fi
if ! command -v matnes >/dev/null 2>&1; then
    echo "ERROR: matnes is not installed; see the lines above"
    exit 1
fi
matnes --version

if ! getent passwd "$user" >/dev/null; then
    echo "ERROR: user $user does not exist"
    exit 1
fi
home="$(getent passwd "$user" | cut -d: -f6)"
home="$root$home"

# Boot splash: our theme as Plymouth's default, then the initramfs again so
# the splash starts early (the package's own rebuild used the default theme).
# plymouth quit keeps the last picture (--retain-splash) until matnes takes
# the screen; start.sh brings the text console back if matnes fails.
if [ -d "$here/plymouth/matnes" ] && command -v plymouth-set-default-theme >/dev/null 2>&1; then
    mkdir -p "$root/usr/share/plymouth/themes"
    rm -rf "$root/usr/share/plymouth/themes/matnes"
    cp -r "$here/plymouth/matnes" "$root/usr/share/plymouth/themes/matnes"
    if [ -z "$root" ]; then
        plymouth-set-default-theme matnes && update-initramfs -u || echo "warning: splash theme not set"
    fi
    mkdir -p "$root/etc/systemd/system/plymouth-quit.service.d"
    cat > "$root/etc/systemd/system/plymouth-quit.service.d/matnes.conf" <<CONF
[Service]
ExecStart=
ExecStart=-/usr/bin/plymouth quit --retain-splash
CONF
fi

# Console autologin on tty1, no graphical desktop.
mkdir -p "$root/etc/systemd/system/getty@tty1.service.d"
cat > "$root/etc/systemd/system/getty@tty1.service.d/matnes-autologin.conf" <<CONF
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin $user --noclear --noissue --nohostname %I \$TERM
CONF
systemctl set-default multi-user.target || true

# matnes on tty1 after the autologin (other consoles keep a normal shell:
# Ctrl+Alt+F2 gives a login prompt).
profile="$home/.bash_profile"
begin="# >>> matnes-autostart >>>"
end="# <<< matnes-autostart <<<"
if [ -f "$profile" ]; then
    awk -v b="$begin" -v e="$end" '$0==b{skip=1} !skip{print} $0==e{skip=0}' "$profile" > "$profile.tmp" &&
        cat "$profile.tmp" > "$profile" && rm -f "$profile.tmp"
fi
{
    echo "$begin"
    echo 'if [ "$(tty)" = /dev/tty1 ] && [ -z "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then'
    echo '    exec bash /boot/firmware/matnes/start.sh'
    echo 'fi'
    echo "$end"
} >> "$profile"
[ -f "$home/.bashrc" ] || echo '[ -f /etc/bash.bashrc ] && . /etc/bash.bashrc' > "$home/.bashrc"

mkdir -p "$home/roms"
touch "$home/.hushlogin" # No "last login" and message of the day over the splash.
chown -R "$user:$user" "$home/roms" "$profile" "$home/.bashrc" "$home/.hushlogin"
touch "$here/firstboot.done"
echo "== done"
