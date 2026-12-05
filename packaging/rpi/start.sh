#!/bin/bash
# Starts matnes on the TV (tty1, direct KMS/DRM mode), every boot. Reads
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
rom="$(setting rom)"
if [ -n "$rom" ]; then
    for path in "$HOME/roms/$rom" "/usr/share/matnes/roms/$rom"; do
        [ -f "$path" ] && exec "$matnes" "${args[@]}" "$path"
    done
    echo "matnes.conf: rom=$rom was not found in the roms folder; showing the ROM list" >&2
fi
exec "$matnes" --console "${args[@]}"
