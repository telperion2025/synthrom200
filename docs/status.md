# Project status (verified 2026-12-30)

This file records what is **actually verified in this repository**.
Arculator is the reference emulator; nothing here is claimed from any other
emulator.

## How to verify

```sh
make check      # generator unit tests + ROM hash + Arculator boot/keyboard test
```

| Check | Result |
| --- | --- |
| `make rom-test` (`asm_test`) | all passed |
| `make verify-rom` | OK |
| `make arculator` (1, 2, 4 MB A3000) | PASS on all three |
| `make programs` (programs from floppies and hard discs, A3000 and A440/1) | PASS |
| `make camp` (boot camp, `camp-out/report.md`) | last full run 2026-12-11, before programs could run: 17/18 machines booted and 26 of 27 failing-behaviour checks failed |

`make arculator` (scripts/arculator-test.sh) builds Arculator at a pinned
commit with a trace hook, boots the ROM headless and checks, per machine:

- the screen is not blank (screenshots in `arculator-out/`);
- the displayed picture matches screen memory line for line (nothing
  overlays the text);
- the marker words of the boot match `scripts/arculator-markers.expected`:
  only that the filing system was chosen. The ROM no longer tests itself at
  the start; `scripts/camp/programs.py` checks the calls instead;
- typing `HEAP` with Shift held + Return leaves `HEAP` in the line buffer
  and raises error 6 (`Unknown command`);
- typing `help` + Return makes `*HELP` say what it can be asked.

## What the ROM does on Arculator

- **Memory:** probes RAM through the physical window with 8 KB pages, then
  selects the MEMC page size from the result (8 KB for 1 MB, 16 KB for
  2 MB, 32 KB for 4 MB and up). Programs get one block from &8000. The kernel's
  module area is at &1800000, the heap for loaded modules at &1840000
  (128 KB, 256 KB with 2 MB, 512 KB with 4 MB, and what `*Configure RMASize`
  adds) and the screen just below &2000000.
- **Memory areas** (`rom/c/areas.c`): the screen has 160 KB, or what
  `*Configure ScreenSize` says, up to 160 KB with 1 MB and 480 KB with more.
  Modes 21, 24 and 28 need more than 160 KB. `OS_ChangeDynamicArea` changes the
  size of the module area, the screen, the sprite area and the RAM disc, and the
  module area
  grows by itself when no program outside the desktop is in the way.
  `*Configure SystemSize` is only kept, and area 0 of `OS_ChangeDynamicArea`
  cannot change: this ROM has no system heap, as its own variables are at fixed
  places and its blocks in the module area. The screen is the first memory of the
  machine, at physical &2000000, as in RISC OS 2: games count on that.
  512 KB machines are not supported (Arculator has no 4 KB CAM decode).
- **Exceptions:** the ARM2 vector table is complete: undefined instruction,
  prefetch abort, data abort and address exception print a RISC OS-style
  message ("Abort on data transfer at &xxxxxxxx"), record error
  &80000000+n and restart the prompt. FIQ moves the bytes of the floppy disc.
- **What it starts** (`rom/c/config.c`): the battery-backed memory of the clock
  chip is read after a reset, and `*Configure` and `OS_Byte` 162 change it. With
  `*Configure Boot`, or with `NoBoot` and Shift held down, `$.!Boot` on the
  configured drive is loaded, run or executed as `*Opt 4` of the disc says.
  Then the configured language starts: 0 is the prompt, 4 the module BASIC, and
  any other number the desktop, which is the default (3). `*` of the keypad held down
  during the reset, or `*Opt 4,3`, gives the prompt. Exit in the task manager's
  menu leads to the prompt too. If the memory is blank it gets the defaults.
- **`*Configure` and `*Status`** know all options of RISC OS 2 but `Baud`,
  `Data` and those of the network, and they have an effect: `Country`, `Mode`, `TV`, `Sync`, `Scroll`, `Caps`, `ShCaps`,
  `Loud`, `SoundDefault`, `MouseStep`, `FileSystem`, `Drive`, `Dir`, `Step`,
  `HardDiscs`, `DumpFormat`, `SpriteSize`, `FontMax` to `FontMax5`, `WimpMode`,
  `WimpFlags` (which drags show the whole window, and the beep) and others. As in
  RISC OS 2 most work from the next reset on.
- **Break:** Break is the same as Escape; with Shift or Ctrl it starts the ROM
  again. `OS_Byte` 247 changes that.
- **Resets** (`rom/reset.h`): Shift-Break and the reset switch give a soft
  reset. Loaded modules, system variables and the RAM disc stay as they are,
  modules hear of it by service calls &40 (filing systems are to add themselves again)
  and &27, and everything else starts again:
  claimed vectors, open files, the screen and the desktop. With Ctrl it is a hard reset, which clears
  the memory; so is one that finds the module area damaged. `OS_Byte` 200 can
  ask for that too, and `OS_Byte` 253 gives the kind.
- **Modes:** the boot runs in SVC mode (it programs
  MEMC/IOC and use the physical RAM window); the supervisor prompt runs in
  USR mode and reaches hardware only through SWIs.
- **SWIs:** the number is read from the SWI instruction, with RISC OS 2
  numbers. Errors come back with V set; a program that did not use the X form
  is stopped and the prompt prints the error. Output calls preserve all
  registers. The filing calls (`OS_File`, `OS_Args`, `OS_BGet`, `OS_BPut`,
  `OS_GBPB`, `OS_Find`), `OS_ReadLine`, `OS_Control`, `OS_ReadVarVal` and
  `OS_SetVarVal` use the RISC OS 2 registers and preserve the rest
  (`rom/oscalls.h`). Some other calls may corrupt r1-r3.
- **Vectors:** a claimed WrchV, ReadCV, CLIV, ByteV, WordV, FileV, ArgsV,
  BGetV, BPutV, GBPBV, FindV, ReadLineV, FSControlV, MouseV, UpCallV,
  ChangeEnvironmentV or SpriteV gets that call before the ROM does, UKSWIV
  gets calls that do not exist, and `OS_CallAVector` works. The claimants of
  IrqV, EventV and TickerV and of devices (`OS_ClaimDeviceVector`) get
  interrupts. ErrorV, InsV, RemV, CnpV, UKVDU23V, UKPLOTV and DrawV are
  called too (`rom/c/hooks.c`), but KeyV is not.
