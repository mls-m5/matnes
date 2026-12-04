# B2: CPU-bussens adressägare och öppen buss

## Adresskarta

`Bus` (`src/bus.h`) äger fortfarande internt 2 KiB RAM. Allt annat avkodas av
`CpuIoMap` (`src/cpu_io_map.*`), som `Machine` ansluter som bussens enda
komponent. Ägaren väljs per adress **och riktning** med `constexpr`-funktionerna
`cpuReadOwner`/`cpuWriteOwner`. Samma funktioner används av emulatorn och testas
med `static_assert`.

| Adress | Läsning | Skrivning |
|---|---|---|
| `$0000..1FFF` | RAM, speglat var 2 KiB | RAM |
| `$2000..3FFF` | PPU-register `address & 7` | PPU-register `address & 7` |
| `$4000..4013` | ingen (öppen buss) | APU |
| `$4014` | ingen (öppen buss) | OAM-DMA-porten |
| `$4015` | APU-status, bit 5 öppen buss | APU |
| `$4016` | handkontroll 1, D0..D4 | handkontrollernas strobe |
| `$4017` | handkontroll 2, D0..D4 (**aldrig APU**) | APU (frame counter) |
| `$4018..401F` | ingen | ingen |
| `$4020..FFFF` | kassetten | kassetten |

`$2008` är alltså PPUCTRL och `$3FFF` är register 7. Kassetten får
`$4020..FFFF`. NROM och kommande mappers svarar själva bara där kortet har
något; resten av området blir öppen buss.

## Öppen buss

Bussen minns senast drivna värde: varje läsning som någon svarar på och varje
skrivning. En läsning som ingen svarar på returnerar det värdet. Exempel:
`LDA $5000` ger `$50`, eftersom operandens höga byte var det senast drivna värdet.
Delvis drivna portar får bussens värde för de odrivna linjerna via
`IBusComponent::readWithOpenBus`:

- Handkontrollportarna driver D0..D4. D5..D7 kommer från öppen buss, så
  `LDA $4016` med en port som returnerar `$FF` ger `$5F`.
- `$4015` driver alla bitar utom bit 5.
- PPU-läsningar returnerar hela byten. PPU:ns egen I/O-latch hör till C1.

Förenkling: på riktig 2A03 är `$4015`-läsningen intern och ändrar inte den yttre
databussen. Här uppdaterar även den latchen. Detta påverkar bara ett program
som läser `$4015` och direkt därefter en odriven adress.

`peek` (debugger) använder `peekWithOpenBus`/`peekRegister`/`peekStatus`. Den
anropar ingen läsport, ändrar inte bussens latch och ger `nullopt` för
adresser som ingen äger. `Bus::read` är därför inte längre `const`. Tester som
läste via en const-`cpu()` med en riktig bussläsning använder nu `peek`.

## Portar (seams), inte emulering

`src/machine_devices.h` definierar:

- `IPpu`: klocka/NMI från B1 plus `writeRegister`/`readRegister`/`peekRegister`
  för register 0..7.
- `IApu`: klocka/IRQ plus `writeRegister(address)`, `readStatus`/`peekStatus`.
- `IControllerPorts`: `writeStrobe`, `read(port)`, `peek(port)`. Maskinen skapar
  `ControllerPortsCounter` om ingen anges.
- `IOamDmaPort`: `$4014` registreras bara som `Machine::pendingOamDmaPage()`.
  Kopieringen och CPU-stallen hör till C3.

Standardimplementationerna `PpuClockCounter`, `ApuClockCounter` och
`ControllerPortsCounter` loggar anrop och svarar noll. De emulerar inga register.

## Tester

`test/cpu_io_map_test.cpp`:

- `static_assert` på ägartabellerna och på en bar `Bus`: RAM-spegling och att
  öppen buss är senast drivna värde (även en nolla från RAM).
- Ett handassemblerat CPU-program kör verkliga busscykler mot loggande dubblar:
  - `$2008` och `$3FFF` når PPU-register 0 och 7.
  - `LDA $4017` läser handkontroll 2 och når inte APU:n. `STA $4017` når APU:n.
  - `$4014`, `$4016` och `$4013` når rätt port, `$4018` ingen.
  - `$0800` speglar `$0000`.
  - Öppen buss för `$5000`, `$4014` samt de odrivna bitarna i `$4016/$4017/$4015`.
- `peek($2002)`, `peek($4015)` och `peek($4016)` anropar ingen läsport och ändrar
  inte öppen buss.

Verifierat 2026-12-04: CTest 18/18 i huvudlös Debug. A5 är oförändrad:
nestest matchar 5003 rader och 14572 cykler, och alla 16 Blargg-deltester
passerar med samma cykeltal som i [A5-tabellen](cpu-reference-checks.md).
WASM-webbygget och samlade WASM-tester (16 sviter) passerar. Inga nya
varningar finns i ändrade filer med `-Wall -Wextra -Wpedantic -Wconversion
-Wsign-conversion -Wshadow`.
