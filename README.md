# synthrom200

**synthrom200** is a clean-room project to create a **synthetic replacement ROM
for Acorn RISC OS 2.00**, for use as the boot ROM in 26-bit Archimedes
emulators. The ROM is written from scratch from public documentation (RISC OS
PRMs, ARM ARM, Acorn device documentation); it contains **no Acorn ROM code
and no Acorn ROM images** (see [NOTICE](NOTICE)).

**Arculator is the reference emulator.** Every change is checked by booting
the ROM in Arculator as a 1 MB, 2 MB and 4 MB A3000 and typing commands at
its prompt ([scripts/arculator-test.sh](scripts/arculator-test.sh)).

## Why

The original RISC OS 2.00 ROM image has unconfirmed redistribution rights, so
it cannot ship with emulator code. A synthetic ROM is freely distributable.

## What it does today

On Arculator (A3000, 1/2/4 MB) the ROM:

- sizes RAM and programs MEMC with the matching page size;
- boots in SVC mode;
- initialises the module chain, FileSwitch, ResourceFS and ADFS;
- does what the battery-backed memory says (`*Configure`, `*Status`): runs the
  boot file of the disc and starts the desktop, or shows a `*` prompt;
- speaks the Archimedes keyboard protocol, so you can type at the prompt,
  and resets with Ctrl-Break;
- loads and runs Absolute programs from an ADFS floppy (`Hello`, `*Run Hello`,
  `/Hello`), with SWIs decoded from the instruction, RISC OS 2 numbers and the
  X bit;
- edits the command line (Backspace, Delete, Ctrl-U, copying with the cursor keys);
- redirects commands (`{ > file }`, `{ < file }`, `{ >> file }`), also to devices such as
  `null:` and `vdu:`;
- starts applications (`!App` directories), Obey files and aliases, and looks for
  programs along `Run$Path`;
- loads and runs relocatable modules (`*RMLoad`, `*Modules`, `*Help <name>`, ...);
- runs with interrupts on, so the clock ticks and Escape works while a program
  runs, and reads the date and time from the real-time clock;
- runs kernel commands (`*Set`, `*Show`, `*Eval`, `*If`, `*Key`, `*Exec`,
  `*Spool`, `*Time`, ...) and 37 filing commands on ADFS floppies (`*Cat`,
  `*Copy`, `*Type`, `*Build`, `*Wipe`, ...), and reports errors such as
  `Unknown command`;
- draws text with outline fonts from a disc, smoothed, also in the desktop;
- has the debugger, sprite, country and module commands of RISC OS 2
  (`*Memory`, `*SLoad`, `*Country`, `*Unplug`, ...) and nearly all options of
  `*Configure`;
- finds expansion cards, starts the modules they carry and passes on their interrupts;
- shares a directory of the host, through the HostFS that comes with Arculator (below);
- plays sounds: the bell, `*Sound`, BASIC's `SOUND`, voices and the queue;
- reports faults ("Abort on data transfer at &xxxxxxxx", ...) and returns to
  the prompt.

It is far from a complete RISC OS 2.00: see
[docs/status.md](docs/status.md) and the feature backlog in
[docs/rom200-gap-backlog.md](docs/rom200-gap-backlog.md).

## Repository layout

```text
rom/          ROM generator (mksynthrom.c, oscalls.h), assembler helper
              (asm.h) and its unit tests, expected ROM hash
econet/       a virtual network for Arculator: a card with the network modules, and
              a file and printer server that shares a folder of your computer
scripts/      Arculator test driver and its expected markers
docs/         status, gap backlog, reconstruction rules, licence inventory
.github/      CI: generator tests, ROM hash, Arculator boot/keyboard test
LICENSE       Apache-2.0
NOTICE        licensing and clean-room boundaries
```

## Sharing files with the host

Arculator has a filing system for this, HostFS, and this ROM runs it:

1. Put files into the directory `hostfs` beside the Arculator program. A name that
   ends in a comma and three hexadecimal digits gives the file type: `Prog,ffb` is
   a BASIC program. A plain `.txt` file is text.
2. Leave the support ROM of the machine switched on in Arculator's configuration, as it
   is at first. Its file is `roms/arcrom_ext`, which Arculator brings.
3. Click on the HostFS icon at the left of the icon bar, or type `*HostFS` and `*Cat`.

What is saved, copied or dragged there is on the host at once. A dot in a name of the host
is a `/` here. More in [docs/status.md](docs/status.md).

## Build and test

Requirements: a C11 compiler and `make`. The Arculator test also needs
`git`, autotools, SDL2, wxWidgets 3.2, zlib, Xvfb, xdotool, ImageMagick and
Python 3 with PIL
(on Debian/Ubuntu: `build-essential autoconf automake libtool libsdl2-dev
libwxgtk3.2-dev zlib1g-dev xvfb xdotool imagemagick python3-pil`).

```sh
make             # build rom/mksynthrom and generate roms/synthrom200
make rom-test    # unit tests for the encoders and the assembler layer
make verify-rom  # check roms/synthrom200 against rom/synthrom200.sha256
make arculator   # boot + keyboard test on Arculator (about 2-3 minutes)
make programs    # run programs from a floppy on Arculator (after make arculator)
make check       # all of the above
make camp        # full boot camp: 18 machines, ~100 commands, keyboard, screen, disc (~30 min)
```

`make arculator` clones Arculator (pinned commit) into `.arculator/`, builds
it with a small trace hook, boots the ROM headless under Xvfb, types `HEAP`
and `help` at the prompt and checks the results. Screenshots and logs go to
`arculator-out/`.

`make camp` (`scripts/camp/`) drives the ROM in Arculator the way a user
would. It types at the prompt, reads the screen back as text and checks a
freshly built ADFS floppy, then reports which known failings are still
present in `camp-out/report.md`. See `scripts/camp/README.md`.

`rom/synthrom200.sha256` records the expected digest of the generated ROM.
Intentional generator changes must update it in the same commit; `make
verify-rom` and CI fail otherwise.

To use the ROM in Arculator yourself, copy `roms/synthrom200` into
Arculator's `roms/riscos200/` folder (alone) and choose an A3000
configuration with the RISC OS 2.00 ROM set.

For the network, `Net:` files and printing to your computer, see
[econet/README.md](econet/README.md).

## Licensing

Original code is Apache-2.0 - see [LICENSE](LICENSE) and [NOTICE](NOTICE).
The synthetic ROM is a clean-room work derived from public specifications
only; no Acorn RISC OS 2.00 code, no ROM dumps, and no disassembly-derived
material may be committed here. GPL'd emulators (Arculator, RPCEmu) are
behavioural references and test platforms only. See
[docs/third-party-licences.md](docs/third-party-licences.md).