- **Other kernel calls:** the RISC OS 2 calls up to &5D exist.
- **Calls that are left out:** `WaveSynth_Load`, `Shell_Create` and
  `Shell_Destroy` are named in the index of the manuals, but have no public
  description. `Sound_QRemove`,
  `Sound_QSDispatch` and `Sound_QInterface` are for the scheduler itself and
  do nothing.
- **Files:** `OS_File` can load, save, create, delete, change catalogue
  information and make directories, with paths. Files are looked for along
  `File$Path`, a path or a variable given to `OS_File` 12 to 15 or
  `OS_Find`, and `Lib:Name` stands for `Name` along `Lib$Path`
  (`rom/c/path.c`). ADFS files can be opened for
  input, output and update; `OS_BPut`, `OS_GBPB` 1 and 2 and `OS_Args` 1 and
  3 extend a file, moving it when the space after it is used. Up to
  16 files can be open. Discs in ADFS L, D and E format and
  hard discs with either kind of map are understood.
- **Filing system control** (`rom/c/fscontrol.c`): all calls of `OS_FSControl`
  that RISC OS 2 documents, 0 to 33: directories, lists, options, the current
  and the temporary filing system, file types and their names
  (`File$Type_xxx`), attributes, closing and shutting down everything, and
  copying, wiping and counting with all their options. `*Copy`, `*Wipe` and
  `*Count` do not use it for ADFS and the RAM disc, and know fewer options there.
  Shutting down does not park the heads of hard discs, and the currently
  active object is not kept for an application.
- **Filing systems of modules** (`rom/c/fsmodule.c`): a module can add its own
  with `OS_FSControl` 12. It can be selected, or named in front of a file
  (`Name:File`, `Name#Special:File`, `-Name-File`), and then the ROM calls its
  `FSEntry_*` routines for `OS_File`, `OS_Find`, `OS_BGet`, `OS_BPut`,
  `OS_GBPB`, `OS_Args`, `OS_FSControl` and the filing commands, buffers its
  files as the module asks, and runs programs from it. The commands of `*Copy`,
  `*Wipe` and `*Count` go through `OS_FSControl` there. Module commands with
  bit 31 of the information word, such as a `*Free` of its own, work only while
  it is selected. Directories are listed in the order that the module gives.
  The filing system's startup text is not printed after a reset.
  `*Cat` and `*Dir` still ignore a filing system name that nothing knows.
- **System variables:** 32 variables of up to 255 bytes: strings and
  numbers and macros. `<Name>` works in commands. `OS_GSTrans` and
  `OS_EvaluateExpression` and `OS_SubstituteArgs` work. `Sys$Date`,
  `Sys$Time` and `Sys$Year` give the clock, and setting them sets it.
  `OS_GSInit` and `OS_GSRead` work on strings of any length. Variables can be
  code, which is called to read and to set them (`rom/c/more.c`).
- **Starting things** (`rom/start.h`): a program is looked for along
  `Run$Path` (`,%.`, here and in the library, if it is not set). Naming a
  directory such as `!App` runs its `!Run` file. A file of another type is run
  by `Alias$@RunType_xxx`; Obey, Command, Text and BBC font files need no such
  variable. `Lib:Name` is looked for along `Lib$Path`. A command can be followed
  directly by a variable, as in `Run<Obey$Dir>.File`.
  `Alias$Name` makes a command, and `%Name` ignores it. `*Obey` takes `-v`
  and parameters, and sets `Obey$Dir`. Its commands are done before the call
  returns, except when there are so many files inside others that the stack is
  nearly full. Files of type &FFC (Transient) run in the module area.
- **Programs:** `Name`, `*Run Name` and `/Name` load Absolute (&FF8) files and
  files with load/execution addresses from ADFS and run them in USR mode.
  A program can install error, escape and exit handlers with `OS_Control`
  or `OS_ChangeEnvironment`; they are forgotten when it ends. Processor
  exceptions go to the error handler of the program, if it has one. A program
  that has moved itself up in memory can run another one below and go on.
- **Interrupts** (`rom/irq.h`): programs and the prompt run with interrupts
  on; SWIs run with them off, except while `OS_ReadC` waits for a key. The
  100 Hz timer, vertical sync and the keyboard interrupt. The clock ticks and
  Escape works while a program calls no SWI. While a floppy disc is read or
  written, the keyboard is read all the same, and a key that is held down
  repeats (`OS_Byte` 11 and 12). `OS_CallAfter`, `OS_CallEvery`,
  `OS_Claim`, `OS_Release`, `OS_AddToVector`, `OS_GenerateEvent` and
  `OS_SetCallBack` work. The events are 0 to 7, 10, 11 and 12: buffers, characters, vertical sync, interval
  timer, Escape, serial port, mouse buttons, keys and the bar of the sound
  system. Event 6 (Escape) comes in place of the call of the escape handler.
  `OS_Byte` 14 and 13 count how often an event was enabled, and the end of a program changes nothing in that.
- **Modules** (`rom/modules.h`): relocatable modules (type FFA) load from
  disc into the heap. `*RMLoad`, `*RMRun`, `*RMKill`, `*RMReInit`, `*RMClear`,
  `*RMEnsure`, `*Modules` and `*Help <name>` work, and so do `OS_Module` 0-16 and 18-20, extra instances (`Name%Other`), module commands with their parameter
  counts and syntax messages, module SWIs, `OS_SWINumberToString`,
  `OS_SWINumberFromString` and service calls. Typing the name of a module file
  runs it. `*RMTidy` moves the modules together. `*Modules` and
  `*ROMModules` list the parts of this ROM too; `*Unplug` turns one off, also after a
  reset, until `*RMReInit` or `*RMInsert`. `*RMFaster` is accepted but copies
  nothing, because the modules of this ROM work only at their own addresses. A module's own SWI decoding
  code is called as well as its name table. Checked with a module made for the purpose
  (`TestMod` in `progs.py`), not yet with a real one.
