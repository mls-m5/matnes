# E4: mix and audio device

## The chain

1. **APU** (`Apu2A03`, agent3) is clocked once per CPU cycle by `Machine`.
2. **Mix** (`audio::mix`, `src/audio_output.*`): nesdev's
   [APU Mixer](https://www.nesdev.org/wiki/APU_Mixer) with lookup tables.
   - `pulse = 95.52 / (8128 / (p1+p2) + 100)`
   - `tnd = 163.67 / (24329 / (3t + 2n + d) + 100)`
   - Expansion audio (Sunsoft 5B, E3, `src/sunsoft5b.*`) is added to the
     APU mix before filtering and clipping: the audio taps read
     `Cartridge::expansionAudio()` each CPU cycle, only for boards that
     have it. The FME-7 boards have none: both main games run with 5B
     fully disconnected.
3. **PCM from emulated time** (`PcmGenerator`): `Machine` calls an
   `ICycleListener` per CPU cycle after the APU. A fractional
   phase accumulator (`phase += sample rate` per cycle, one sample when
   `phase ≥ CPU Hz`) decides when a sample is ready. The sample is the average
   of the cycles since the previous sample (box filter), followed by a DC blocker
   like the NES output (~37 Hz at 48 kHz). It is then scaled ×1.25 and clipped
   to ±1.
4. **Ring buffer** (`SampleRing`, preallocated, 16384 samples): overflow
   drops the oldest and underflow fills with the latest value. Both are counted.
5. **The frontend** drains the buffer after each `advance()` and reports its
   device queue (`setAudioBacklog`). The output rate is adjusted at most ±0.5% toward a
   target of about 50 ms. That way the audio follows the actual speed: 60 Hz mode runs
   0.17% slower locked to a 60.00 Hz display without the audio starving
   or drifting. The audio never drives the emulation.

Loading, pause and unloading clear the queue; no old audio queue plays after
a pause.

## Native (SDL)

SDL audio in queue mode (`SDL_QueueAudio`, 48 kHz mono float) is fed from the
main loop. No thread shares emulation data. At start and after starvation the
queue is filled with silence up to the target level, so the rate follower only needs to hold
the level. On exit the statistics are printed:

```text
matnes: audio 48000 Hz device=open produced=719490 peak=0.734 rate-adjust=0.9976 overflows=0 device-starved=0
```

(Batman Europe, 60 Hz mode, 900 frames, with SDL's disk audio driver in
real time.) The title music starts after about 4.5 s, with RMS 0.03–0.08 and
1100–1700 zero crossings per second. Without an audio device the emulation runs silently.

## Web (WebAudio)

`AudioContext` is created on the first click or key press (the browser's
rule). The session is set to the context's sample rate. Each
`requestAnimationFrame` fetches the new samples (`matnes_read_audio`) and
schedules them as `AudioBufferSource` blocks back to back.
The queue length (`next start time − currentTime`) is reported with
`matnes_set_audio_backlog`. After a gap (hidden tab) the queue restarts with
50 ms latency. Pause and a new ROM clear the queue.

## Headless: `matnes-check frames --wav`

```sh
matnes-check frames --rom R.nes --frames 300 --ppm frame.ppm --wav audio.wav [--play s.mnr]
```

writes the same signal the frontends get (`mixApu` → `PcmGenerator`, 48 kHz)
as mono 16-bit PCM WAV, without rate adjustment. It can be combined with
`--hold`, `--play` and `--region`, so that a recording gives the same audio every
time. CTest `wav_cli` checks the header, the number of samples in NTSC and PAL, and
that TROM `apu` is audible.

## Tests

`test/audio_output_test.cpp`:
- The mix tables against the formula, including the weights 3/2/1 in TND.
- One emulated second gives 48000 (and 44100) samples within one sample, in both
  NTSC and PAL.
- A synthetic 1 kHz square wave keeps 2000 ± 4 zero crossings through
  the filter.
- Ring buffer overflow/underflow and padding.
- The rate follower's limits ±0.5%; 48240 samples at +0.5%.
- The session with TROM `apu` (tones): the sample count follows exactly the executed
  CPU cycles, peak > 0.05, no overflows, and pause clears the queue.

The Pages smoke script checks the web API: about 799 samples per frame at
48 kHz, that reading drains the queue and that pause resets.

Performance (x86, Release, Batman): 2.33 ms/frame without audio and 2.79 ms/frame with.
The per-cycle mix is a candidate for H (cache the mix until a channel changes level).

## Sunsoft 5B (E3)

Gimmick! (Japan, CRC 0D65E7C7) loads as a known 5B board. The PSG has
three tone channels (12-bit periods, f = CPU_Hz / (32 * period)), the
mixer (register 7, 0 = enabled), a noise LFSR and fixed 3 dB volume steps,
clocked from the CPU. A register trace of the game (3000 pictures through
the title into stage 1) shows mixer values $38/$F8 only (noise off),
volumes 0-11 without the envelope bit, and the envelope registers written
once at start: the envelope generator is not implemented.

**Level (an estimate, no hardware figure).** One 5B channel at volume 15
is `Sunsoft5bAudio::channelScale` = 1.2 on the APU mix scale (a 2A03 pulse
at volume 15 is 0.149), times the user's **expansion audio level**
(default 1.0, range 0-2): `EmulatorSession::setExpansionLevel`,
`matnes-check --exp-level`, and the frontends' settings. The default
puts the 5B voices of Gimmick! (Japan) about level with the APU part
(RMS over the title and stage 1 music, `--wav-mix 5b` / `apu`):

| `--exp-level` | 5B RMS title / stage | APU RMS title / stage | Full mix peak |
|---|---|---|---|
| 1.0 | 0.072 / 0.066 | 0.078 / 0.075 | 0.94, no clipping |
| 2.0 | 0.144 / 0.131 | 0.078 / 0.075 | clips |

The volume curve is the 5B's: 3 dB per step, so volume 11 (the game's
loudest) is -12 dB and volume 5 is -30 dB below 15. Quiet notes are quiet
by design, not lost in the mixer; the level setting raises them with the
rest. The owner judges the balance by ear.

