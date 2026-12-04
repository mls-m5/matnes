# B2: CPU bus address owners and open bus

## Address map

`Bus` (`src/bus.h`) still owns the internal 2 KiB of RAM. Everything else is decoded by
`CpuIoMap` (`src/cpu_io_map.*`), which `Machine` attaches as the bus's only
component. The owner is chosen per address **and direction** with the `constexpr` functions
`cpuReadOwner`/`cpuWriteOwner`. The same functions are used by the emulator and tested
with `static_assert`.

| Address | Read | Write |
|---|---|---|
| `$0000..1FFF` | RAM, mirrored every 2 KiB | RAM |
| `$2000..3FFF` | PPU register `address & 7` | PPU register `address & 7` |
| `$4000..4013` | none (open bus) | APU |
| `$4014` | none (open bus) | OAM DMA port |
| `$4015` | APU status, bit 5 open bus | APU |
| `$4016` | controller 1, D0..D4 | controller strobe |
| `$4017` | controller 2, D0..D4 (**never APU**) | APU (frame counter) |
| `$4018..401F` | none | none |
| `$4020..FFFF` | the cartridge | the cartridge |

`$2008` is thus PPUCTRL and `$3FFF` is register 7. The cartridge gets
`$4020..FFFF`. NROM and upcoming mappers respond themselves only where the board has
something; the rest of the range becomes open bus.

## Open bus

The bus remembers the last driven value: every read that someone responds to and every
write. A read that nobody responds to returns that value. Example:
`LDA $5000` gives `$50`, because the operand's high byte was the last driven value.
Partially driven ports get the bus value for the undriven lines via
`IBusComponent::readWithOpenBus`:

- The controller ports drive D0..D4. D5..D7 come from open bus, so
  `LDA $4016` with a port that returns `$FF` gives `$5F`.
- `$4015` drives all bits except bit 5.
- PPU reads return the whole byte. The PPU's own I/O latch belongs to C1.

Simplification: on a real 2A03 the `$4015` read is internal and does not change the external
data bus. Here it also updates the latch. This only affects a program
that reads `$4015` and immediately afterwards an undriven address.

`peek` (debugger) uses `peekWithOpenBus`/`peekRegister`/`peekStatus`. It
calls no read port, does not change the bus latch and returns `nullopt` for
addresses that nobody owns. `Bus::read` is therefore no longer `const`. Tests that
read via a const `cpu()` with a real bus read now use `peek`.

## Ports (seams), not emulation

`src/machine_devices.h` defines:

- `IPpu`: clock/NMI from B1 plus `writeRegister`/`readRegister`/`peekRegister`
  for registers 0..7.
- `IApu`: clock/IRQ plus `writeRegister(address)`, `readStatus`/`peekStatus`.
- `IControllerPorts`: `writeStrobe`, `read(port)`, `peek(port)`. The machine creates
  `ControllerPortsCounter` if none is given.
- `IOamDmaPort`: `$4014` is only recorded as `Machine::pendingOamDmaPage()`.
  The copy and the CPU stall belong to C3.

The default implementations `PpuClockCounter`, `ApuClockCounter` and
`ControllerPortsCounter` log calls and respond with zero. They emulate no registers.

## Tests

`test/cpu_io_map_test.cpp`:

- `static_assert` on the owner tables and on a bare `Bus`: RAM mirroring and that
  open bus is the last driven value (even a zero from RAM).
- A hand-assembled CPU program runs real bus cycles against logging doubles:
  - `$2008` and `$3FFF` reach PPU registers 0 and 7.
  - `LDA $4017` reads controller 2 and does not reach the APU. `STA $4017` reaches the APU.
  - `$4014`, `$4016` and `$4013` reach the right port, `$4018` none.
  - `$0800` mirrors `$0000`.
  - Open bus for `$5000`, `$4014` and the undriven bits in `$4016/$4017/$4015`.
- `peek($2002)`, `peek($4015)` and `peek($4016)` call no read port and do not change
  open bus.

Verified 2026-12-04: CTest 18/18 in headless Debug. A5 is unchanged:
nestest matches 5003 lines and 14572 cycles, and all 16 Blargg subtests
pass with the same cycle counts as in the [A5 table](cpu-reference-checks.md).
The WASM web build and the combined WASM tests (16 suites) pass. There are no new
warnings in changed files with `-Wall -Wextra -Wpedantic -Wconversion
-Wsign-conversion -Wshadow`.