- **Other calls** (`rom/calls.h`): `OS_Heap` 0-6, `OS_HeapSort`,
  `OS_ReadArgs`, `OS_PrettyPrint`,
  `OS_ConvertDateAndTime` and the number and file size conversions,
  `OS_BinaryToDecimal`, `OS_CheckModeValid`, which
  knows the kind of monitor and the memory, `OS_ReadModeVariable` for modes 0-28
  (so sprites made for those that cannot be shown have the right size), `OS_ReadPalette`, `OS_Mouse`, `OS_ValidateAddress`, `OS_UpdateMEMC`.
  `OS_InstallKeyHandler` gives the tables of the handler in use, or installs
  another. `OS_BreakPt`, `OS_BreakCtrl`, `OS_UnusedSWI`, `OS_ExitAndDie` and
  all handlers of `OS_ChangeEnvironment` work. Memory areas cannot change their size.
- **Service calls:** the ROM issues those of RISC OS 2 for errors, unknown
  `OS_Byte`, `OS_Word`, `*Help`, `*Configure` and `*Status`, changes of mode, resets, FIQs,
  filing systems, the desktop and the filer. The modules of `econet/` issue
  those for Econet. Nothing issues `Service_Print`, which is for internal use, or `Service_ClaimFIQinBackground`, as nothing here
  works in the background with FIQs.
- **Clock** (`rom/clock.h`): the date and time are read from the PCF8583 once,
  at the first prompt, and counted by the timer from then on. `OS_Word` 1-4,
  14 and 15 work, and `*Set Sys$Year 2026`, `*Set Sys$Date 25 Dec` and
  `*Set Sys$Time 12:34:56` set the clock and its chip. The chip only counts
  the year modulo 4; the year itself is in the CMOS RAM. Where that holds an
  old year, as in a new Arculator set-up, it has to be set once.
- **Discs** (`rom/c/disc.c`): floppy drives 0 to 3 and hard discs 4 and 5, by
  number (`:4.$.File`) or name (`::HardDisc4.$.File`), all in use at once.
  Directories of 47 entries (L) and 77 (D and hard discs) can be read and
  changed. Files and directories can be renamed into another directory. Boot
  only reads the disc in drive 0; it does not write to it.
- **Floppy discs** (`rom/c/floppy.c`): 640K (L, 16 sectors of 256 bytes on a
  track) and 800K (D and E, 5 sectors of 1024). The driver finds out by reading
  which of them a disc is. The sectors of a 640K disc are in the order that
  ADFS uses: all of the first side, then the second. (Until now they were in the
  order of the other formats, so that such discs from a real machine could not
  be read, and 640K discs that this ROM formatted earlier cannot be now.) `*Format <drive> [L|D|E [<name>]] [Y]` writes all
  tracks of a disc anew, reads each again and gives it an empty root directory;
  without a format it is E, without a name the time is its name, and without
  `Y` it asks first. `*Verify` reads all of a disc, floppy or hard, and
  lists the places that are damaged. `*Backup <drive> <drive> [Q]` copies a disc,
  with one drive in turns. None of this has been tried on a real
  machine.
- **E format** (`rom/c/newmap.c`), with the new kind of map, written from the
  RISC OS 3 Programmer's Reference Manual: files can be in several pieces, and
  small ones can share a block. The second copy of the map is used if the first
  is damaged. Not done: formatting a disc that has damaged places, sharing by
  the files that this ROM makes (each takes 2K at least on a floppy). `*Compact`
  puts the files and directories without a gap at the start, in one piece each, as
  far as the zones and damaged places allow. Tried with images of five
  real floppies of 1990 to 1994 (they are not in this repository): the ROM
  copied all 108 files right, and wrote to copies of the discs. They showed
  that the check byte of a directory leaves out the byte before the tail,
  which the book does not say; until then a real machine would have called
  directories of D, E and hard discs from this ROM broken.
- **Hard discs with the new kind of map** (`rom/c/newmap.c`): the map has a zone
  for each part of the disc; only the zones that change are written. The
  damaged sectors that it lists are left alone, and `*Defect` adds to them.
  Up to 128 files over 1 MB can be in use on each disc between two starts of
  the machine or `*Dismount`s. Tried only with images that
  `scripts/camp/mkadfs.py` makes and checks, not with a disc from a real machine.
- **Large files**: `OS_GBPB` moves whole sectors straight between memory and the
  disc, and `*Copy` gives a new file all its space at once.
- **Printing** (`rom/c/printer.c`): `OS_PrintChar`, VDU 1, 2 and 3 (Ctrl-B and
  Ctrl-C at the prompt), `OS_Byte` 3, 5, 6, 182, 236, 245 and 246 and VDUXV. The
  characters go through a buffer of 1023 (buffer 3 of `OS_Byte` 15, 21, 128,
  138, 145 and 152, event 0 when it is empty) to the parallel port, which
  works from interrupts. `*FX 5` and `*Configure Print` choose the printer: 0
  is none, 1 the parallel port, and 3 to 255 the file or device that
  `PrinterType$n` names, and 2 the serial port. A file system
  `printer:` takes files, with `printer#parallel:` and other names for one
  printer. A printer that does not answer holds up a program when the buffer
  is full; Escape stops that. After an error `VDU 2` is off. The port has been
  tried only on Arculator with a printer added for the tests, not on a real
  machine. There are no printer drivers, so nothing prints graphics.
- **Serial port** (`rom/c/serial.c`): the 6551, at 75 to 19200 baud in all
  formats, with `OS_SerialOp` 0 to 6, `OS_Byte` 2, 3, 5, 7, 8, 156, 181, 192,
  203 and 204, buffers 1 and 2 of the calls for buffers, event 7 for errors,
  `*Configure Baud` and `Data` and the file system `serial:`. The handshake is
  RTS and CTS, or XON and XOFF. A character with an error raises the event and
  is not kept. When the rates for receiving and sending differ, the first
  comes from a timer, and above 4800 baud it is up to 9% off. A machine
  without the chip gives an error. Tried only on Arculator with a serial port
  added for the tests (`scripts/serial6551.c`), not on a real machine.
- **RAM disc** (`rom/c/ramdisc.c`): `RAM::RamDisc0.$`, or `RAM:` for its current
  directory. `*Configure RamFsSize <size>K` gives its size from the next hard
  reset on; without K the number is that of memory pages. At first there is
  none. `OS_ChangeDynamicArea`, area 5, changes the size at once and never takes
  away a file; not while a program outside the desktop runs. It keeps its files
  over a soft reset, but not over a hard one. `*RAM` and `*ADFS` select the
  filing system of names that give none.
