#!/bin/bash
# Starts matnes on the TV (tty1, direct KMS/DRM mode), every boot, from
# matnes.service (systemd, as the console user). Reads
# matnes.conf from the boot partition, links the games from its roms folder
# into ~/roms (save files stay in the home folder: the boot partition is
# FAT and only root may write there), then runs the ROM list or one game.
# MATNES_TEST_ROOT and MATNES_BIN (tests only) replace the boot path and the program.
boot="${MATNES_TEST_ROOT:-}/boot/firmware"
conf="$boot/matnes/matnes.conf"
matnes="${MATNES_BIN:-matnes}"

setting() { # The value of KEY in matnes.conf (Windows line endings and spaces allowed).
    [ -f "$conf" ] || return 0
    sed -n "s/^[[:space:]]*$1[[:space:]]*=[[:space:]]*//p" "$conf" | tr -d '\r' | tail -n 1 | sed 's/[[:space:]]*$//'
}

mkdir -p "$HOME/roms"
shopt -s nullglob nocaseglob
for game in "$boot"/roms/*.nes "$boot"/roms/*.zip; do
    ln -sfn "$game" "$HOME/roms/$(basename "$game")"
done
find "$HOME/roms" -maxdepth 1 -xtype l -delete # Games removed from the card.
shopt -u nocaseglob

args=()
region="$(setting region)";             [ -n "$region" ] && args+=(--region "$region")
run_ahead="$(setting run_ahead)";       [ -n "$run_ahead" ] && args+=(--run-ahead "$run_ahead")
sprite_limit="$(setting sprite_limit)"; [ -n "$sprite_limit" ] && args+=(--sprite-limit "$sprite_limit")
display_mode="$(setting display_mode)"; [ -n "$display_mode" ] && args+=(--display-mode "$display_mode")
blend="$(setting blend)";               [ -n "$blend" ] && args+=(--blend "$blend")

export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-kmsdrm}"

# Sound: without a desktop SDL talks to ALSA, whose default card on a Pi 4 is
# the 3.5 mm jack. audio_device= in matnes.conf is fixed (AUDIODEV, wins over
# the pause menu). Otherwise the HDMI port the TV is on (vc4hdmi0/1, through
# ALSA's hdmi: device, which converts to the IEC958 format the HDMI driver
# wants) is what matnes calls the default; AUDIO OUT in the pause menu can
# pick another output and remembers it.
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
audio_device="$(setting audio_device)"
if [ -n "$audio_device" ]; then
    export AUDIODEV="$audio_device"
elif [ -z "${AUDIODEV:-}" ]; then
    for port in 1 2; do
        for status in "${MATNES_TEST_ROOT:-}"/sys/class/drm/card*-HDMI-A-$port/status; do
            if [ -f "$status" ] && [ "$(cat "$status")" = connected ]; then
                export MATNES_AUTO_AUDIODEV="hdmi:CARD=vc4hdmi$((port - 1)),DEV=0"
                break 2
            fi
        done
    done
fi
command=("$matnes" --console "${args[@]}")
rom="$(setting rom)"
if [ -z "$rom" ]; then # Default: the first game on the card (A-Z), else the list.
    shopt -s nullglob nocaseglob
    games=("$boot"/roms/*.nes "$boot"/roms/*.zip)
    shopt -u nocaseglob
    if [ ${#games[@]} -gt 0 ]; then
        rom="$(printf '%s\n' "${games[@]##*/}" | LC_ALL=C sort -f | head -n 1)"
    fi
fi
[ "$rom" = list ] && rom=""
if [ -n "$rom" ]; then
    command=()
    for path in "$HOME/roms/$rom" "/usr/share/matnes/roms/$rom"; do
        [ -f "$path" ] && { command=("$matnes" "${args[@]}" "$path"); break; }
    done
    if [ ${#command[@]} -eq 0 ]; then
        note="matnes.conf: rom=$rom was not found in the roms folder; showing the ROM list"
        command=("$matnes" --console "${args[@]}")
    fi
fi

# Nothing on the TV in normal operation: matnes's messages go to ~/matnes.log
# only. Not exec: if matnes fails, show why instead of restarting it again
# and again behind the splash.
log="$HOME/matnes.log"
{ [ -n "${note:-}" ] && echo "$note"; "${command[@]}"; } > "$log" 2>&1
status=$?
[ $status -eq 0 ] && exit 0
if [ -n "${MATNES_TEST_ROOT:-}" ]; then exit $status; fi
# The boot splash may have left the console in graphics mode (plymouth quit
# --retain-splash): back to text (KDSETMODE, KD_TEXT), or nothing shows.
python3 -c 'import fcntl, os; fcntl.ioctl(os.open("/dev/tty", os.O_RDWR), 0x4B3A, 0)' 2>/dev/null
clear
cat "$log" >&2
echo
echo "matnes stopped with an error (exit $status). The messages above are also in $log."
echo "Press Enter for a shell (type 'exit' to try matnes again)."
read -r _
exec bash # When it ends, matnes.service starts matnes again.
