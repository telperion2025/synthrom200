# synthrom200

**synthrom200** is a clean-room project to create a **synthetic replacement ROM
for Acorn RISC OS 2.00**, for use as the boot ROM in 26-bit Archimedes machine
emulation (SOPHIE-class emulators). The synthetic ROM is written from scratch
from public documentation (RISC OS PRMs, ARM ARM, Acorn device documentation);
it contains **no Acorn ROM code and no Acorn ROM images** (see
[NOTICE](NOTICE)).

## Why

The original RISC OS 2.00 ROM image (`ROM200`) has unconfirmed redistribution
rights, so it cannot ship with emulator code. It also exhibits a boot derail
(~15.5M cycles into a USR-mode march) in the SOPHIE machine model that is
tracked as [SOPHIE issue #3](https://github.com/telperion2025/SOPHIE/issues/3).
A synthetic ROM sidesteps both problems: it is freely distributable, and its
boot path can be made correct by construction. The issue #3 investigation is
preserved here as the behavioral reference in
[docs/rom200-boot-analysis.md](docs/rom200-boot-analysis.md); licensing: [NOTICE](NOTICE), [docs/third-party-licences.md](docs/third-party-licences.md).

## Repository layout

```text
emu/          26-bit Archimedes emulator tier, vendored from SOPHIE@main
              (arm26 core, MEMC/VIDC/IOC/FDC/CMOS machine models, host layer,
              tests, tools, JS reference) - the testbed the synthetic ROM boots on
rom/          synthetic ROM source (to be written; see rom/README.md)
docs/         reference-manual.md, user-manual.md (vendored from SOPHIE) +
              rom200-boot-analysis.md (issue #3 behavioral spec) +
              rom200-gap-backlog.md / rom-reconstruction-roadmap.md /
              reconstruction-rules.md (milestone tracker for the synthetic
              ROM, adopted from SOPHIE)
.github/      CI: build + full test suite on push/PR
LICENSE       Apache-2.0 (original code)
NOTICE        licensing and clean-room boundaries
```

## Acceptance criteria (boot)

The synthetic ROM, loaded as `roms/synthrom200`, must under
`emu/tools/romboot`:

1. complete POST and memory setup without data aborts;
2. reach a stable SVC-mode idle loop (the behaviour ROM200 shows at
   `pc=0x0381d978` during cycles 1M-15.5M) and stay there for 150M+ cycles;
3. print the boot banner and reach the Supervisor `*` prompt with text on
   screen (the ROM300/1MB MAME reference behaviour), i.e. never enter the
   OS_GenerateError loop class documented in the analysis.

## Build and test

Requirements: a C11 compiler (`cc`), `make`, optionally `node` for the JS
reference benchmark.

```sh
make          # build the emulator library, tests and tools
make test     # full test suite (191 assertions: arm26 50 + arm26_ext 15 +
              # mmio 9 + machine 28 + host 11 + fdc 33 + edge 31 + cmos 14)
make rom      # build rom/mksynthrom and generate roms/synthrom200
make acceptance  # boot acceptance test for roms/synthrom200 (rom/acceptance.sh)
make verify-rom  # check roms/synthrom200 against rom/synthrom200.sha256
make check    # build, tests, boot acceptance and byte-identical ROM check
make bench    # C benchmark, then the JS reference benchmark if node is present
```

`rom/synthrom200.sha256` records the expected digest of the generated ROM.
Intentional generator changes must update it in the same commit; `make
verify-rom` and CI fail otherwise.

Once a synthetic ROM image exists, place it at `roms/synthrom200` (runtime
data, gitignored) and smoke-boot it:

```sh
emu/tools/romboot roms/synthrom200 150000000
```

No target hardware and no proprietary ROM image is needed for any of the above.

## Licensing

Original code (the vendored emulator tier and everything written here) is
Apache-2.0 - see [LICENSE](LICENSE) and [NOTICE](NOTICE). The synthetic ROM is
a clean-room work derived from public specifications only; no Acorn RISC OS
2.00 code, no ROM dumps, and no disassembly-derived material may be committed
here. GPL'd reference emulators (RPCEmu, RPCEmu Extended) and the closed
Arculator are behavioural references and credits only.