- **Hard discs** (`rom/c/hard.c`): those on the ST506 controller of the A400
  machines, an HD63463, written from its data sheet. The number of heads,
  sectors and cylinders comes from the disc record in the boot block. A read
  or write that fails is tried again. The defect list in the boot block is
  used: damaged sectors are passed over. So are its values for the controller.
  Limits: 256-byte sectors; 8 heads and 1024 cylinders, which are limits of
  the controller, too. A disc must be formatted already, as `*Format` is for
  floppies (`scripts/camp/mkadfs.py` makes images), but a program can format
  tracks with `ADFS_DiscOp`. It has not been tried on a real machine.
- **Low-level disc calls** (`rom/c/discop.c`): the SWIs of ADFS (&40240: `DiscOp`,
  `HDC`, `Drives`, `FreeSpace`, `Retries`, `DescribeDisc`), FileCore (&40540) and RamFS
  (&40780). `DiscOp` verifies, reads and writes sectors and tracks, seeks and formats,
  with a disc record, a scatter list or neither; after an error r2 to r4 tell
  how far it came, and the error gives the address on the disc.
  `FloppyStructure` makes the map and the root directory. The operation
  that reads the numbers of the sectors of a hard disc's track has not been
  tried, as Arculator does not know it.
- **Filing systems made with FileCore** (`rom/c/created.c`): `FileCore_Create` makes
  one for the discs of a module, as that of an expansion card, which has only to
  read and write sectors. It ends when the module kills the instance
  `FileCore%<name>`. Up to 8 can be there at once, each with floppy drives 0 to 3 and
  hard discs 4 to 7, in all formats. Limits: discs of up to 512 MB; in E format
  files that start after the first 64 MB are not found; nothing is transferred in
  the background. There is no icon for it, but the
  RISC OS 2 filing systems bring their own. Tried only with a module of the
  tests, as Arculator's cards need ROMs that are not part of this project.
- **Sectors kept in memory** (`rom/c/cache.c`): those of open files, as many
  kilobytes as `*Configure ADFSbuffers` says, and of directories, as `ADFSDirCache`
  says. 0 buffers is none; 1 buffer and 0K for directories, the defaults, stand for 4K each on a
  machine with 1 MB and 16K each on others. A part of a file that is read brings the
  rest of its kilobyte; whole sectors, as for `*Load`, go straight to memory. What is written goes to the disc at once. As nothing tells
  when a floppy disc is changed, its sectors count only for a second after the
  drive was used.
- **Discs by name**: if a disc with that name has been used but is not in a
  drive, programs get `OS_UpCall` 1 or 2 and may ask for it. If they do not, the
  desktop does: "Please insert disc". On the command line it is an error.
- **Sound** (`rom/c/sound.c`, `rom/c/voices.c`): the modules `SoundDMA`,
  `SoundChannels` and `SoundScheduler` with their SWIs (&40140, &40180 and
  &401C0) and commands (`*Audio`, `*Speaker`, `*Stereo`, `*Volume`, `*Voices`,
  `*ChannelVoice`, `*Sound`, `*Tuning`, `*QSound`, `*Tempo`), up to 8 channels,
  32 voices and 64 events in the queue. VDU 7 rings the bell, and `OS_Word` 7
  works. Written from the Programmer's Reference Manual and the data sheets of
  the VIDC and the MEMC. The nine voices have the names that the manual gives,
  but their sounds are this project's own. Programs can add voices and
  handlers. Its buffers are at &1F06000 and &1F07000, where programs that draw the
  volume look for them; this takes 16K of memory on a machine with 2 MB and 32K
  with 4 MB. It goes on while discs are used. Differences: envelopes are not
  emulated (as in RISC OS 2); no service call 54; `Sound_QRemove`,
  `Sound_QSDispatch` and `Sound_QInterface` do nothing.
- **Kernel init:** FileSwitch control block, SWI table, heap at &1840000,
  RAM module area at &1800000 with the built-in modules' list head at 0x564; module
  init routines run (silently) before ADFS is registered.
- **Display** (`rom/vdu.h`): the modes of RISC OS 2, 0-21 and 23-28, with their
  real sizes and colours. As there, `*Configure MonitorType` says which of them
  can be used: 0, the default, a 50 Hz monitor, has 0-17 and 24; 1, multisync,
  all but 23; 2, high resolution mono, only 23; 3, VGA, 25-28. Another mode is
  replaced by one that the monitor has, with as many colours. It works from the
  next change of mode on. Modes 21, 24 and 28 need more than 1 MB of memory; without
  it `VDU 22` does nothing. The pulses and porches are those that Acorn published,
  except that modes 25-28 use the 24 MHz clock of the older machines. They
  were seen in Arculator only, not on a real monitor. There are
  the VDU codes 0-31 and 127, text and graphics windows, 256 colours with
  tints, palettes and screen banks. `PLOT` draws lines, points, rectangles,
  triangles, parallelograms, circles and their arcs, segments and sectors, and
  ellipses, fills areas and copies rectangles; `OS_Plot`, `OS_ReadPoint` and
  `OS_ReadVduVariables` work. The text cursor
  flashes and can be changed (`VDU 23,0` and `23,1`). `GCOL 16` to
  `95` draw with patterns of colours (`VDU 23,2-5`, `23,11-15`, `23,17,4`
  and `6`, `OS_SetECFOrigin`); the patterns that are there at the start are
  this project's own. Mode 7 is
  teletext (`rom/c/teletext.c`): colours, backgrounds, double height, flashing,
  hidden text and block graphics, with characters of this project's own.
  `VDU 23,7`, `23,8` and `23,16` scroll, clear parts and set the direction of the
  cursor, `23,17,7` the size of text at the graphics cursor, and `23,25` and
  `23,26` use fonts (`rom/c/vducodes.c`). `BScreen` in `scripts/camp/basic` tests
  some of them. Font: printable ASCII and characters 128-255
  (`rom/latin1.h`), original glyphs, RISC OS bit order (bit 7 leftmost). From
  160 on they are Latin1. RISC OS 2 leaves 128-159 undefined; here they are
  what later versions made them, such as curly quotes, dashes and the euro.
