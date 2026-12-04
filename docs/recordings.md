# Inspelning och uppspelning av input (ST2)

En inspelning (`.mnr`) är en liten textfil som spelar upp samma knapptryck
bild för bild, från kallstart eller från ett inbäddat savestate.

```text
MATNES-RECORDING 1
rom-crc D30B494C        CRC32 över PRG följt av CHR (som kortprofilerna)
region ntsc             ntsc | pal
emulator 0.1.0.fc21cef  informativt: matnes-versionen som skrev filen
start cold              cold | state <savestate i base64 på en rad>
frames 300              antal bilder som inspelningen täcker
# frame pad1 pad2
9 08 00                 från bild 9 (0-baserad): handkontroll 1 = Start
11 00 00
19 80 00                höger
59 81 00                höger + A
```

En rad skrivs bara när en mask ändras; tomma rader och `#` ignoreras.
Maskerna är hex med samma bitar som `button::*` (A=$01, B=$02, Select=$04,
Start=$08, Upp=$10, Ner=$20, Vänster=$40, Höger=$80). Rad *F* gäller medan bild
*F* emuleras, tills nästa rad.

```sh
# Spela in med --hold (eller annan källa) och spela upp:
matnes-check frames --rom R.nes --frames 300 --ppm a.ppm --hold 10-11:start --record s.mnr
matnes-check frames --rom R.nes --ppm b.ppm --play s.mnr          # samma bild som a.ppm
# Börja inspelningen vid bild 120 med inbäddat savestate:
matnes-check frames --rom R.nes --frames 300 --ppm c.ppm --play s.mnr --record del.mnr --record-start 120
```

`--play` utan `--frames` kör inspelningens längd. Uppspelning kontrollerar
ROM-CRC och region och laddar ett inbäddat savestate före första bilden. Fel
ROM eller region ger ett tydligt fel. `--play` och `--hold` går inte att
kombinera.

API (`src/recording.h`): `Recording`, `formatRecording`, `parseRecording`
(fel anger radnummer), `InputRecorder`, `Recording::padsAt` och
`prepareMachineForRecording`. Frontenderna använder samma kärna för inspelning
i native och webben.

Tester: `test/recording_test.cpp` (format, ändringar, base64, inbäddat
tillstånd, fel ROM eller region, felaktiga filer) och CTest `rostbit`.
`rostbit` spelar in en session, spelar upp den med identiska händelser och
identisk bild, och spelar sedan upp från ett inbäddat savestate till samma
slutbild.
