# matnes på Raspberry Pi

Målet är en **Raspberry Pi 4** (eller 5) med 64-bitars Raspberry Pi OS
(bookworm), kopplad till en TV. Pi Zero 2 W fungerar på samma sätt men är
långsammare (se [prestanda](performance.md)).

## Bygga direkt på Pi:n (PI1)

```sh
sudo apt install build-essential cmake git libsdl2-dev libgles-dev
git clone --recursive <repo> matnes && cd matnes
cmake -S . -B build                  # Release är standard
cmake --build build -j4              # Pi 4: några minuter; Zero 2 W: -j2 och gärna mer swap
ctest --test-dir build -j4           # valfritt
build/matnes --version
```

## Korskompilera från en x86-dator (PI1)

```sh
sudo apt install g++-aarch64-linux-gnu qemu-user-static
cmake -S . -B build/pi -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
  -DMATNES_BUILD_GUI=OFF -DMATNES_STATIC=ON
cmake --build build/pi --parallel
ctest --test-dir build/pi -j4        # körs i qemu på x86
scp build/pi/matnes-check pi@raspberrypi.local:
```

- `MATNES_STATIC=ON` länkar programmen statiskt, så att de inte behöver några
  aarch64-bibliotek på byggdatorn eller rätt glibc på Pi:n.
- Fönstret `matnes` (SDL2 och GLES) byggs enklast direkt på Pi:n. Vid
  korskompilering behövs aarch64-versionerna av `libsdl2-dev` och
  `libgles-dev` (multiarch `:arm64`).
- Koden har ingen arkitekturspecifik del. Formaten (savestates, inspelningar)
  är uttryckligen little endian, och kärnan förutsätter inte att `char` är
  signerad. Hela testsviten körs också med `-funsigned-char` som på aarch64.

CI (`.github/workflows/ci.yml`, jobbet `aarch64`) korskompilerar kärnan och
CLI:t statiskt för aarch64 och kör hela CTest i qemu vid varje push och PR,
så att Pi-bygget aldrig går sönder obemärkt.

## Mäta

Se [prestanda](performance.md#köra-benchen-på-en-raspberry-pi-zero-2-w).
Kommandona är desamma på en Pi 4.

## Spelkonsol på TV:n (PI4)

```sh
matnes --console                  # ROM:ar från ~/roms och USB-minnen
matnes --console /media/pi/SPEL   # eller valfria mappar
```

- **Start:** konsolläget startar i helskärm i en ROM-lista i pixeltemat. Den
  hittar `.nes`-filer i `~/roms`, `~/ROMs`, på USB-minnen under `/media/$USER`
  och `/mnt` (även en mappnivå ned), eller i mapparna som anges.
- **Styrning:** D-pad eller spak flyttar, A eller den nedre knappen startar,
  och tangentbordet fungerar också. *Rescan* läser om efter att ett USB-minne
  satts i.
- **Under spel:** Select+Start (eller Guide/Esc) öppnar pausmenyn: spara och
  ladda plats, knappinställningar med handkontrollen, bildtakt, run-ahead och
  sprites. *Back to ROM list* går tillbaka till listan.
- **Säker avstängning:** *Shut down* i listan, och sedan A en gång till som
  bekräftelse. Kör `systemctl poweroff` (kan ändras med
  `MATNES_SHUTDOWN_COMMAND`). Spara först om du vill behålla läget.
- **Ljud:** går till systemets standardutgång, vanligen HDMI. För USB-ljud,
  välj enheten i Raspberry Pi OS ljudinställningar (eller `raspi-config` →
  System Options → Audio), eller starta med `SDL_AUDIODRIVER=alsa
  AUDIODEV=hw:1,0 matnes --console`.

### Starta direkt utan skrivbord

Kör matnes direkt på skärmen via KMS/DRM. Det ger minst fördröjning och inget
skrivbord.

1. `sudo raspi-config` → System Options → Boot / Auto Login → **Console Autologin**.
2. Lägg sist i `~/.bash_profile`:

   ```sh
   if [ "$(tty)" = /dev/tty1 ]; then
       SDL_VIDEODRIVER=kmsdrm exec ~/matnes/build/matnes --console
   fi
   ```
3. Starta om. Efter *Shut down* stängs Pi:n av. Med *Quit to desktop* hamnar
   man i terminalen.

Med skrivbord fungerar `matnes --console` som vanligt program, till exempel
via en autostart-post.

### TV-inställningar som avgör hur det känns

- **Spelläge (Game mode):** slå på det på HDMI-ingången. Annars lägger TV:ns
  bildbehandling ofta till 50–150 ms. Det är den vanligaste orsaken till att
  emulatorer "laggar konstigt". Mät gärna med `examples/tests/latency.asm`, se
  [fördröjning](latency.md).
- **HDMI 50 eller 60 Hz:**
  - *60 Hz* passar standardlägena: Batman i 60 Hz på NTSC-maskin, och Gimmick
    i *PAL låst* (en PAL-bild per uppdatering, cirka 20 % snabbare).
  - För originalfart i *exakt PAL 50 Hz* utan ryck, sätt TV-utgången till
    50 Hz, till exempel genom att lägga till
    `video=HDMI-A-1:1920x1080@50` i `/boot/firmware/cmdline.txt`
    (på samma rad). Ta bort det för att gå tillbaka till 60 Hz.
  - Pausmenyns *Mode* väljer läge per spel. Fönstertiteln och
    felsökningsvyn visar uppmätt skärmfrekvens.
- **Överskanning:** om bildkanterna saknas, stäng av "overscan" eller välj
  "Just scan"/"Screen fit" på TV:n.

### Status

Allt ovan är byggt och testat utan skärm (ROM-listan, pausmenyn och
inställningarna har tester och bildutskrifter). På en riktig Pi 4 med TV är
det **EJ PROVAT**, eftersom hårdvara saknas här. KMS/DRM-vägen kräver OpenGL
ES 3.0, vilket Pi 4 har. Pi Zero 2 W (ES 2.0) kommer med PI2.
