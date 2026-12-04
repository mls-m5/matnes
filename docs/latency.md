# LAT: låg och jämn fördröjning

## Var fördröjningen uppstår

1. **Spelets egen logik:** de flesta spel uppdaterar bilden i vblank från förra
   bildens tillstånd och läser handkontrollen efteråt. Ett tryck syns därför
   tidigast i den **andra** bilden, även på riktig NES.
2. **Emulatorn:** när input läses, hur många bilder som ligger i kö till
   skärmen, och ljudsynk som drar i farten.
3. **TV:n:** bildbehandling (rörelseutjämning, brusreducering) kan lägga till
   flera bilder. TV:ns **spelläge** (Game mode) stänger av den. Guiden för
   konsolläget (PI4) tar upp detta.

## Vad matnes gör

- **Sen input:** native och webben läser tangentbord och handkontroller precis
  före varje `advance()`/`matnes_frame`, alltså efter föregående
  presentation. Sessionen sätter knapparna före varje emulerad bild.
- **Högst en bild i kö:** native kör `glFinish()` direkt efter
  `SDL_GL_SwapWindow` (`ScreenRenderer::finish`), så att drivrutinen inte
  buffrar upp flera bilder i förväg. Ingen trippelbuffring.
- **Run-ahead 0–2 bilder** (`EmulatorSession::setRunAhead`; pausmenyn,
  `--run-ahead N`, webbens inställningar): efter varje riktig bild sparas
  tillståndet (ST1). Sessionen kör N bilder till med samma input, utan ljud,
  debugport, krokar eller lås, och visar den sista. Därefter laddas tillståndet
  tillbaka. Den riktiga tidslinjen, ljudet, replays och G-kontrollpunkter är
  oförändrade. Kostnaden är N extra bilder plus en sparning och en laddning per
  bild.
- **Kort ljudkö:** 25 ms i stället för 50 ms (pausmenyn, "AUDIO DELAY"). Sparas
  i `display.txt` tillsammans med run-ahead och skalning.
- **Uppmätt fördröjning:** pausmenyn visar "INPUT TO SCREEN x MS + TV", ett
  glidande medel från inputavläsning till färdig swap. TV:ns egen fördröjning
  tillkommer och måste mätas med kamera.

## Test-ROM och mätning

`examples/tests/latency.asm` (CC0, TROM `latency`) gör hela skärmen vit medan A
hålls på handkontroll 1 och svart annars. NMI:n uppdaterar först bakgrunden
från förra bildens tillstånd och läser sedan handkontrollen, precis som ett
vanligt spel.

`test/latency_test.cpp` mäter genom samma session som frontenderna:

| Run-ahead | Första vita bild efter trycket |
|---|---|
| av | **2** (som på hårdvara för ett sådant spel) |
| 1 | **1** |
| 2 | **1** (tidigare än den första bilden efter trycket går inte) |

Samma test visar att run-ahead 0, 1 och 2 ger **identisk** maskinhash och
lika många ljudsamples efter samma 120 bilder med växlande input.

**På TV med kamera:** starta `latency.nes` i matnes på TV:n, filma skärmen och
handkontrollen med en mobil i 120 eller 240 bilder/s, tryck A några gånger och
räkna bilder från knapptrycket till vit skärm. Gör det med TV:ns spelläge av
och på. EJ MÄTT här, eftersom det saknas hårdvara.