- **Sprites** (`rom/sprites.h`): `OS_SpriteOp` makes, reads, copies, turns
  and plots sprites with masks, scaled or not and also from another number of
  colours, draws into sprites, and loads and saves sprite files and the
  screen (`*ScreenLoad`, `*ScreenSave`). The system sprite area (`*Configure SpriteSize`) has the
  commands `*SChoose`, `*SCopy`, `*SDelete`, `*SFlipX`, `*SFlipY`, `*SGet`, `*SInfo`,
  `*SList`, `*SLoad`, `*SMerge`, `*SNew`, `*SRename` and `*SSave`
  (`rom/c/sprite.c`), and `VDU 23,27` and `PLOT` 232-239 use it. Reasons 31, 32,
  35, 36, 45, 46, 51 and 54 are in `rom/c/sprops.c`. Not said in the public
  descriptions, so a guess: a new row or column of a sprite with a mask is
  transparent, and only sprites of the same height, or width, can be joined.
- **OS_Byte** (`rom/bytes.h`): among others the variables 166-255, waiting for
  a vertical sync (19), flashing colours (9, 10, 193-195), paged mode (217), screen banks (112, 113), keys that are held down (121,
  122, 129), the character at the cursor (135), the keyboard buffer (138, 145,
  152) and CMOS RAM (161, 162).
- **Cursor and function keys** (`rom/c/keys.c`): `*FX 4` chooses what the
  cursor keys and Copy do: cursor copying, characters, or the text of
  `*Key` 11 to 15. The function keys, alone or with Shift, Ctrl or both, do what
  `OS_Byte` 221 to 228 say.
- **Mouse and pointer** (`rom/c/kernel.c`): movements and buttons, `OS_Mouse`
  with its buffer, `OS_Word` 21, `OS_Byte` 106, pointers of 32 by 32 pixels
  in three colours, event 10.
- **Keyboard:** full Archimedes keyboard protocol over the KART (HRST/RAK1/
  RAK2 handshake, two-byte key data acknowledged with BACK/SACK). Key codes
  are the documented low-level key numbers. Shift and Escape are verified
  at the prompt; Ctrl is tested by the Ctrl-U check. Print and F1-F12 type
  the text set with `*Key`. Alt types characters above 127: an accent for
  the next letter (Alt with `[ ] ; ' , . /`), symbols (such as Alt-Shift-C for
  the copyright sign) or the number of a character on the keypad (Alt-163 for
  the pound sign). The table is in `rom/latin1.h`; it follows the description
  of a later RISC OS, and has not been compared with a real RISC OS 2. The pound key of
  Acorn's keyboards works too, but Arculator has no key for it. Caps Lock is handled by `key_feed` but not part of
  the CI tests.
- **Command line:** `*` prompt with echo; blank lines and leading spaces are
  ignored; module commands match case-insensitively and by abbreviation;
  errors raised by a command are printed.
- **Line editing:** up to 255 characters, over as many rows as needed.
  Backspace and Delete, Ctrl-U to clear the line, Escape to drop it. As in
  RISC OS 2, the cursor keys do not move in the line: they move a second
  cursor, from which the Copy key (End on a PC keyboard in Arculator) copies.
- **Redirection** (`rom/c/redirect.c`): `{ > file }`, `{ >> file }` and
  `{ < file }` in any command, with one space between the parts, also for
  programs, Obey files and aliases. Error messages go to the screen. What
  goes to a file on a disc is written 1K at a time and when the command ends.
  The devices `null:`, `vdu:`, `rawvdu:`, `kbd:` and `rawkbd:` can be used as
  files. The manual does not say how lines from `kbd:` end; here it is with
  LF, and Ctrl-D is the end of the file.
- **Aliases** may be several lines; all of them are done.
- **Filing commands** (`rom/commands.h`, for ADFS discs): `*Access`,
  `*Append`, `*Build`, `*Cat`, `*CDir`, `*Close`, `*Compact`, `*Copy`,
  `*Count`, `*Create`, `*Delete`, `*Dir`, `*Dismount`, `*Drive`, `*Dump`, `*EnumDir`, `*Ex`,
  `*FileInfo`, `*Format`, `*Free`, `*Info`, `*Lib`, `*List`, `*Load`, `*Map`, `*Mount`, `*Print`,
  `*Remove`, `*Rename`, `*Save`, `*SetType`, `*Shut`, `*ShutDown`, `*Stamp`, `*Type`,
  `*Up`, `*Verify`, `*Wipe`, `*Back`, `*URD`, `*NoURD`, `*NoLib`, `*NoDir`, `*LCat`, `*LEx`,
  `*Title`, `*NameDisc`, `*Backup`, `*Bye`, `*CheckMap`, `*Defect` (discs in E format; a file
  that is there has to be deleted first), and `*Exec`, `*Obey`, `*Spool`, `*SpoolOn`. They take paths, abbreviations with `.` and, where RISC OS
  2 does, wildcards in the last name; mistakes print the syntax. New files
  get the time of the clock.
- **Commands for another filing system or module**: `*adfs:Cat`, `*-ram-Cat` and
  `*SpriteUtils:SList`. For a module it is not checked that the command is its own.
- **Kernel commands** (`rom/oscommands.h`): `*Echo`, `*Error`, `*Eval`,
  `*Configure`, `*Status`, `*FX`, `*Ignore`, `*If ... Then ... Else`, `*Key`, `*Opt` 1 and 4, `*Set`,
  `*SetEval`, `*SetMacro`, `*Show`, `*Time`, `*Unset`.
  Lines that start with `|` are comments.
- **Utility commands** (`rom/c/utility.c`): `*Help` for commands, modules and
  lists (`*Help Modules`, `Commands`, `FileCommands`, `Syntax`), without a pause at
  the end of a page; `*Go`, `*GOS`, `*Quit`, `*ShellCLI`, `*Shadow`, `*TV`,
  and `*Mounts`, `*Resources`, `*Run`.
- **Countries** (`rom/c/country.c`): `*Country`, `*Countries`, `*Alphabet`,
  `*Alphabets` and `*Keyboard`, and `OS_Byte` 70 and 71. The characters
  of Latin1 to Latin4, Greek and BFont are this project's own. Every
  country has the keys of the UK keyboard.
- **Debugger** (`rom/c/debug.c`, `disasm.c`): `*Memory`, `*MemoryA`, `*MemoryI`,
  `*BreakSet`, `*BreakClr`, `*BreakList`, `*Continue`, `*ShowRegs`, `*InitStore`,
  `*Debug`, and the SWI `Debugger_Disassemble`.
- **Expansion cards** (`rom/c/podule.c`): `*Podules`, `*PoduleLoad`,
  `*PoduleSave`; see below.
