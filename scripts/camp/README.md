# Boot camp

A behavioural test campaign for synthrom200 in Arculator. It drives the ROM the way a
user would: it types at the prompt through the emulated keyboard and reads the screen
back as text. It then reports which known failings are still present.

```sh
make camp                         # everything, about 30 minutes
sh scripts/camp/run.sh keys disc  # chosen tests only
```

Results go to `camp-out/`. `camp-out/report.md` is the summary, with one row per check,
each tied to a numbered finding. The JSON, PNG screenshots and emulator logs behind
each check sit in the same folder. `run.sh` exits with status 1 if any check fails, and
at present many do, because the checks record failings that are not fixed yet.

The harness needs the packages listed in `scripts/arculator-test.sh`. If Arculator has
not been built yet, `run.sh` builds it by running that script.

## Tests

| Script | What it does |
|---|---|
| `matrix.py` | Boots 18 machine configurations (A305 to A5000, ARM2/250/3, MEMC1/1a, 512 KB to 16 MB, standard, multisync, VGA and mono monitors) and runs `*Help` on each |
| `commands.py` | Types 100 RISC OS 2 command lines in three groups (`kernel`, `filing`, `apps`) and records the output |
| `keys.py` | Line editing and the keyboard: Backspace, Delete, Ctrl-U, Caps Lock, symbols, a 300-character line, cursor keys, F1 after `*Key`, Tab, auto-repeat, Ctrl-L/G, keypad |
| `vdu.py` | Text colours and mode changes (modes 1, 2, 8, 9, 12, 15 and back to 0) using VDU codes typed as Ctrl keys |
| `disc.py` | Builds an ADFS L floppy (`mkadfs.py`) and runs three sessions: boot only (the disc must not change), then a session of filing commands, then a reboot. After each one it checks the directory order and the free-space map |
| `programs.py` | Runs programs from a floppy (`progs.py`: SWI numbers, X bit, registers, errors and handlers, files, variables, line input, writing to open files, interrupts, vectors, other kernel calls, Escape, clocks and expressions, conversions, dates, `OS_ReadArgs`, heaps, sorting, modules, the screen in all modes, sprites, a program over 32 KB), edits lines, sets the clock, defines aliases, loads, runs and removes a module, types the kernel commands and the filing commands that only read, and checks that the disc is unchanged. Then it looks at the size and colours of the picture in 11 modes (`Screens`). Another session checks what is started after a reset: the desktop, the boot file of the disc or the prompt, with `*Configure`, Shift and `*` of the keypad. Another session on 4 MB runs the calls and commands that write (`*Copy`, `*Wipe`, `*Append`, `*Spool`, `*Exec`, `*Obey`, copying with `OS_FSControl`, an `!App` directory, `Run$Path`, sprite files and more) and checks the disc structure and the bytes of two files. The next session runs the BASIC programs in `basic/` (`BFont` paints with the fonts of `mkfont.py` and compares characters with pictures of them; `BSound` listens to the sound system; two notes that Arculator plays are also recorded and measured; `BScreen` checks teletext and VDU 23, `BCall` machine code, and `BDesk` moves the mouse in the desktop, which `*Desktop -File` starts), and types, changes, saves and runs one. Another runs the C programs and the C module in `clib/`, which use the Shared C Library; `clib/build.sh` compiles them, and the results are in `clib/bin`. Another adds the filing system of a module, `fs/MemFS.c`, checks the calls on it with `fs/FsTest.c` and types the filing commands; `fs/build.sh` compiles them into `fs/bin`. Two more have a printer, which `scripts/arculator-test.sh` adds to Arculator: `fs/PrTest.c` and typed commands print, and the bytes that arrive are compared; in the second the printer runs out of paper and Escape must help. `commands` types the commands of the utility, country, debugger, sprite and DeskFS modules, those that name discs and set directories, and sets and reads the options of `*Configure`. `newmap` copies, wipes, renames and extends files on two hard discs with maps of several zones and damaged places, and `mkadfs.py` checks the discs afterwards. `filecores` has two filing systems that `fs/CoreFS.c` and `fs/MoreFS.c` make with `FileCore_Create` at the same time, with floppy and hard discs in both kinds of format. `fonts` keeps fonts as pixels in files (`BSheet`), and runs the desktop with windows from changed copies of the templates (`BLook`). `hostfs` uses the files in Arculator's directory `hostfs`, with the modules of Arculator's extension ROM: `fs/HfTest.c` checks the calls, commands are typed, a file is dragged from window to window in the desktop, and what has arrived on the host is compared. `serial` has a session with a serial port, which `scripts/arculator-test.sh` also adds, and with something at its other end: `fs/SeTest.c` checks the calls, the handshakes, errors and 400 characters at 19200 baud, typed commands copy to and from `serial:` and print there, and the bytes sent are compared; another session has no port. `redirecting` has a session about `{ > file }` and the like, the devices for the screen and the keyboard, and the function keys: the program `RdTest` calls the SWIs, and commands, programs and Obey files are typed. Another, on an A440/1 with two floppy drives and two hard discs, copies between all four, with more files than fit in an old directory, and compares the files afterwards. The next has its programs on a disc in E format, formats two discs full of something else, one of 640K and one of 800K, copies, deletes, compacts and verifies there, and compares the files. The last formats one in E format and fills it so that a file has to go into two pieces. `lowlevel` runs `fs/DiscTest.c`, which calls the SWIs of ADFS, FileCore and RamFS on three floppy discs and two hard discs, one with a defect list, and types `*Backup`; then the module `fs/CoreFS.c` makes a filing system with `FileCore_Create`. It must pass; CI runs these on machines of their own at the same time: `programs.py reading`; `languages` (the BASIC and C programs); `discs`; `lowlevel`, `modes` and `newmap`; `redirecting`, `commands`, `serial`, `system` and `cards`; and `filecores`, `fonts` and `hostfs`. `system` runs `OsTest`, which makes the calls that no other test does and watches vectors, events and service calls. `cards` has machines with expansion cards, which `scripts/testcard.c` adds to Arculator, with ROMs from `cards.py`: one with a loader and RAM, a simple one, one without a loader and some odd ones. `fs/PoTest.c` makes the calls and waits for interrupts, the commands are typed, and the cards have to be there after soft and hard resets; another session has none. `modes` tries the modes 16 to 28 on a multisync, a high resolution mono and a VGA monitor: drawing, copying and scrolling in each (`modetest`), and the size and colours of the picture |
| `network.py` | The virtual Econet of `econet/`: the card alone, `fs/NetTest.c` with two emulated machines, typed commands and the icon with the mouse, all with `econet/server.py`. It must pass; CI runs it |
| `robust.py` | A 3-minute idle, 30 commands typed ahead, a burst of 60 keys, and Ctrl-Break |
| `report.py` | Turns the JSON results into `report.md` |

