# matnes

NES-emulator under utveckling. Se [TODO.md](TODO.md) för spelmålen och återstående arbete.

## Bygga

```sh
cmake -S . -B build             # Release är standard: fullt tempo för spelen
cmake --build build --parallel
ctest --test-dir build --output-on-failure -j4
```

Utan byggtyp blir det **Release** (med LTO). Ett Debug-bygge
(`-DCMAKE_BUILD_TYPE=Debug`) är flera gånger långsammare och hinner inte med
ett spel i full fart. Fönstret varnar då med "Emuleringen hinner inte med
(Debug-bygge?)" och visar uppmätta ms per bild. `-DMATNES_BUILD_GUI=OFF` bygger
bara kärnan och verktygen; standard är att även fönstret `matnes` byggs
(SDL2 och OpenGL ES 3).

## Spela

```sh
build/matnes SPEL.nes
```

| Spelare 1 | Spelare 2 | Funktion |
|---|---|---|
| `W` `A` `S` `D` eller piltangenterna | numeriska `8` `4` `2` `6` | riktning |
| `K` | numeriska `3` | A |
| `J` | numeriska `1` | B |
| `Backsteg` / höger `Shift` | numeriska `−` | Select |
| `Enter` | numeriska `Enter` | Start |

Alla knappar kan ändras i pausmenyn (`Esc`, på handkontroll Select+Start eller
Guide). USB-handkontroller fungerar för spelare 1 och 2 och kan kopplas in
under spelets gång: kända kontroller får standardlayouten, övriga kan mappas
fritt. Övriga snabbtangenter, som aldrig kan bli NES-knappar:

| Tangent | Funktion |
|---|---|
| `Esc` | pausmeny (knappar, läge, sparplatser, helskärm, skalning, sprites, version) |
| `F` / `Alt`+`Enter` | helskärm (heltalsskalning med svarta kanter, eller fyll i menyn) |
| `P`, `R` | paus, återställ |
| `M` | bildtakt: 60 Hz NTSC / PAL låst / exakt PAL (sparas per spel) |
| `L` | 8-spritesgränsen per rad av/på (av som standard; sparas per spel) |
| `0`–`9`, `F5`, `F9`, `Tab` | sparplats, spara, ladda, spola tillbaka (håll) |
| `F12` | spela in/stoppa inspelning |
| `F1`–`F4`, `F6`–`F8`, `F10`, `F11` | felsökningsfönster, stegning, RAM-sökning och lås |

Spritegränsen: med gränsen av ritas alla sprites utan flimmer, men allt som
spelet själv ser (sprite-overflow, sprite-0-träff) är som på hårdvaran. Spel som
medvetet döljer sprites med gränsen behöver den på.

Webbversionen har samma tangenter och handkontrollstöd (Gamepad API),
knappinställningar, helskärm och spritegräns i sidans inställningspanel.

### Version

Versionen har formatet `major.minor.steg.hash[-dirty]` och tas fram vid varje
bygge ur `git describe --tags --long --dirty --match 'v*'`
(`cmake/matnes_version.cmake` skriver `generated/matnes_version.h`):

- `major.minor` och startsteget kommer från den senaste taggen `vX.Y.Z`.
- `steg` är Z plus antalet commits sedan taggen, och `hash` är den korta
  commit-hashen. `-dirty` läggs till när arbetskatalogen har ändringar.
  Exempel: `0.1.0.fc21cef` på taggen och senare `0.1.7.abc1234-dirty`.
- Utan git eller tagg blir versionen `0.1.0.unknown`.

Headern skrivs bara om när versionen ändras, så ett oförändrat bygge
kompilerar inget nytt.

Versionen visas med `matnes --version`, `matnes-check --version` och
`matnes-asm --version`, i fönstertiteln och felsökningsvyn, och överst på
webbsidan. Den skrivs också som information (inget krav vid inläsning) i
savestates (sektionen `INFO`, se `matnes-check state info`) och i `.mnr`-
inspelningar (`emulator`). Pages-bygget hämtar hela historiken
(`fetch-depth: 0`), så att taggen finns. Taggen måste vara pushad.
