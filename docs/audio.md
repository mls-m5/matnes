# E4: mix and audio device

## The chain

1. **APU** (`Apu2A03`, agent3) is clocked once per CPU cycle by `Machine`.
2. **Mix** (`audio::mix`, `src/audio_output.*`): nesdev's
   [APU Mixer](https://www.nesdev.org/wiki/APU_Mixer) with lookup tables.
   - `pulse = 95.52 / (8128 / (p1+p2) + 100)`
   - `tnd = 163.67 / (24329 / (3t + 2n + d) + 100)`
   - `mixApu` adds a separately scaled expansion signal (5B, E3) before
     filtering and clipping. The FME-7 boards have none, so it is 0: both
     main games run with 5B completely disconnected.
3. **PCM from emulated time** (`PcmGenerator`): `Machine` calls an
   `ICycleListener` per CPU cycle after the APU. A fractional
   phase accumulator (`phase += sample rate` per cycle, one sample when
   `phase ≥ CPU Hz`) decides when a sample is ready. The sample is the mean
   of the cycles since the previous sample (box filter), followed by a DC blocker like
   the NES output (~37 Hz at 48 kHz). It is then scaled ×1.25 and clipped
   to ±1.
4. **Ring buffer** (`SampleRing`, preallocated, 16384 samples): overflow
   drops the oldest and underflow fills with the latest value. Both are counted.
5. **The frontend** drains the buffer after every `advance()` and reports its
   device queue (`setAudioBacklog`). The output rate is adjusted at most ±0.5 % towards a
   target of about 50 ms. This way audio follows the actual speed: 60 Hz mode runs
   0.17 % slower locked to a 60.00 Hz display without the audio starving
   or drifting. Audio never drives the emulation.

Loading, pause and unloading empty the queue; no old audio queue is played after
a pause.

## Native (SDL)

SDL audio in queue mode (`SDL_QueueAudio`, 48 kHz mono float) is fed from
the main loop. No thread shares emulation data. At start and after starvation
the queue is filled with silence up to the target level, so the rate follower only has to hold
the level. On exit the statistics are printed:

```text
matnes: audio 48000 Hz device=open produced=719490 peak=0.734 rate-adjust=0.9976 overflows=0 device-starved=0
```

(Batman Europe, 60 Hz mode, 900 pictures, with SDL's disk audio driver in
real time.) The title music starts after about 4.5 s, with RMS 0.03–0.08 and
1100–1700 zero crossings per second. Without an audio device the emulation runs silently.

## Web (WebAudio)

`AudioContext` is created on the first click or key press (the browser's
rule). The session is set to the context's sample rate. Every
`requestAnimationFrame` fetches the new samples (`matnes_read_audio`) and
schedules them as `AudioBufferSource` blocks directly after each other.
The queue length (`next start time − currentTime`) is reported with
`matnes_set_audio_backlog`. After a gap (hidden tab) the queue restarts with
50 ms latency. Pause and a new ROM empty the queue.

## Headless: `matnes-check frames --wav`

```sh
matnes-check frames --rom R.nes --frames 300 --ppm picture.ppm --wav sound.wav [--play s.mnr]
```

writes the same signal the frontends get (`mixApu` → `PcmGenerator`, 48 kHz)
as mono 16-bit PCM WAV, without rate adjustment. It can be combined with
`--hold`, `--play` and `--region`, so that a recording gives the same audio every
time. CTest `wav_cli` checks the header, the number of samples in NTSC and PAL and
that TROM `apu` is audible.

## Tests

`test/audio_output_test.cpp`:
- The mix tables against the formula, including the weights 3/2/1 in TND.
- One emulated second gives 48000 (and 44100) samples to within one sample, in both
  NTSC and PAL.
- A synthetic 1 kHz square wave keeps 2000 ± 4 zero crossings through
  the filter.
- Ring buffer overflow/underflow and padding.
- The rate follower's limits ±0.5 %; 48240 samples at +0.5 %.
- The session with TROM `apu` (tones): the number of samples follows exactly the
  CPU cycles run, peak > 0.05, no overflows, and pause empties the queue.

The Pages smoke script checks the web API: about 799 samples per picture at
48 kHz, that reading drains the queue and that pause resets.

Performance (x86, Release, Batman): 2.33 ms/picture without audio and 2.79 ms/picture with.
The per-cycle mix is a candidate for H (cache the mix until a channel changes level).

Remaining in E: comparison of music and simultaneous effects against a
PAL reference (D2/G) and 5B (E3, optional).