## Library

`camp.py` contains the harness:

- `Session(cfg, disc=None, others=())` boots a configuration from `camp.CFG` under Xvfb; `others` are discs for more drives, `(drive, file, cylinders)`, from drive 4 hard discs. `cards` are the files for the ROMs of expansion cards, by slot, or a card's name and settings. `cmos` are changes to the battery-backed memory; without it the ROM starts at the prompt.
- `.type(text)` and `.run(cmd)` type through xdotool, using the key numbers from the ROM's own keymap.
- `.settle()` waits for the screen to stop changing.
- `screen_text(png)` decodes a capture into rows of text by matching 8x8 cells against the console font in the built ROM.

Only text in mode 0, or in what a mono or VGA monitor has instead (23, 25), is decoded.

`mkadfs.py` builds the test disc and reads images back with `list_dir` and `check_disc`. The disc holds:

- `Hello`, a hand-encoded Absolute program that calls OS_Write0, OS_NewLine, OS_WriteC and OS_Exit;
- the files `ReadMe`, `Data` and `Untyped`;
- a `Docs` directory.

## Caveats

- The checks detect the specific broken behaviour that was found. When a command starts giving real RISC OS output, a check may need updating. The evidence column shows what was seen.
- Findings 5, 6, 11 and 24 are marked MANUAL because they concern the SWI table, other disc formats or documentation, which the harness can't judge.
- Screen reading assumes mode 0, 23 or 25 with the ROM's font. Mode tests only record PNGs, so look at them.
- Arculator polls the X keyboard every 10 ms. Keys typed faster than that are lost in the emulator, not in the ROM, so the burst test types at 25 ms per key.
