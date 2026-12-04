# Headless CPU trace (NROM)

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
build/core/matnes-check trace --rom web/examples/ram-smoke.nes --max-cycles 8
```

The tool prints the CPU cycle, PC/opcode and A/X/Y/P/SP before every opcode fetch.
From A4 the timestamp also includes the reset sequence's seven bus cycles:
the first opcode fetch after a cold start has cycle **7**, not 0.
Debugger reads use a side-effect-free `peek`; a missing
peek is reported as an error, not as a normal I/O read.

`--max-cycles` is mandatory and counts program cycles **after** the cold start's
seven reset cycles. The summary gives the same program cycles, while the trace's
`CYC` is the absolute CPU clock. `--instructions N` gives the number of **completed**
instructions (default 3). Exit code 0 means that the requested number managed to run,
not that an arbitrary program is correct; the cycle limit, load errors and CPU errors
give exit code 1. The trace goes to stdout and the summary/errors to stderr.

The example starts `$C123:A9`, `$C125:85`, `$C127:4C` at absolute cycle 7, 9 and 12
(program cycle 0, 2 and 5). With `--instructions 2 --max-cycles 5`, `$0010=$42`
after exactly five program cycles, absolute cycle 12. Both the trace and the budget limit
have regression tests for this explicit reset offset.

The CPU now performs one physical bus access per tick, with separate operand, dummy,
read and write cycles. See [A4's bus and interrupt model](cpu-bus-cycles.md).
PPU/APU and more mapper types remain according to the work plan.

A5 adds `trace --reference PATH --test-mode nestest` and the subcommand
`blargg`. See [the reference gate's protocol and run results](cpu-reference-checks.md).