- **DeskFS** (`rom/c/deskfs.c`): `*DeskFS` and the files
  `DeskFS:Templates.Filer`, `Palette`, `Switcher` and `Wimp`, to be copied and
  changed. `Wimp$Path` is `DeskFS:` after a reset. Their windows are those of this
  ROM, not Acorn's. When `Wimp$Path` is something else, the desktop reads its
  windows from there as it starts: the size, flags, colours, title and icons of a
  changed copy count, but not a different number of icons.

## Expansion cards

The module `Podule` (`rom/c/podule.c`, SWIs &40280 to &40289) knows the cards in
the four slots:

- **What is there:** simple and extended identities, the list of chunks in the
  card and, once its loader has been read, the one in its code space. All chunks are
  looked at after each reset, which reads the loaders.
- **Modules on cards** start after a hard reset, after those of the ROM, and get the
  address of the card in r11, also from `*RMReInit` and `*RMTidy`. `*ROMModules`
  lists them, `*Unplug` keeps the first 8 of a card from starting, and `OS_Module` 17,
  19 and 20 know them.
- **The Econet card** of `econet/` has no code; the network modules, packed in the ROM, are
  treated as if they were on it.
- **Interrupts:** `OS_ClaimDeviceVector` 8 and 13 take up to 12 routines, each with the
  place and the bits that show its interrupt, and the latest one that fits is called.
  If none fits and nobody has IrqV, the interrupt is masked.
- **Before a reset without the switch** the loaders are told to reset, because the
  cards do not hear of it and their identities have to be readable.

A guess, or not done: the offset of `Podule_RawRead` and `RawWrite` counts the bytes
of the card, one in each word, up to &FFF, as the manual of RISC OS 3 has it; that of
RISC OS 2 says &3FFF, and larger ones give an error here. Only the 8 bit wide mode is
there, as in RISC OS 2. What `*Podules` prints for a card with an extended identity
and no description is this project's own. No real card, and no ROM of one, has been
tried: the tests use the cards of `scripts/testcard.c` and `scripts/camp/cards.py`.

## Files of the host: HostFS

Arculator comes with an extension ROM (`roms/arcrom_ext`, "support ROM" in its
configuration) that holds the modules RPCEmuHostFS and RPCEmuHostFSFiler, made for RISC OS
3. RISC OS 2 cannot use them. This ROM can, so the directory `hostfs` beside the
Arculator program is the disc `HostFS::HostFS.$`:

- **Extension ROM** (`rom/c/podule.c`): looked for at &3FC0000 after a hard reset, by its
  last bytes. Its modules start after those of the cards; `*ROMModules` lists them and
  `*Unplug` knows them. For `OS_Module` it is number -2, as in RISC OS 3.
- **Whole path names** (`rom/c/whole.c`): a filing system with bit 23 in its information
  word gets a full name each time, and FileSwitch keeps its directories (`$`, `@`, `%`, `&`,
  `^`), looks for wildcards and prints `*Cat`, `*Ex` and `*Info`.
- **The module Free** has the SWIs `Free_Register` and `Free_DeRegister`, without which
  HostFS does not start, but they do nothing. `*ShowFree -fs <fs> <disc>` asks the
  filing system itself.
- **Desktop:** `Wimp_CreateIcon` takes the window numbers -5 to -8 of RISC OS 3 for icons at the
  left and right, without their order of priority. The filer shows names of up to 43
  characters, and as many files as fit in the memory.

Limits: HostFS itself ignores `*Access`. Commands take path names of up to 127
characters. In the filer longer names than 43 characters are cut, and very long ones are
left out. Files get the year of the emulated clock, which Arculator leaves in the past until
`*Set Sys$Year` is used.

`HfTest` in `scripts/camp/fs` and the `hostfs` sessions of `programs.py` test this.

## Real software tried

By hand in Arculator, on an A3000 with 4 MB, with discs that are free to
download and are not in this repository:

- **Poizone**, a game: plays a level.
- **MegaDemo** (Arc Angels): the menu works with the mouse, and the parts tried
  start.
- **The Rolling Ball Demonstration** (J. P. Doherty): runs, on a machine with 4 MB.
- **Rotating3D** and other demos by Paolo Baerlocher: they need a RAM disc of 72 KB.
- **WaterDEMO**: it takes 480 KB of screen memory by itself, so it needs 2 MB.
- **About 110 demos of 1989 to 1992**, free ones from the archives of the time,
  started from the desktop. Nearly all run, among them 1stChapter, 2DWaves,
  3DLife, Agony, Animal Animator (Gallop), BouncyNut, Demolition, Froggy,
  JollyDemo, Mania, Nirvana, Pirates, Rotate, SoundDemo, TransMortal and Wurld.
  Music players work, also those with a sound handler of their own. What does not
  run:
  - **Tut-Anch** writes 32 bytes past the end of its own table.
  - **PV_Demo**, **Spin** and **Crimbo90** need `!System`, which is not free.
  - **SinDemo** and **MEGAdemo** need 320 KB of screen memory, so set that first
    with `*Configure ScreenSize`.
- **FastWipe** (*Acorn User*, February 1994) wipes a floppy disc correctly.
  **FastForm** needs the module ABCLibrary, which is not free.
- **The Acorn User disc of February 1994:** its menu and windows, the read-only
  ArcFS 0.63 (archives open as directories in the desktop), `!Stroke`,
  `!FEMS`, the C interpreter and the texts. `!Larger` needs RISC OS 3.10. ArcFS
  itself refuses `*Cat` on RISC OS 2.

By hand, in a separate ARM2 emulator, with copies that are not in this
repository:

- **ArcEm 1.50** (GPL, sourceforge.net/projects/arcem): the modules
  ArcemModes, ArcEmSupport, ArcEmScrollWheel, HostFSFiler and ArcEmKey load,
  answer `*Help` and can be killed. HostFS finds no emulator and refuses to
  start, as it should. ArcemModes needs a service call for new screen modes
  that the ROM does not make.
- **CRC RevEng 3.0.6** (GPL, sourceforge.net/projects/reveng), the statically
  linked C program for "ARM Tube OS": help, list of models, checksums of text
  and of a file, and a search all work. Its C library was made for processors
  with `MRS`, which the ARM2 of an A3000 does not have, so the emulator had to
  provide that; on an ARM2 it stops with "No store left".
