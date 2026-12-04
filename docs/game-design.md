# Rostbit – vårt eget exempelspel

Ett litet, originellt plattformsspel i sidovy för NES, byggt med projektets
assembler och körbart i matnes. Allt innehåll (kod, grafik, ljud, namn) är
eget. **Licens: © Mattias Lasersköld, alla rättigheter förbehållna** tills
ägaren väljer något annat; källfilerna märks så och spelet släpps inte under
en fri licens. Projektets testprogram (TROM) är separata och får vara CC0. Spelet låter sig inspireras av *genren*
(springa, hoppa, skjuta, bosstrider), men kopierar inga figurer, banor,
grafik eller musik från andra spel.

Detta är ett första utkast. Ändra fritt när bättre idéer dyker upp.

## Idé

En gammal, övergiven gruvanläggning djupt under jord har vaknat till liv igen:
maskinerna går av sig själva och tunnlarna fylls av trasiga robotar.
Du är **Bitt**, en liten bärgningsrobot med en lampa på huvudet och en
gnistkanon i armen. Ta dig nedåt genom gruvan, samla reservdelar och stäng av
*Kärnan* som styr allt.

Ton: lite ensamt och mörkt, men charmigt. Mörka bakgrunder med varma
lampljus, rost och gröna mossfläckar.

## Kontroller

| Knapp | Handling |
|---|---|
| Vänster/höger | Springa (kort acceleration, tydlig inbromsning) |
| A | Hoppa. Släpp tidigt för lägre hopp (variabel höjd) |
| B | Skjut en gnista framåt, högst tre samtidigt på skärmen |
| Håll B ~1 s, släpp | Laddat skott som går igenom flera fiender |
| Start | Paus |

## Kärnmekanik

- **Rörelse och hopp** ska kännas exakt: fast hoppbåge, liten "coyote time"
  (några bildrutor efter kanten) och buffrat hopp strax före landning.
- **Gnistkanonen**: korta, snabba skott; laddning syns som blinkande palett.
- **Magnetfötter** (egen twist, upplåses i bana 2): på blå metallplattor i
  taket kan Bitt hålla A för att vända på gravitationen och gå i taket tills
  plattan tar slut. Ger banor med pussel och alternativa vägar.
- **Energi**: 8 hälsosteg i HUD. Batterier fyller på, bultar ger poäng och
  100 bultar ger ett extraliv.
- **Kontrollpunkter**: lampor på väggen som tänds när man passerar.

## Fiender (första bana)

| Namn | Beteende |
|---|---|
| Krypare | Går fram och tillbaka på en plattform, vänder vid kanter |
| Studsare | Hoppar mot spelaren med jämna mellanrum |
| Fladdrare | Flygande drönare i sinusbana, dyker när spelaren är under |
| Tornet | Står still, skjuter långsamma kulor i fyra riktningar |

## Bana 1: Schaktet (MVP)

Horisontellt scrollande bana, ca 8–10 skärmar bred, uppbyggd av 16×16
metatiles. Stigande svårighet: lugn början, några gropar, en sektion med
rörliga plattformar, en kontrollpunkt i mitten. Avslutas med ett bossrum.

**Boss: Borren** – en stor borrmaskin som rör sig mellan rummets väggar,
borrar upp sten som faller från taket och blir sårbar när borren fastnat i
väggen.

## Teknisk ram

- **Mapper 0 / NROM-256**: 32 KiB PRG, 8 KiB CHR-ROM (via ASM5). Byter till
  en större mapper först om innehållet kräver det.
- 8×8-sprites, spelfigur 16×24 (2×3 sprites), fiender 16×16.
- Horisontell scroll med vertikal spegling; ny kolumn ritas i vblank.
- Sprite-0-hit eller statisk HUD överst för poäng och energi.
- Ljud: en enkel ljuddrivare för pulse/triangle/noise (E1), några effekter
  (hopp, skott, träff, plock) och en kort loopande melodi.
- NTSC som standard; ska även gå i PAL (fysik per bildruta, men testas i båda).

## Grafik

Vi genererar egen pixelgrafik som platshållare: Bitt, fiender, tiles för
gruvan, föremål, siffror och ett litet typsnitt. Ägaren kan när som helst
ersätta en PNG (4 färger per palett, 8×8-rutnät) med egen grafik.

## Etapper

Se SPEL1–SPEL3 i [roadmapen](sunsoft-roadmap.md).
