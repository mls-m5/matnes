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
