# Synthetic ROM source

This directory will hold the clean-room source of the synthetic RISC OS
2.00-compatible boot ROM. Nothing Acorn-derived may be committed here (see
the top-level [NOTICE](../NOTICE)).

Conventions:

- Source is written from public documentation only (RISC OS PRMs, ARM ARM,
  Acorn MEMC/VIDC/IOC/WD1772/PCF8583 documentation).
- `mksynthrom.c` (ported from SOPHIE) hand-encodes the boot image; build it and
  generate the image with `make -C rom` (or `make rom` from the top level).
- The built image is placed at `roms/synthrom200` at the repository root
  (`roms/` is gitignored - runtime data, never committed) and is booted with:

  ```sh
  emu/tools/romboot roms/synthrom200 150000000
  emu/tools/sophie  roms/synthrom200 100 --ppm /tmp/frame.ppm
  ```

- Boot acceptance criteria are defined in the top-level
  [README](../README.md#acceptance-criteria-boot) and the behavioural reference
  is [docs/rom200-boot-analysis.md](../docs/rom200-boot-analysis.md).