- **Director 0.32** (GPL): the modules Director, SWIModule and CommandBASIC
  load, and those star commands of the first two that need no desktop or
  BASIC work. Director checks itself with `OS_CRC` before it starts. Removing
  CommandBASIC stops the prompt: it writes past the end of the memory that it
  claimed, over the list of blocks of the module area.
- **Sockets** from Director 0.32, made with Acorn's C compiler for the Shared
  C Library: it connects, asks the network module, which is missing, and ends
  normally. Other C programs tried are compressed in a way that needs
  RISC OS 3.10.

## The Shared C Library

The module `SharedCLibrary` is in the ROM, for programs and modules written in
C or with the C library stubs (`rom/c/clib*`, written from the published
descriptions of the calls, the stubs and the C standard):

- **Connecting:** SWIs &80680 to &80682, with all 48 entries of the language
  kernel and all 183 of the C library. Functions of later libraries give an
  error. The version number returned is 6, because newer programs compare it.
- **Language kernel:** stack extension, division, errors, Escape, calls to
  the system, running other programs, starting and entering modules.
- **C library:** the whole of ANSI C: files, formatted text, memory, sorting,
  signals, time and mathematics; `< > >> 2>` on the command line. The only
  locale is "C".
- **Floating point:** the module `FPEmulator` works out the instructions of
  the FPA for the ARM2, also with packed decimal numbers. Results in extended
  precision may differ in the last bit.

Not checked against an original library. Tested with the programs in
`scripts/camp/clib/`: 270 checks, and a module.

## BASIC

`*BASIC [-chain|-load|-quit] [<file name>]` starts a BBC BASIC V interpreter,
written in C from the published descriptions of the language (`rom/c/`). It is
a module in the ROM: `*Modules` lists it and `*RMClear` leaves it alone. Files
of type &FFB run with `BASIC -quit`; text files can be loaded too, with line
numbers added where there are none.

There is everything that the BASIC V of RISC OS 2 has, as far as it is
described: 5-byte reals, block `IF`, `WHILE`, `CASE`, procedures and functions
with `LOCAL` and `RETURN` parameters, local arrays, whole-array arithmetic,
local error handlers, `SYS`, `LIBRARY`, graphics statements and the assembler
for the ARM2 and `SWP`. Known differences:

- `CRUNCH` takes the bits of the manual: spaces before (0) and in (1) statements, REMs but
  for the first line (2), empty statements (3) and lines (4), but not lines that the
  program goes to. Names are not made shorter.
- `EDIT`, `TWIN` and `TWINO` give the program to an editor as text in memory, as
  they should, but there is no editor in the ROM. The text is given as
  `@start,end`, the form in which the manual lets an editor start BASIC; how an
  editor is to be started has no public description.
- `CALL` gives machine code its parameters and BASIC's own routines (`BCall`
  tests it). An element of an array of strings takes 8 bytes, not 5.
- It is about three times slower than real BASIC V would be; reals are the
  slowest. (An estimate: no original was measured.)

Tested with the programs in `scripts/camp/basic/` and with 34 of the programs
that come with Director 0.32 (see below): each one works up to its first call
of a SWI or command that RISC OS 2 does not have, or that needs the desktop.

The C code is compiled for the ARM2 with GCC 6.3.1 by `rom/c/build.sh`. Its
output, `rom/c/image.inc`, is in the repository, so that the ROM can be built
without an ARM compiler; CI compiles it again and compares.

## The desktop

`*Desktop [<command> | -File <filename>]` starts it, in mode 12, and in it a
command or each line of a file (type &FEA); Exit in the menu of the icon at
the right of the icon bar ends it. It is written in C from the published
descriptions of RISC OS 2 (`rom/c/`), its look and its icons are this
project's own.

- **Window manager** (`wimp.c`, `wimpwin.c`, `wimpdraw.c`, `wimpin.c`): tasks
  that take turns in `Wimp_Poll`, each with its own memory at &8000; windows
  with title, scroll bars and tools; icons with text and sprites, all button
  types, icons to type into with the caret; menus with submenus, windows as
  submenus and items to type into; drag boxes; messages; templates; error
  boxes; a window for the text of programs that do not know the desktop.
  Commands `*WimpSlot`, `*WimpTask`, `*WimpPalette`, `*IconSprites`, `*Pointer`.
- **Task manager** (`manager.c`): tasks with their memory, starting and ending
  them, changing the mode, a command line with F12, and Exit with Shift-Ctrl-F12.
  Its window also shows the tasks in modules and what the memory is used for. Red
  bars can be set with a click or dragged: the next task, the free memory, the
  screen, the module area, the font cache, the system sprites and the RAM disc.
  The font cache and the system sprites are in the module area here, so they
  are part of its size.
- **Palette utility** (`palette.c`): a window with the 16 colours, the border and
  the pointer, and sliders for red, green and blue; its menu changes the mode,
  inverts the greys, saves the colours as a file (&FED) and gets the usual ones
  back. A file of colours can be dragged to its icon.
- **Filer** (`filer.c`): an icon for each floppy drive (`*Configure Floppies` says how
  many), each hard disc and the RAM disc, with a menu that also formats and
  verifies discs; windows with the files of directories as icons or with full
  information, sorted by name, type, size or date; opening and running by a double click; copying by dragging (with Shift: moving); menus
  to copy, rename, delete, set the access and types, stamp, count and make
  directories, and to show the `!Help` of an application. With the options Confirm and
  Verbose, copying, moving and deleting ask and tell in a window. Without
  Confirm nothing is asked before files are deleted, as in RISC OS 2; if a file
  to be copied is there already, it asks. It passes
  files to applications and takes files saved by them. Commands
  `*Filer_OpenDir`, `*Filer_CloseDir`, `*Filer_Run`, `*Filer_Boot`.

`BWimp` and `BDesk` in `scripts/camp/basic` test the desktop; `BDesk` moves the mouse.

The network's icon comes with the card of `econet/`. Sprites for the tools of windows (`*ToolSprites`) are new in RISC
OS 3; the manual says that RISC OS 2 draws them itself.

## Fonts

The module `FontManager` (`rom/c/font.c`, `fontdraw.c`, SWIs &40080 to &4009D,
`*FontCat`, `*FontList`) is written from the published descriptions of the
calls and of the files. There are no fonts in the ROM, as in RISC OS 2:
`Font$Path`, or else `Font$Prefix`, says where they are.

