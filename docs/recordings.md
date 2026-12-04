# Input recording and playback (ST2)

A recording (`.mnr`) is a small text file that plays back the same button presses
frame by frame, from cold start or from an embedded savestate.

```text
MATNES-RECORDING 1
rom-crc D30B494C        CRC32 over PRG followed by CHR (like the board profiles)
region ntsc             ntsc | pal
emulator 0.1.0.fc21cef  informational: the matnes version that wrote the file
start cold              cold | state <savestate in base64 on one line>
frames 300              number of frames the recording covers
# frame pad1 pad2
9 08 00                 from frame 9 (0-based): controller 1 = Start
11 00 00
19 80 00                right
59 81 00                right + A
```

A line is written only when a mask changes; empty lines and `#` are ignored.
The masks are hex with the same bits as `button::*` (A=$01, B=$02, Select=$04,
Start=$08, Up=$10, Down=$20, Left=$40, Right=$80). Line *F* applies while frame
*F* is emulated, until the next line.

```sh
# Record with --hold (or another source) and play back:
matnes-check frames --rom R.nes --frames 300 --ppm a.ppm --hold 10-11:start --record s.mnr
matnes-check frames --rom R.nes --ppm b.ppm --play s.mnr          # same frame as a.ppm
# Start the recording at frame 120 with an embedded savestate:
matnes-check frames --rom R.nes --frames 300 --ppm c.ppm --play s.mnr --record part.mnr --record-start 120
```

`--play` without `--frames` runs the length of the recording. Playback checks
ROM CRC and region and loads an embedded savestate before the first frame. A wrong
ROM or region gives a clear error. `--play` and `--hold` cannot be
combined.

API (`src/recording.h`): `Recording`, `formatRecording`, `parseRecording`
(errors give the line number), `InputRecorder`, `Recording::padsAt` and
`prepareMachineForRecording`. The frontends use the same core for recording
in native and on the web.

Tests: `test/recording_test.cpp` (format, changes, base64, embedded
state, wrong ROM or region, malformed files) and CTest `rostbit`.
`rostbit` records a session, plays it back with identical events and
an identical frame, and then plays back from an embedded savestate to the same
final frame.
