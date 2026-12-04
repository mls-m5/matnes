# LAT: low and steady latency

## Where the latency comes from

1. **The game's own logic:** most games update the picture in vblank from the previous
   picture's state and read the controller afterwards. A press is therefore visible
   at the earliest in the **second** picture, even on a real NES.
2. **The emulator:** when input is read, how many pictures are queued for
   the display, and audio sync pulling on the speed.
3. **The TV:** picture processing (motion smoothing, noise reduction) can add
   several pictures. The TV's **Game mode** turns it off. The guide for
   console mode (PI4) covers this.

## What matnes does

- **Late input:** native and the web read keyboard and controllers just
  before each `advance()`/`matnes_frame`, i.e. after the previous
  presentation. The session sets the buttons before every emulated picture.
- **At most one picture queued:** native runs `glFinish()` directly after
  `SDL_GL_SwapWindow` (`ScreenRenderer::finish`), so the driver does not
  buffer up several pictures in advance. No triple buffering.
- **Run-ahead 0–2 pictures** (`EmulatorSession::setRunAhead`; the pause menu,
  `--run-ahead N`, the web settings): after every real picture the state is
  saved (ST1). The session runs N more pictures with the same input, without audio,
  debug port, hooks or locks, and shows the last one. Then the state is loaded
  back. The real timeline, audio, replays and G checkpoints are
  unchanged. The cost is N extra pictures plus one save and one load per
  picture.
- **Short audio queue:** 25 ms instead of 50 ms (the pause menu, "AUDIO DELAY"). Saved
  in `display.txt` together with run-ahead and scaling.
- **Measured latency:** the pause menu shows "INPUT TO SCREEN x MS + TV", a
  moving average from input reading to completed swap. The TV's own latency
  comes on top and must be measured with a camera.

## Test ROM and measurement

`examples/tests/latency.asm` (CC0, TROM `latency`) makes the whole screen white while A
is held on controller 1 and black otherwise. The NMI first updates the background
from the previous picture's state and then reads the controller, just like an
ordinary game.

`test/latency_test.cpp` measures through the same session as the frontends:

| Run-ahead | First white picture after the press |
|---|---|
| off | **2** (as on hardware for such a game) |
| 1 | **1** |
| 2 | **1** (earlier than the first picture after the press is not possible) |

The same test shows that run-ahead 0, 1 and 2 give an **identical** machine hash and
the same number of audio samples after the same 120 pictures with changing input.

**On a TV with a camera:** start `latency.nes` in matnes on the TV, film the screen and
the controller with a phone at 120 or 240 pictures/s, press A a few times and
count pictures from the button press to the white screen. Do it with the TV's game mode off
and on. NOT MEASURED here, since hardware is missing.