`matnes-check frames ... --wav OUT.wav --wav-mix all|apu|5b` writes the
full mix, the APU alone (5B muted) or the 5B alone.

Remaining in E: comparison of music and simultaneous effects against a
PAL reference (D2/G), and the 5B level against hardware.

## Output pacing (native frontend)

`AudioOut` (src/desktop_main.cpp) queues PCM with `SDL_QueueAudio`. The
device's queue report misses what the driver already holds: an ALSA ring
with SDL2, and also SDL3's device buffer under sdl2-compat. The old rule,
"pad silence up to the target whenever the report is below a quarter of
it", padded on almost every picture when that hidden buffer was large (on
a Raspberry Pi with ALSA direct): choppy sound, and a lag that kept
growing.

`audio::OutputPacer` (src/audio_output.h) now decides instead, from its own
estimate of what is unplayed (samples pushed since an anchor minus elapsed
time at 48 kHz, clamped between the device report and the report plus the
device buffer, so clock drift cannot accumulate):

- silence is queued only at start and after a real underrun, never while
  audio flows;
- a backlog above four targets (a stall's catch-up burst) clears the queue
  once and resyncs;
- the rate follower gets the queued part of the backlog, so a whole target
  stays in front of the device.

`test/audio_output_test.cpp` drives it against a simulated device with a
hidden driver ring (1 KiB and 1 s), +-100 ppm clock drift over ten minutes,
a hitch and a burst. The exit report has a line `audio output driver=...
sdl=... device-buffer=... backlog-estimate=... pads=... underruns=...
clears=...`; `MATNES_AUDIO_TRACE=1` prints the device report against the
estimate once a second. On SDL3 and sdl2-compat the hint
`SDL_AUDIO_DEVICE_SAMPLE_FRAMES=512` sets the device buffer (SDL2 uses the
requested 512 samples).
