# E4: mix och ljudenhet

## Kedjan

1. **APU** (`Apu2A03`, agent3) klockas en gång per CPU-cykel av `Machine`.
2. **Mix** (`audio::mix`, `src/audio_output.*`): nesdev:s
   [APU Mixer](https://www.nesdev.org/wiki/APU_Mixer) med uppslagstabeller.
   - `pulse = 95.52 / (8128 / (p1+p2) + 100)`
   - `tnd = 163.67 / (24329 / (3t + 2n + d) + 100)`
   - `mixApu` lägger till en separat skalad expansionssignal (5B, E3) före
     filtrering och klippning. FME-7-korten har ingen, så den är 0: båda
     huvudspelen går med 5B helt frånkopplad.
3. **PCM från emulerad tid** (`PcmGenerator`): `Machine` anropar en
   `ICycleListener` per CPU-cykel efter APU:n. En fraktionell
   fasackumulator (`fas += samplingsfrekvens` per cykel, ett sample när
   `fas ≥ CPU-Hz`) bestämmer när ett sample är klart. Samplet är medelvärdet
   av cyklerna sedan föregående sample (boxfilter), följt av en DC-spärr som
   NES-utgången (~37 Hz vid 48 kHz). Därefter skalas det ×1,25 och klipps
   till ±1.
4. **Ringbuffert** (`SampleRing`, förallokerad, 16384 samples): överflöd
   kastar det äldsta och underflöd fyller med senaste värdet. Båda räknas.
5. **Frontenden** tömmer bufferten efter varje `advance()` och rapporterar sin
   enhetskö (`setAudioBacklog`). Utgångstakten justeras högst ±0,5 % mot ett
   mål på cirka 50 ms. Så följer ljudet den faktiska farten: 60 Hz-läget går
   0,17 % långsammare låst till en 60,00 Hz-skärm utan att ljudet svälter
   eller driver iväg. Ljudet driver aldrig emuleringen.

Laddning, paus och urladdning tömmer kön; ingen gammal ljudkö spelas efter
paus.

## Native (SDL)

SDL-ljud i köläge (`SDL_QueueAudio`, 48 kHz mono float) matas från
huvudloopen. Ingen tråd delar emuleringsdata. Vid start och efter svält fylls
kön med tystnad till målnivån, så att hastighetsföljaren bara behöver hålla
nivån. Vid avslut skrivs statistiken ut:

```text
matnes: audio 48000 Hz device=open produced=719490 peak=0.734 rate-adjust=0.9976 overflows=0 device-starved=0
```

(Batman Europa, 60 Hz-läge, 900 bilder, med SDL:s disk-ljuddrivrutin i
realtid.) Titelmusiken börjar efter cirka 4,5 s, med RMS 0,03–0,08 och
1100–1700 nollgenomgångar per sekund. Utan ljudenhet kör emuleringen tyst.

## Webb (WebAudio)

`AudioContext` skapas vid första klick eller tangenttryckning (webbläsarens
regel). Sessionen sätts till kontextens samplingsfrekvens. Varje
`requestAnimationFrame` hämtar de nya samplen (`matnes_read_audio`) och
schemalägger dem som `AudioBufferSource`-block direkt efter varandra.
Köns längd (`nästa starttid − currentTime`) rapporteras med
`matnes_set_audio_backlog`. Efter ett glapp (dold flik) börjar kön om med
50 ms latens. Paus och ny ROM tömmer kön.

## Huvudlöst: `matnes-check frames --wav`

```sh
matnes-check frames --rom R.nes --frames 300 --ppm bild.ppm --wav ljud.wav [--play s.mnr]
```

skriver samma signal som frontenderna får (`mixApu` → `PcmGenerator`, 48 kHz)
som mono 16-bitars PCM-WAV, utan hastighetsjustering. Det går att kombinera med
`--hold`, `--play` och `--region`, så att en inspelning ger samma ljud varje
gång. CTest `wav_cli` kontrollerar huvudet, antalet samples i NTSC och PAL och
att TROM `apu` hörs.

## Tester

`test/audio_output_test.cpp`:
- Mixtabellerna mot formeln, inklusive vikterna 3/2/1 i TND.
- En emulerad sekund ger 48000 (och 44100) samples inom ett sample, i både
  NTSC och PAL.
- En syntetisk 1 kHz-fyrkantsvåg behåller 2000 ± 4 nollgenomgångar genom
  filtret.
- Ringbuffertens över-/underflöd och utfyllnad.
- Hastighetsföljarens gränser ±0,5 %; 48240 samples vid +0,5 %.
- Sessionen med TROM `apu` (toner): antal samples följer exakt körda
  CPU-cykler, topp > 0,05, inga överflöd, och paus tömmer kön.

Pages-rökskriptet kontrollerar webbens API: cirka 799 samples per bild vid
48 kHz, att läsningen tömmer kön och att paus nollställer.

Prestanda (x86, Release, Batman): 2,33 ms/bild utan ljud och 2,79 ms/bild med.
Mixen per cykel är en kandidat för H (cacha mixen tills en kanal ändrar nivå).

Återstår i E: jämförelse av musik och samtidiga effekter mot en
PAL-referens (D2/G) och 5B (E3, valfritt).
