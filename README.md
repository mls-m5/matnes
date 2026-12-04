# matnes

NES-emulator under utveckling. Se [TODO.md](TODO.md) för spelmålen och återstående arbete.

## Bygga

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure -j4
```

Med `-DMATNES_BUILD_GUI=ON` (standard) byggs även det inbyggda fönstret
`matnes` (SDL2 och OpenGL ES 3).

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