- **Files:** `IntMetrics` with `Outlines` (versions 4 to 8, with composite
  characters), or with the older `x90y45`, whose nearest size is made larger or
  smaller. Where a font has both, the outlines are used.
- **Drawing:** outlines at any size, in 16 levels, on screens and sprites of
  every depth. Text is painted with control codes for moves, colours, fonts
  and underlining, justified, and with its background cleared.
- **Characters as pixels:** the files `f9999x9999` and `b9999x9999` are used for their
  size, and `Font_MakeBitmap` makes them, also with characters at quarters of
  a pixel. `Font_SetFontMax` and `*Configure FontMax` to `FontMax5` say up to which height
  characters are kept, have levels, come from larger pixels, and stand at quarters of a
  pixel. 0 for `FontMax2` or `FontMax3` in the configuration means no limit here, so that
  text is smooth without any settings.
- **Font cache:** characters and parts of files, the ones used longest ago
  leave first. `*Configure FontSize` sets its size, 32K at least. Characters
  that take more than 8K are not kept.
- **In the desktop:** text of icons and titles in a font, also when it is
  typed into, colours from the validation string (`F`), `Wimp_SetFontColours`,
  and fonts in template files. Fonts found without a resolution follow the
  screen mode.

Not done, or a guess: the hints of outlines (the scaffold) and paths that are
only stroked are not used; there are no `VDU 23,25`, `VDU 23,26` and `VDU 25,208`, which the
manual of RISC OS 2 says must not be used any more; the numbers of
the errors are not known to be those of RISC OS 2. The break of lines in icons counts letters. It has not been tried
with Acorn's fonts, which are not free: the fonts on the test disc are drawn by
`scripts/camp/mkfont.py`.

## Colours, drawing and the hourglass

Three modules that many desktop programs use, written from the published
descriptions of their calls:

- **ColourTrans** (`rom/c/colour.c`, SWIs &40740 to &40750): the colour of a
  screen mode that is nearest to one wanted, or furthest from it, as a number
  or for `GCOL`; tables to change the pixels of one mode, or of a sprite, into
  those of another; the colours for smooth text. Distances are weighed as in
  RISC OS 2: 2 for red, 3 for green, 1 for blue.
- **Draw** (`rom/c/draw.c`, SWIs &40700 to &4070A): paths of lines and curves,
  filled by any of the four rules, with or without their boundary; lines of
  any width with mitred, round and bevelled joins, butt, round, square and
  triangular ends, and dashes; matrices; and paths as output, counted, or as
  the box around them.
- **Hourglass** (`rom/c/hourglass.c`, SWIs &406C0 to &406C5): the pointer that
  turns while a program is busy, with its percentage and two lights. Its look is
  this project's own.

Not done, or a guess: the calls of `Draw` for floating point give an error, as
those of RISC OS 2 do; the vector `DrawV` is not used; the numbers of the errors
of `Draw`, and which colours are chosen for text when several would do, are
not known to be those of RISC OS 2. `POINT` and `TINT` in BASIC added the
graphics origin twice until `BDraw` found it.

The code of these three is in the space before the older code of the ROM, at
&3800100, because the other C code did not leave room for them. More of the C
code is at the end of the ROM, from &387BE00 on, and in gaps between older
tables (`rom/c/link.ld`). It is compiled to be small (`rom/c/build.sh`), but not
BASIC and floating point, which have to be fast; what is seldom used in those
is marked `COLD` and made small too. Give an error a text with `ERR` of `sys.h`,
which takes only as much room as the text.

## What is packed in the ROM

The C library with the floating point emulator (49K) and the network modules (67K, with
their empty workspace) are packed into 45K. `rom/c/pack.c` packs them when the C code is
compiled, `rom/c/librarymod.S` unpacks them into the module area, and the address they get
does not matter:

- **The C library and the floating point emulator** are unpacked together when the first
  program calls the library or has a floating point instruction, which takes about 0.7 seconds on
  an 8 MHz ARM2. They stay until a hard reset and use 49K of the module area; if that is not
  there, the program gets "No room in module area". BASIC does not need them.
- **The network modules** are unpacked at a hard reset if there is an Econet card.

What else could be packed is code that is seldom used and has few ways in: a new piece is a
section like `.library` in `rom/c/link.ld`, and a line in `rom/c/build.sh`, which tells how
much room is left.

## Fixed in the Arculator bring-up (December 2026)

These were all invisible to the previous test set-up, which assumed
behaviour no real Archimedes has:

- user-mode code wrote supervisor-only memory and I/O (every write aborted);
- a misaddressed store wiped the undefined-instruction and SWI vectors, so
  SWIs only worked because a copy of the SWI branch sat at the
  prefetch-abort vector;
- 18 ARM2-illegal `MUL Rd,Rd,Rs` instructions (now rejected by the
  generator);
- MEMC Vinit was never set (the display showed low RAM);
- the VIDC hardware cursor spanned the whole display with black colours,
  knocking pixels out of the text; it is now zero height (off);
- glyphs were drawn mirrored; most of the font was missing;
- fixed 32 KB MEMC pages scrambled RAM on 1 MB and 2 MB machines;
- the keyboard was never initialised; half the keys could not be stored in
  the key table; only the first key of each line reached the prompt;
- the kernel initialisation block sat after the prompt loop and never ran;
  module headers put the init entry where the loader did not look; the
  module list head was never published;
- the prompt passed CR-terminated lines that no command could match and
  never printed errors;
- the disc driver gave the controller the next command while it was still
  checking the last sector, so a seek could be lost: "Disc read error" now and
  then in long files. It waits now, checks the status of each sector and
  tries five times.

## Known gaps

- Most of RISC OS 2.00 is missing or stubbed: see the backlog.
- Interrupts are off during a SWI, so routines called by the timer run at
  the end of a long call. No tick of the clock is lost.
- There is only one layout of the keyboard.
- The network needs the virtual Econet card for Arculator, `econet/`. The ROM has the modules Econet, NetFS, NetPrint, NetStatus and NetFiler with their SWIs, commands, events and service calls, and starts them if the card is there. `scripts/camp/network.py` tests them with two emulated machines and a server. Without the card the commands of the network are missing.
- 512 KB machines are not supported.
- The floppy driver now moves the heads as a real WD1772 needs it (it once
  relied on emulators), but discs have not been tried on a real Archimedes.
