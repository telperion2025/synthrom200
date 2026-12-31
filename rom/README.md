# Synthetic ROM source

This directory holds the clean-room source of the synthetic RISC OS
2.00-compatible boot ROM. Nothing Acorn-derived may be committed here (see
the top-level [NOTICE](../NOTICE)).

- `mksynthrom.c` hand-encodes the 512 KB boot image. Build it and generate
  the image with `make -C rom` (or `make` from the top level). It refuses to
  build on non-encodable immediates, out-of-range offsets or branches,
  overlapping fixed ROM/RAM ranges and ARM2-illegal `MUL` forms.
- `latin1.h` draws characters 128 to 255 and says which of them Alt types.
- `c/` holds the parts written in C: BBC BASIC, the mouse, pointer, memory
  map and patterns of the kernel (`kernel.c`), the printer and serial ports
  (`printer.c`, `serial.c`), expansion cards (`podule.c`), handlers and the smaller calls (`more.c`), vectors,
  events and service calls (`hooks.c`), some sprite calls (`sprops.c`), `*Configure` and what is
  started after a reset (`config.c`), paths (`path.c`), `OS_FSControl` (`fscontrol.c`),
  the filing systems of modules (`fsmodule.c`), those that get whole path names, like
  HostFS (`whole.c`), discs and
  directories (`disc.c`), floppy discs (`floppy.c`, commands in
  `adfsmod.S`) with the map of E format and newer hard discs (`newmap.c`) and hard discs (`hard.c`), the calls for
  sectors and tracks (`discop.c`), filing systems that modules make with FileCore
  (`created.c`), `*Backup` (`backup.c`), the sound
  system (`sound.c`, `voices.c`), the font manager (`font*.c`), `ColourTrans`
  (`colour.c`), `Draw` (`draw.c`) and the hourglass (`hourglass.c`), the window manager (`wimp*.c`), the
  desktop (`manager.c`, `filer.c`, `palette.c`), the Shared C Library (`clib*`) and the
  floating point instructions (`fpe*`, `real*`). The last two and the network modules of `../econet` are
  packed by `pack.c` and unpacked by `library.c` and `librarymod.S`. `c/build.sh` compiles them for the ARM2
  into `c/image.inc`, which is in the repository, so that building the ROM
  needs no ARM compiler. `c/art.py` draws the sprites and packs them;
  `wimp.c` unpacks them (21K, in the module area) when the desktop starts.
- `asm.h` provides labels and deferred fixups (branches and PC-relative
  literals); `asm_test.c` unit-tests it (`make -C rom test`).
- `synthrom200.sha256` is the expected digest of the generated image;
  `verify.sh` checks it.

The image is written to `roms/synthrom200` at the repository root (`roms/`
is gitignored: runtime data, never committed). Test it on Arculator with
`make arculator` (see [../scripts/arculator-test.sh](../scripts/arculator-test.sh)).

Source is written from public documentation only: RISC OS PRMs, ARM ARM,
Acorn MEMC/VIDC/IOC/WD1772/PCF8583 documentation.
