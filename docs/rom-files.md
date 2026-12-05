# ROM files: .nes and .zip

Every frontend accepts a plain `.nes` file or a `.zip` with the `.nes` inside,
because ROMs are commonly stored zipped. The unpacking is one piece of C++
(`src/rom_file.*` on top of `src/zip_reader.*` and `src/inflate.*`), shared by
`matnes`, `matnes-check` and the web page. Everything after loading
(per-game picture rate and sprite limit, savestates, recordings, checkpoints)
sees the unpacked `.nes` bytes, so a game has the same PRG+CHR CRC whether it
came zipped or not.

## What is read

- The central directory, and **stored** (method 0) and **deflate** (method 8)
  entries. Inflate is the project's own (`src/inflate.*`, shared with the PNG
  reader), so no zlib is needed.
- The CRC-32 and size of the chosen entry are verified.
- Rejected with a clear message that names the file: ZIP64 archives,
  encrypted entries, split (multi-part) archives, other compression methods,
  damaged headers or data, and a zip without any `.nes` (the message lists
  what it holds).
- Limits against zip bombs: an unpacked `.nes` may be at most 8 MiB, and it
  is refused before inflating when the directory says it is larger. Inflating
  also stops at the size the directory gives. A zip file may be at most 64 MiB.
- `__MACOSX/` folders and `._` metadata files are ignored.

## Several games in one zip

- **Command line:** `matnes-check` and `matnes` report the list. Name one
  entry as a path inside the archive, `ARCHIVE.zip/ENTRY.nes`, for example
  `matnes "Pack.zip/games/Second.nes"`. The entry may be given with its
  folders or, when unique, by its file name alone.
- **Console launcher (`matnes --console`):** lists `.nes` and `.zip` files. A
  zip with one `.nes` is one row; a zip with several gives one row per game.
  Zips that cannot be read are left out.
- **Web:** a small chooser over the screen lists the games; Esc or Cancel
  keeps the running game.

## Side files and stored ROMs

- Native slots and recordings go next to the ROM: `Game.zip.slot1.mnss`, and
  for an entry of a zip with several games `Pack.zip.Second.nes.slot1.mnss`.
- The web page keeps the unpacked `.nes` in IndexedDB under its PRG+CHR CRC,
  shown with the zip's name (`Pack.zip: Second` for one of several games).

## Tests

- `zip_test` builds zips in the test: stored, and deflated with its own
  fixed-Huffman encoder (literals and back-references), a bad CRC, an
  encrypted flag, an unknown method, ZIP64, a size lie (zip bomb), a
  truncated file, no `.nes`, several `.nes` with folders and macOS metadata,
  and `ARCHIVE.zip/ENTRY.nes` paths on disk with `loadRom`.
- `zip_cli` zips `ram-smoke.nes` with CMake's own zip writer (libarchive,
  deflate) and requires the `matnes-check` trace of the zip and of an entry
  path to equal the plain file, plus the messages for several and no `.nes`.
- `launcher_test` lists single-game, multi-game, broken and non-game zips.
- `native_cli` opens a zipped TROM in the window and requires the same RAM
  and window picture as the plain file.
- `tools/web-browser-check.cjs` (headless Chromium) drops zips made with
  Node's zlib: one game starts at once, two show the chooser, Esc cancels,
  and the stored name is the zip's.
- Checked locally (2026-12-04) with the owner's real zips (deflate with
  dynamic Huffman codes, UTF-8 name flag), which are never committed: both
  Batman zips unpack to the known dumps (CRC32 `BA327FD9` Europe, `03EC46AF`
  USA) and pass `matnes-check state-verify`. Gimmick (Japan) unpacks and then
  asks for an explicit board profile, as its plain `.nes` does. The launcher
  lists them, and the web page plays the zip.
- Regions (2026-12-05), owner's files: every European ROM loads as PAL and
  every USA/Japan one as NTSC. Super Mario Bros. 3 (Europe), with an iNES 1.0
  header, is now a known dump (CRC32 `1ED5C801`); Blaster Master (USA), Mega
  Man 3 (USA) and Super Mario Bros. (Japan, USA) get NTSC from the filename
  hint. The file name is read by `cartrige::loadRom(path)`, the window, the
  web page (`matnes_unpack_rom`'s name and entry) and the libretro core
  (`game->path`).
