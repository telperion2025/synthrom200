# synthrom200 gap backlog

> Target: `roms/synthrom200`, the **26-bit ARM2 / A3000** image. It must
> stay 26-bit and be packageable with Archimedes-class emulators. Do not add
> 32-bit-only components. Arculator is the reference emulator. Related
> documents: [status.md](status.md),
> [reconstruction-rules.md](reconstruction-rules.md).

## Purpose

Track the work between the current image (bootable console + filing subset)
and a finalised ROM200 substitute. “Finalised” is deliberately staged:

- **RCF — ROM200 Core Final.** Boots on an A3000 (Arculator) to a working
  command prompt with a real VDU, keyboard, writable ADFS floppy, CLI,
  system variables and time. No desktop required.
- **RDF — ROM200 Desktop Final.** RCF plus enough Wimp/Font/Sprite/BASIC/
  Filer to start and use the desktop.

RCF is the near-term target. RDF is a separate, much larger programme and is
tracked here but must not block RCF.

## Status and priority

| Status | Meaning |
| --- | --- |
| **Done** | Implemented and asserted by `make test` (and visually where applicable). |
| **Partial** | Implemented for a subset; acceptance criteria not all met. |
| **Open** | Not implemented. |
| **Blocked** | Waiting on a dependency or decision. |
| **Deferred** | Out of scope for RCF/RDF; kept for completeness. |

Priority: **P0** required for RCF, **P1** required for RDF or strongly
expected, **P2** stretch/deferred. Size: S (<1 day), M (a few days),
L (1–2 weeks), XL (multi-week).

Rule: an item is **Done** only when it has a deterministic automated check
and, where the effect is visible, a fresh Arculator capture. Do not mark an
item Done because a fixed boot fixture still passes.

## Snapshot (2026-12-01)

| Status | Count |
| --- | --- |
| Done | 8 |
| Partial | 21 |
| Open | 38 |
| Blocked | 0 |
| Deferred | 3 |
| **Total** | **70** |

The Done items are deterministic ROM regeneration, the OS_GBPB register
convention, catalogue-with-info and `OS_ReadVduVariables`; the Partial items
are the existing boot, module-header, SWI, metadata, filing-write, ResourceFS
and trace checkpoints. RCF is roughly the P0 subset, not all 70 items.

---

## A. Kernel and module architecture

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-A01 | Enter the real kernel entry point and workspace layout | Partial | P0 | XL | **Increment:** a **KERN workspace descriptor block** at `0x1F10` is published at boot — `KERN` magic, pointer to the workspace-descriptor table (`0x71010`), stack top (`0x9000`) and initial SVC mode (`0x10`) — alongside the existing zero-page `KERN` marker, SWI/IRQ vectors (`0x300/0x304`). Validated by `synthrom-r200-kern-workspace` and `synthrom-r200-kernel-vectors`. **Still Partial:** not the real kernel entry/`KERN` workspace layout, mode-transition sequence or full descriptor/relocation (A02 subset). **Since then:** the descriptor table and the tests at the start were taken out; the workspace is set up directly. |
| R200-A02 | Reconstruct the real workspace descriptor and relocation | Partial | P0 | L | **Increment:** a ROM **workspace descriptor table** at `0x71010` (`{addr, value}` pairs, `0xFFFFFFFF` terminator) is applied by a **single `relocate_ws` pass**. It drives the module-list head (`0x564`=`0x10000`), module count (`0x68`=0), heap base/claim, the whole **`KERN` workspace block** at `0x1F10` (magic, descriptor-table pointer, stack top `0x9000`, initial SVC mode `0x10`) and the **zero-page `KERN` marker/vectors** (`0x300/0x304/0x308`); all the bespoke stores were removed. Validated by `synthrom-r200-ws-descriptor` (all 11 pairs, applied values and resulting `KERN` block) plus `synthrom-r200-kern-workspace`/`-kernel-vectors`. **Stage 1 done:** descriptor entries are now 3-word `{addr, value, flags}`; flags bit 0 relocates a ROM pointer (`0x038xxxxx`) to the physical DRAM copy (`0x020xxxxx`) in the same `relocate_ws` pass. Table populated with `{0x68,0,0}` and a relocate probe entry `{0x020001B8, ROM+0x70400, 1}` -> marker `0x1bc=02070400`; acceptance 40/40. **Found:** all boot code emitted after the supervisor prompt loop (service dispatch, module chain walk, finalise, the original relocate call) is *unreachable* - the prompt loop is infinite, so those passes never run (root cause of the `0x564`=0 blocker). **Still Partial:** `0x564` must be set by the stage-2 RMA module chain in the live path; wider stacks/zero-page fields remain (A01). **Since then:** the descriptor table and the tests at the start were taken out; the workspace is set up directly. |
| R200-A03 | Real module chain format, headers, init and finalisation | Partial | P0 | XL | **Increment:** ROM/RAM module headers use real RISC OS field offsets — `+0` next, **`+4` start/init**, **`+8` finalise**, **`+12` service**, `+16` title, `+20` help (0) — with the chain loader calling init from **`+4`** (convention **`R0`=module flags, `R12`=private word (header), `R14`=return**, restoring `R12` because the synthetic SWI ABI uses `R12` as the SWI number). Per public PRM the **help & command keyword table is at `+24`** and the SWI chunk at `+28` (now `0`); CLI reads `+24`. `+0` is a RAM-chain link overlay. **Finalisation** is now implemented: after the relocation pass a reverse-order walk (last module first) calls each non-zero **`+8`** handler through the shared BL trampoline, skipping modules 2/3 which have no finaliser. Modules 0 and 1 record finaliser calls (`0x10108`, `0x1010C`) and the last id (`0x10110`); validated by `synthrom-r200-module-header` (real `+8` on modules 0/1, zero on 2/3), `synthrom-r200-finalise` (m0=1, m1=1, last=0x10) and chain/count/list/area checks. **Still Partial:** the four static headers remain rather than being removed. **Loaded modules** (`rom/modules.h`) are separate: read from disc into the heap at &1840000, started, listed, run, reinitialised and removed with `OS_Module` and the `*RM...` commands, with instances, commands, SWIs and service calls; checked by `ModTest` and `programs.py` on Arculator. Open: `*RMTidy` and `OS_Module 8` (moves nothing), `OS_Module` 17 and 19 up, the SWI decoding code entry. |
| R200-A04 | Service calls (`OS_ServiceCall`, service dispatch) | Done | P0 | L | **Increment:** a `servicecall` dispatcher walks the module chain in order, calling each non-zero **`+0C` service handler** through a BL trampoline with **`R1`=service number, `R12`=private word (module header), `R13`=full-descending stack** (PRM conventions). Two modules now carry real service handlers: **module 0** records the call (`0xBF8` count, `0xBFC` last service) and **claims `&46`** by returning `R1=0`; **module 1** records its own call (`0x10100`) and is only reached when nothing earlier claimed. The dispatcher **stops on `R1=0`**. Boot probes issue `&46` (claimed → module 1 not called) then `&27` (unclaimed → both called) via **`OS_Byte 143`**, after the workspace pass. `synthrom-r200-servicecall` asserts `m0=2, last=&27`; `synthrom-r200-serviceclaim` asserts `m1=1, claims=1`; `synthrom-r200-swi-service` asserts the 25th SWI-table entry is `&30` with a ROM handler; `synthrom-r200-osbyte143` asserts R1=0 (claimed) vs 255 (not) and R2 pass-through. **SWI `&30` wiring:** the direct dispatcher is reached through a small SWI entry stub (`BL servicecall; B done_pc`), because the SWI dispatcher jumps to handlers with `MOV pc,r9` and expects them to finish at its shared `done_pc` (restores `r4`–`r10`/`lr` and returns from the exception); returning with `MOV pc,lr` leaves the dispatcher frame on the stack and corrupts early boot. **`OS_Byte 143`** (R1=service, R2=value) calls the same dispatcher and maps the result to R1=0/255, passing R2 through. **Register propagation:** the dispatcher keeps **`R0`–`R9` live** (its state is in `R10`/`R11` plus a stack frame), so a handler's changes are seen by later modules instead of being overwritten by loop bookkeeping; handlers preserve `R0`–`R9` and use `R10`/`R11` scratch. `synthrom-r200-service-propagate` has module 0 change `R2`/`R3` for unclaimed `&27` and module 1 records `R2=0x67, R3=0xAA`. **Done scope:** service-call machinery — SWI `&30`, `OS_Byte 143`, ordered chain, claim (`R1=0`) and `R0`–`R9` register propagation — all asserted by `make test`. Real per-service behaviour (`&46` mode change, `&27` reset actions) is tracked separately as **R200-B08**. |
| R200-A05 | Vectors (`OS_Claim`, `OS_Release`, `OS_AddToVector`) | Done | P0 | M | `OS_Claim`, `OS_Release` and `OS_AddToVector` take the documented software vector numbers (`rom/irq.h`, 16 claims). IrqV, EventV and TickerV are called, newest claimant first; checked by `IrqTest`. Open: calling the other vectors (WrchV, ByteV, FileV, ...) from the SWIs that they stand for. **Since then:** the vectors of system calls are called too, with UKSWIV and `OS_CallAVector` (`VecTest`), and device vectors (`KernelTest`). `rom/c/hooks.c` calls these too, and DrawV; checked by `OsTest` (the `system` part of `programs.py`). |
| R200-A06 | Environment handlers and application space | Partial | P1 | L | **Increment:** `OS_ChangeEnvironment` (SWI &40, special-case dispatch since the 24-entry table is full) maintains an environment table at `0x17A0` — 13 slots (reason 0 memory limit, 1–12 handlers: undef/prefetch/data-abort/address-exception/error/callback/breakpoint/escape/event/exit/unused-SWI/upcall) × 12 bytes (`+0` handler/limit, `+4` workspace, `+8` buffer/save block). R1–R3 = 0 means read-only; non-zero replaces and returns the old value in the same register (PRM convention). Boot sets a 0x400000 memory-limit default, then sets/reads the error handler (reason 5, buffer 0x1A00) and the memory limit (reason 0): markers `0x194`=handler, `0x198=00000000` (old), `0x19c=00200000`. **Tail done:** the shared error-raise path (`raise_err_pc`) now calls the installed error handler (env slot 5) with R0 = error block; a default stub counts calls (marker `0x158=00000001`) and records the block pointer (`0x16c=00001a00`). Gotcha recorded: boot markers live at *physical* `0x02000100`+ (the MEMC maps logical page 0 to physical `0x8000`+), so the stub writes via `0x02000000+0x158`. Acceptance 33/33. **Tail done:** the ESC path (`sup_esc_pc`) now dispatches through `esc_dispatch_pc`, which calls the env slot 8 (escape) handler at `0x1800` with R12 = workspace if installed; probe markers `0x1ac`=1, `0x1b0`=0x2A; acceptance 39/39. **Still open:** exit/upcall/event dispatch through their slots, and application space is not usable. **Since then:** exit, error, escape, event and callback handlers of a program are called (`EscTest`, `IrqTest`), and programs run at &8000. Open: the upcall and exception handlers. **Since then:** all handlers of RISC OS 2 work, with `OS_ExitAndDie`, `OS_BreakCtrl` and `OS_UnusedSWI` (`rom/c/more.c`, `OsTest`). |
| R200-A07 | Real SWI chunk/dispatch machinery | Partial | P0 | L | The number comes from the SWI instruction and uses RISC OS 2 numbering, with the X bit, V-flag errors and error blocks. SWIs dispatch through a 27-entry table; `OS_WriteI+n` (&100-&1FF) is handled directly. The real chunk layout is not yet adopted. |
| R200-A08 | Error handling and message formatting | Partial | P1 | M | Full error block layout, error numbers/messages and `OS_GenerateError` reporting; no ad-hoc strings. |

## B. SWI coverage

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-B01 | `OS_Byte` core | Partial | P0 | L | 117/118 VDU variables, 160 palette, 161/162 CMOS, 121/122 raw keyboard, 128/129 keyboard buffer, 0 machine type. `*FX` is handled by the CLI. Mode, escape and the remaining status reasons are open. **Since then:** after the self-tests `rom/bytes.h` gives these numbers their RISC OS meaning (117 status, 160 VDU variables, 161/162 CMOS RAM) and adds 0, 4, 19, 20, 25, 112/113, 121/122, 127, 134, 135, 138, 145, 152, 163, 165 and the variables 166-255. |
| R200-B02 | `OS_Word` core | Done | P0 | L | Reasons 1-4 (clock and interval timer), 10 (character shape), 11 and 12 (palette, 8 bits for each of red, green and blue), 14 and 15 (date and time) and 21 (mouse). Reason 15 writes the clock chip too. Reasons 0, 9, 13 and 22 are done too (`rom/c/hooks.c`, `OsTest`); 20 has no public description. |
| R200-B03 | `OS_ReadVduVariables` / `OS_WriteVduVariables` | Done | P0 | M | `OS_ReadVduVariables` walks a `-1`-terminated list and returns the live block; columns/cursor/mode/pixel values validated. Writes remain via `OS_Byte 118`. **Since then:** once the prompt has started the numbers are those of RISC OS (0-12, 128-170, 256, 257). |
| R200-B04 | `OS_ReadEscapeState`, `OS_IntOn/Off` | Done | P1 | S | `OS_ReadEscapeState` returns the escape state in the C flag. `OS_IntOn` and `OS_IntOff` change the interrupt flag of the caller. The interrupt calls are checked by `IrqTest`. |
| R200-B05 | `OS_ReadSysInfo`, `OS_ReadUnsigned`, `OS_ReadUnsigned` variants | Partial | P1 | S | `OS_ReadUnsigned` follows the PRM convention: R0 = base 2-36 with flags, R1 = string, exit R0 preserved, R1 = terminator, R2 = value; accepts `&` hexadecimal, `base_digits` prefixes and letters up to base 36. Validated for `1234` (base 10), `&1F` (31) and `2_1010` (10). `OS_ReadSysInfo 9` returns the OS version strings (`RISC OS 3.10`, build date, description, hardware) and zero for other reasons. synthrom200: exit R0 now carries the flag bits — bit 31 set on range error (digit >= base), bit 30 set when no digits were consumed; verified via markers `0x130=0000000a`, `0x134=4000000a`, `0x138=8000000a`. **Since then:** `OS_ReadSysInfo` 0 gives the size of the screen memory and other reasons are errors, as in RISC OS 2. |
| R200-B06 | Full `OS_File`/`OS_FSControl`/`OS_GBPB` conventions | Partial | P0 | L | `OS_File` 0-11, 16-18 and 255, `OS_Args`, `OS_BGet`, `OS_Find` and `OS_GBPB` 1-4, 6, 9 and 10 use the documented registers (`rom/oscalls.h`), checked by `FileTest` and `WriteTest` in `scripts/camp/progs.py`. Files on ADFS can be open for output and update (`OutTest`). `OS_FSControl` is in `rom/c/fscontrol.c`, checked by the `Fsc` programs there. The filing systems of modules (`FSEntry_*`) are called from `rom/c/fsmodule.c`, checked by the module and program in `scripts/camp/fs`. Those are done too (`rom/c/more.c`, `OsTest`). |
| R200-B07 | `OS_ChangeEnvironment`, `OS_CallAfter`, ticker events | Done | P1 | M | `OS_CallAfter`, `OS_CallEvery` and `OS_RemoveTickerEvent` keep 16 entries and are run by the 100 Hz interrupt (`rom/irq.h`); checked by `IrqTest`. `OS_ChangeEnvironment`: see R200-A06. |
| R200-B08 | `OS_ServiceCall` and service reasons used by ROM200 modules | Partial | P0 | M | The **service-call mechanism** is complete in R200-A04 (SWI `&30`, `OS_Byte 143`, ordered chain, claim, `R0`–`R9` propagation). Boot broadcasts reach both modules with the PRM register convention (`R1`=service, `R12`=private word); `&46` is claimed and `&27` is not. `synthrom-r200-servicecall`/`-serviceclaim`/`-osbyte143`/`-service-propagate` assert the path. **Still Partial:** the actual per-reason behaviour modules should perform (e.g. real `Service_ModeChange`/`Service_Reset` side effects) and service reasons beyond `&46`/`&27`. Loaded modules get service calls first; the kernel itself issues only `Service_UKCommand` (4) to them. Since then: service &27 is issued after every reset, and a soft reset keeps the loaded modules (`rom/reset.h`). **Since then:** the ROM issues the service calls of RISC OS 2 but those for Econet and sound (`docs/status.md`, `OsTest`). |

## C. Console, VDU and video

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-C01 | Text VDU driver: cursor, scroll, windows, colours | Done | P0 | L | Window read/write, wrap, row clamp, scrolling, `VDU 30/31`, `VDU 17/20` monochrome colour, `VDU 28/26` text windows, `VDU 24` graphics-window capture, `VDU 8/9/10/11/12/13/127` cursor/clear/backspace and `VDU 23` redefinable glyphs backed by a 224-cell RAM font copied from the ROM at boot. **Since then:** `rom/vdu.h` replaces this driver once the prompt has started: all colours, tints, `VDU 5`, both cursors, scrolling in all directions of a window but sideways. |
| R200-C02 | Mode changes and screen banking | Partial (synthrom200: modes 0-21 and 23-28, banks, 1/2/4/8bpp console) | P0 | M | `VDU 22` selects numbered modes 0-15 via the public RISC OS 2 geometry table and programs VIDC/MEMC; `OS_Byte` 112/113/250/251 select and read VDU/display banks; `OS_Byte 135` reads the mode. Screen memory moved to physical `0x02040000` to avoid the low logical RAM mapping; console glyphs expand to 1/2/4/8bpp. 17 boot-acceptance checks. Real monitor selection, shadow screens and desktop bank use remain open. **Since then:** `rom/vdu.h` sets each mode with its own pixel rate and number of rows; `Screens` in `progs.py` looks at 11 modes in Arculator. Modes 16-21 and 23-28, `*Configure MonitorType` and 320K of screen memory with more than 1 MB are done too (`programs.py modes`); `ScreenSize` too (`rom/c/areas.c`); the screen is now at physical `0x02000000`. Open: shadow modes. |
| R200-C03 | Palette programming | Partial (synthrom200: 161–163 done) | P0 | S | `VDU 19` writes the VIDC display palette (12-bit BGR) and `OS_Byte 160` reads/writes a 16-entry logical→physical map (identity at boot). synthrom200: `OS_Byte 161` writes a physical palette entry (RAM store at `0x1B00+4*i` plus VIDC palette register, old value returned in R2), `162` reads it, `163` reads via the logical map; the CMOS file moved to `OS_Byte 164/165`. Note the VIDC register index travels in the top byte of the written value. The 1bpp console renders physical entries 0/1; logical remapping is API-only until a paletted mode exists. Arculator capture remains. **Since then:** `rom/vdu.h` sets the default palette of each mode, `VDU 19` and the border. |
| R200-C04 | Graphics primitives | Partial | P1 | L | Plot, line, rectangle, circle, flood fill and point per VDU 25; clipping honoured. Done in `rom/vdu.h` (`VduTest` in `progs.py`), with ellipses, copies and moves, actions 0-7 and `OS_ReadPoint`. Arcs, segments and sectors are done too. Open: colour patterns. |
| R200-C05 | Font rendering and scaling | Done | P1 | M | VDU 23,0..; bitmap font, scaling and character placement match the real console. Characters 128-255 (`rom/latin1.h`), sizes with `VDU 23,17,7`, fonts with `VDU 23,25` and `23,26`, teletext in mode 7; `BScreen`. |
| R200-C06 | Mouse pointer and pointer shapes | Open | P1 | M | Pointer definition, colours, position and on/off. |
| R200-C07 | VDU variables and `OS_Byte`/`OS_Word` integration | Partial | P0 | M | The block is populated and the console syncs cursor x/y; the text driver does not yet consume columns/windows for wrapping. **Since then:** done in `rom/vdu.h` and `rom/bytes.h`. |

## D. Input

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-D01 | Keyboard driver and key translation | Done (synthrom200) | P0 | L | `OS_Byte` 128/129 and `OS_ReadC` (SWI 4) read a 32-byte ring filled by the IRQ or by polling KART; make/break, left/right shift, caps, Ctrl and Alt are tracked, and Ctrl+letter/`@[\\]^_` produce the control codes. A 16-byte pressed-key bitmap backs `OS_Byte` 121/122. Held keys repeat with the configured delay and rate (`OS_Byte` 11 and 12), and the keyboard is also read while a SWI waits for the floppy disc. Alt types accents, symbols and numbers of characters (`rom/latin1.h`; `BAlt` and the lines before it in `programs.py`). International layouts remain. |
| R200-D02 | Key buffer and `*FX` behaviour | Done (synthrom200, prompt echo) | P0 | M | A 32-byte ring (0x1680/0x1690) and a 16-byte pressed-key bitmap back `OS_Byte` 121/122/128/129 and `OS_ReadC` (blocking); 15/21 flush KART and the ring. `*FX reason[,arg1[,arg2]]` parses decimal or `&`-hex with `OS_ReadUnsigned` and calls `OS_Byte`; 4/18/19/22 are accepted no-ops. Function-key expansion remains. **Since then:** Print and F1-F12 type the text of `Key$n` (`rom/input.h`), and `*FX` calls are in `rom/oscommands.h`. |
| R200-D03 | Mouse driver | Open | P1 | M | Quadrature/buttons, pointer position, `OS_Word 21` and mouse events. |
| R200-D04 | Joystick | Deferred | P2 | S | Not required for RCF. |
| R200-D05 | Input IRQs and event dispatch | Done | P0 | M | Timer 0, vertical sync and keyboard receive interrupt in USR mode and while `OS_ReadC` waits; the handler works in SVC mode and saves all registers (`rom/irq.h`). `OS_Byte` 13 and 14 switch events; vertical sync (4), interval timer (5) and key transition (11) are given to EventV and the event handler. **Since then:** `INKEY` of one key works. Buffer, character and Escape events are done too (`OsTest`). |

## E. Interrupts, time and events

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-E01 | Vsync IRQ and event dispatch | Open | P1 | M | Vsync events reach the pointer/Wimp-capable layer. |
| R200-E02 | Real-time clock, date and 5-byte time | Done | P0 | M | Date and time come from the PCF8583 once at the first prompt (`rom/clock.h`) and are counted by the 100 Hz interrupt. `OS_Word` 14 gives text, BCD or 5 bytes and 15 sets it, with the chip; so do `Sys$Date`, `Sys$Time` and `Sys$Year`. Checked by `ClockTest` and `programs.py`. `OS_Byte` 161 and 162 still use a copy of the CMOS defaults in RAM. |
| R200-E03 | `OS_CallAfter` / ticker events | Open | P1 | M | Timed callbacks and ticker removal. |
| R200-E04 | Escape handling and `*ESC` behaviour | Partial (synthrom200: prompt abort done) | P1 | S | Escape make sets the pending flag (when enabled), `*ESC ON/OFF` controls it, and `OS_Byte` 124/125/126/229 plus `OS_ReadEscapeState` are wired. Escape in the supervisor prompt sets the escape condition through `OS_Byte 125` (which calls the installed escape handler in SVC mode), drops the line, starts a new line and reprints the prompt; verified on Arculator. Error-raising semantics remain. |

## F. Filing: FileSwitch, FileCore and ADFS

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-F01 | Adopt the real `OS_GBPB` reason/handle convention | Done | P0 | M | `R0` = reason, `R1` = handle or directory, `R2` = memory, `R3` = count, `R4` = position; reasons 1/3 use the caller's position and 2/4 the file pointer. C is set if some bytes were not transferred. |
| R200-F02 | Catalogue-with-info | Done | P0 | M | `OS_GBPB` 10 returns load, exec, length, attributes, type and name in word-aligned records; 9 returns names. Both take a wildcard and resume from `R4`. |
| R200-F03 | FileCore write path | Partial | P0 | XL | WD1772 write-sector, old-map free-list first-fit allocation/free with fragment coalescing, map-sector checksums (documented 255-start downward fold), and directory entry add/remove with the directory check byte written as zero (ignored). `OS_File 1` saves `ceil(length/256)` **contiguous** sectors through the 0x3600 staging buffer (old-map files are contiguous; no multi-fragment old-map files; fragmented new-map is R200-F08). A single-entry write-through directory cache tags the 0x3800 buffer by base sector (0x9FF0 hit counter, 0x9FF8 valid, 0x9FFC base). Root-level names only. **Compaction**: documented old-map `CompactReq` &98 detection (total free >= requested but largest fragment < requested; ADFS errno 98 at 0xBE0; `OS_File 1` returns 98, distinct from errno-1 out-of-space); `OS_FSControl 5` returns R0 total free bytes + **R1 largest creatable object**; `adfs_map_stat`/`adfs_map_find`; **`*Compact`**/`adfs_map_compact` whole-disc compaction collecting free space by moving root-level regular files downward (sectors 0/1, 2-6, subdirectories fixed; totals preserved). A 300-byte save/read-back/delete across the sector boundary is validated on ARC-01/03; `synthrom-r200-adfs-compact`. |
| R200-F04 | ADFS save, delete and append | Done | P0 | L | `OS_File` 0/10 (save), 7/11 (create) and 6 (delete) work with paths and keep the directory in order. `OS_Find` &8x and &Cx, `OS_BPut`, `OS_GBPB` 1 and 2 and `OS_Args` 1, 3 and 4 write open files and extend them in place, or in a new place when the space after them is used. `OutTest` checks the calls and `programs.py` the bytes on the disc. |
| R200-F05 | Directory create/delete/rename | Done | P0 | L | `OS_File` 8/`*CDir` create a directory with its real parent, `OS_File` 6/`*Remove` delete files and empty directories; both accept paths. `*Rename` accepts paths and keeps the attributes, also to another directory of the same disc ("Bad rename" for another disc), and updates the name and parent stored inside a renamed directory. |
| R200-F06 | Free-space map and disc information | Partial | P0 | M | The old-map free list is parsed; `OS_FSControl 5` returns total free bytes **and** largest creatable object; `*FREE`/`*MAP`/`*Ex` report the total, fragment count and first fragment (validated against ARC-01/03); **`*MAP` also emits a textual fragment list** (`S<hex> L<hex>` per free fragment, appended to `0x1CF0` and printed via `OS_WriteN`). `OS_GBPB 6` returns the current directory (`$`, owner privilege). |
| R200-F07 | Format | Partial | P1 | M | `*Format` and `*Verify` for floppy discs in L, D and E format (`rom/c/floppy.c`), also in the filer's menu. The `format` sessions of `programs.py` test them. Not done: discs with damaged places, hard discs. |
| R200-F08 | New-map (E+/F) support | Partial | P1 | L | E format floppy discs can be read, written and made (`rom/c/newmap.c`), with files in several pieces and shared objects, and hard discs with maps of several zones; the `newmap` session of `programs.py` tests those. `*Compact` works there. Not done: F format floppies (RISC OS 3). |
| R200-F09 | Hard disc / IDE backend | Partial | P1 | L | ST506 hard discs of the A400 machines, drives 4 and 5 (`rom/c/hard.c`), with the geometry from the boot block; the `hard` session of `programs.py` tests them. The defect list is used, and `ADFS_DiscOp` formats tracks. Not done: a program that formats a whole disc, IDE. |
| R200-F10 | Wildcards, CSD and library paths | Partial (synthrom200: *DIR/*LIB + CSD-relative resolve) | P0 | M | `adfs_resolve` matches `#` (one character) and a trailing `*` (rest of the component); validated with `OS_File 0` on `!*` against ARC-01/03. The `@` (CSD) and `%` (library) path elements resolve via their stored sectors. **synthrom200:** `*DIR` and `*LIB` are now reached by the CLI (previously unreachable despite code existing), the missing command strings are emitted, and unprefixed paths start at the CSD (`0x1F90`) rather than always at the root. No-disc boot checks verify `DIR $`→CSD 2 and `LIB $`→LIBSEC 2. `File$Path` and names such as `Lib:Name` work (`rom/c/path.c`, `BPath`). |
| R200-F11 | Metadata writes and timestamps | Done | P0 | M | `OS_File` 1-4 write load, exec and attributes; 9, 10 and 11 stamp the file with the time of the clock, and `*Info` prints it. |
| R200-F12 | Real RAMFS directory filesystem | Done (synthrom200) | P1 | L | Replace the single-record RAMFILE toy with a directory FS. `rom/c/ramdisc.c`: a disc in memory with its own icon, see `status.md`. |
| R200-F13 | Real ResourceFS descriptors/messages/sprites | Partial | P1 | M | Standard resource descriptor format and message/sprite lookup. |
| R200-F14 | NetFS | Deferred | P2 | XL | Not required for RCF. |
| R200-F15 | FileSwitch completeness | Partial | P0 | L | Full path canonicalisation, FS switching, open-file table, `OS_Args` and error semantics. |

## G. CLI, shell and system variables

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-G01 | Full system variables and expansion | Partial | P0 | M | `OS_ReadVarVal`/`OS_SetVarVal` use the documented registers for strings, numbers and macros (`VarTest`). `*Set`, `*SetEval`, `*SetMacro`, `*Show` and `*Unset`; `OS_GSTrans` and `OS_EvaluateExpression` (`rom/gstrans.h`, `TextTest`). `Run$Path`, `Alias$*` and `Alias$@RunType_*` work (`rom/start.h`). Open: `Boot$*`, `Alias$@LoadType_*`. `OS_GSInit`, `OS_GSRead` and code variables work. |
| R200-G02 | Core command set (`*RUN` runs Absolute programs from ADFS) | Partial | P0 | L | `*Run`, the 37 filing commands in `rom/commands.h` and the 16 kernel commands in `rom/oscommands.h` (listed in `docs/status.md`), checked by `programs.py` on Arculator. `*Obey` and application directories are in `rom/start.h`. `*Configure`, `*Status` and booting from `*Opt 4` are in `rom/c/config.c`. `rom/c/utility.c`, `country.c`, `fscommand.c`, `debug.c`, `sprite.c` and `deskfs.c` have the rest of RISC OS 2's commands, checked by `programs.py commands`. The network commands are in `econet/`. Open: `*Backup` and the memory sizes of `*Configure`; filing systems other than ADFS still use the older versions. |
| R200-G03 | `*FX`, `*KEY`, `*ALIAS`, `*SET` | Done | P0 | M | `*FX`, `*Key` and `*Set` work as documented (`programs.py`). Aliases (`Alias$name`) are in `rom/start.h`. |
| R200-G04 | `*IF`/`*ELSE`/`*ENDIF`/`*ERROR` | Done | P1 | M | `*If <expression> Then <command> [Else <command>]` and `*Error [<number>] <text>` in `rom/oscommands.h`. RISC OS 2 has no `*Else` or `*EndIf` commands, so the old stubs are gone. |
| R200-G05 | Command abbreviation and parsing | Partial (synthrom200: prefix abbreviation implemented) | P1 | M | synthrom200: module-command compare loop accepts a typed word end (NUL/space) as a prefix match (disassembly-verified); positive end-to-end verification is blocked because the module-list head `0x564` is 0 in this build (pre-existing A02 gap). Redirection is done (`rom/c/redirect.c`; `RdTest` and the `redirect` session of `programs.py`). Quoting remains. |
| R200-G06 | `*BASIC`, `*DESKTOP`, `*SHUT` | Done | P1 | M | See G04, H04 and H07. |

## H. Modules and desktop (RDF)

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-H01 | Wimp | Partial | P2 | XL | Desktop starts, windows open/close/drag, redraw and task switching. `rom/c/wimp*.c`: all 52 calls of the window manager; `BWimp` in `scripts/camp/basic` checks about 70 results, with fonts in icons and templates. Open: window tools from sprites, dragging whole windows. |
| R200-H02 | Font manager | Partial | P2 | L | Outline/bitmap font selection and rendering. `rom/c/font*.c`: all 30 calls of RISC OS 2, `*FontCat` and `*FontList`; `BFont` in `scripts/camp/basic` checks 71 results, among them characters against pictures made by `mkfont.py`. `BSheet` checks `f9999x9999` and `b9999x9999` files, `Font_MakeBitmap` and `Font_SetFontMax`. Open: scaffolds, stroked paths, a comparison with real fonts. |
| R200-H03 | SpriteExtend / SpriteUtils | Done | P2 | L | Sprite loading, plotting and scaling. `OS_SpriteOp` is in the kernel for user areas (`rom/sprites.h`; `SpriteTest` and `SpriteFile` in `progs.py`): see `status.md`. All reasons of RISC OS 2 are there (`rom/c/sprops.c` has the last ones; `OsTest`), and the system area with its commands (`rom/c/sprite.c`). |
| R200-H04 | BASIC | Done (known differences in `status.md`) | P2 | XL | BASIC interpreter runs simple programs. `rom/c/` has a BBC BASIC V with its assembler. |
| R200-H05 | Filer, TaskManager, Supervisor | Partial | P2 | L | Desktop file management and task control. `rom/c/filer.c`, `manager.c` and `palette.c`: see `status.md`; `BDesk` in `scripts/camp/basic` uses them with a mouse. The network's icon is in `econet/netfiler.c`. |
| R200-H06 | ColourTrans, Draw, Hourglass | Done | P2 | L | Supporting desktop modules. `rom/c/colour.c`, `draw.c` and `hourglass.c`: all calls of RISC OS 2; those of Draw for floating point give an error, as there. `BColour` (52 results) and `BDraw` (92) in `scripts/camp/basic`. Open: `DrawV`. |
| R200-H08 | Sound: SoundDMA, SoundChannels, SoundScheduler | Done (differences in `status.md`) | P2 | L | `*Sound`, `SOUND` and the bell are heard; voices of programs work. `rom/c/sound.c`; tested by `BSound`, which records what the channels put into the buffer. |
| R200-H07 | `!Boot`/`!Run` and desktop startup | Done | P2 | L | `*Desktop [<command> \| -File <file>]` starts the task manager, the palette utility and the filer, tasks of other modules (service &49) and the command. `!Boot` or `!Sprites` of applications are used when their directory is opened, `!Run` when they are started. The desktop starts after a reset unless configured otherwise (`rom/c/config.c`). `BDesk` starts from a desktop boot file (type &FEA). |

## I. Hardware, packaging and validation

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-I01 | Keyboard/mouse hardware protocol | Partial (keyboard done) | P0 | M | Keyboard: the ROM runs the Archimedes keyboard protocol over the KART (HRST/RAK1/RAK2 handshake, two-byte key data with BACK/SACK) and uses the documented low-level key numbers; verified on Arculator by typing at the prompt. Mouse data (enable bit, `&3x` packets) and interrupt-driven input remain. |
| R200-I02 | FDC write/format model | Done (synthrom200) | P0 | M | Write-sector, format-track and verify commands; image bytes match. The driver uses all three; the images are compared after the `format` session. |
| R200-I03 | Serial, podule and Econet | Partial | P2 | L | The serial port is done (`rom/c/serial.c`, `SeTest` and the `serial` session of `programs.py`), but not tried on a real machine. Expansion cards are done (`rom/c/podule.c`, `PoTest` and the `cards` sessions of `programs.py`), but only tried with simulated ones. Files of the host are shared through Arculator's HostFS (`rom/c/whole.c`, `HfTest` and the `hostfs` sessions of `programs.py`). The modules for Econet are packed in the ROM, for a virtual card for Arculator (`econet/`, `scripts/camp/network.py`), without bridges and Notify. |
| R200-I09 | Printing and the parallel port | Done | P1 | M | Characters printed with `OS_PrintChar`, VDU 1 to 3, `printer:` and `PrinterType$n` reach the printer as they were sent (`rom/c/printer.c`, `PrTest` in `programs.py`). Not tried on a real machine. Printer drivers for graphics are separate. |
| R200-I04 | Arculator boot capture | Done | P0 | S | `make arculator` boots a 1, 2 and 4 MB A3000 headless and saves screenshots before and after typing to `arculator-out/` (also a CI artefact). |
| R200-I05 | Trace parity with the real ROM over the boot interval | Open | P1 | M | Compare boot behaviour against a locally supplied real ROM on Arculator (the image is never committed); document divergences. |
| R200-I06 | ROM image layout, checksum and ID | Open | P1 | M | 512 KB image layout matches A3000 expectations; checksum/ID fields are correct. |
| R200-I07 | Automated Arculator acceptance script | Done | P0 | M | `scripts/arculator-test.sh` (`make arculator`, run in CI): builds Arculator at a pinned commit with a trace hook, boots the ROM on 1/2/4 MB A3000s under Xvfb, compares the self-test markers with `scripts/arculator-markers.expected`, types `HEAP` (Shift) and `help` and checks the line buffer, the `Unknown command` error and the `*HELP` listing. A disc image (save/load/persist) is not yet part of it. |
| R200-I08 | Deterministic regeneration | Done | P0 | S | `rom/verify.sh` (`make verify-rom`) checks the generated image against `rom/synthrom200.sha256`. |

## J. Licensing and provenance

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-J01 | Provenance headers for ROOL-derived 26-bit ports | Done | P0 | S | No file in this repo is ROOL-derived (clean-room boundary), so the requirement is met as an SPDX `Apache-2.0` + provenance line on every authored file. Any future ROOL-derived port must record the source version/files and keep its notices. |
| R200-J02 | Third-party licence inventory | Done | P0 | S | `docs/third-party-licences.md` inventories every bundled component (rom/, scripts/, docs) as Apache-2.0 original code, lists Arculator (GPL v2) as fetched at test time and never bundled, lists referenced-but-not-bundled items (Acorn ROMs, ROOL sources, PRMs, RPCEmu, MAME drivers, ARM ARM) and records the no-GPL/LGPL-in-image check. |

---

## Finalisation gates

| Gate | Scope | Exit criteria |
| --- | --- | --- |
| **RF0** | Current baseline | Boots on Arculator (1/2/4 MB A3000) to a USR-mode `*` prompt with keyboard input, module commands, error reporting and fault handlers; `make arculator` green. |
| **RF1** | Kernel and modules | A01–A05, A07, B08: real kernel entry, relocation, module chain, vectors, services. Trace parity over kernel init. |
| **RF2** | Console and input | C01–C03, C07, D01–D02, D05, E02: real VDU text, keyboard, RTC, input IRQs. |
| **RF3** | Writable filing | F01–F06, F10–F11, F15, I02: real `OS_GBPB`, catalogue-with-info, FileCore/ADFS write, free space, directories, wildcards. |
| **RF4** | CLI and environment | G01–G05, E04: variables, core commands, parsing, escape. |
| **RF5** | **RCF acceptance** | I04–I07, J01: Arculator A3000 boots to a usable prompt; scripted acceptance passes; provenance complete. |
| **RF6** | Desktop (RDF) | H01–H07: desktop starts and basic tasks run. |

### RCF acceptance scenario

1. Attach a writable old-map ADFS floppy image.
2. Boot `roms/synthrom200` in Arculator (A3000, ARM2, 1-4 MiB).
3. Reach a `*` prompt with a working cursor and scroll.
4. Type on the keyboard and see characters echo.
5. `*CAT`, `*DIR`, `*SAVE`, `*LOAD`, `*RENAME`, `*REMOVE`, `*FREE`.
6. Read and set a system variable; read the RTC date/time.
7. Reboot and confirm the saved file and directory changes persist.
8. The capture and assertions are produced by one script.

---

## Immediate queue (next 10)

1. **R200-F03 tail** — old-map compaction (`*Compact` + documented `CompactReq`/`&98` detection for a contiguous-fit failure; **not** multi-fragment old-map files; fragmented new-map support belongs to R200-F08).
2. **R200-F06 tail** — textual `*Map` (fragment list). *(textual fragment list emitted; see R200-F06.)*
3. **R200-F10** — done. *(`File$Path`, `Run$Path`, `*Dir`, `*Up`, `*Lib` and paths from `$`, `@`, `^` and `%` work.)*
4. **R200-A03 tail** — moving modules (`*RMTidy`). *(Loading and running them works.)*
5. **R200-G01** — code variables.
6. **R200-B05** — variants of `OS_ReadUnsigned`.
7. ~~R200-F11~~ done.
8. **R200-I07 tail** — attach a disc image in the Arculator test (save, load, persist across reboot).
9. ~~R200-D01/D02~~ done (key translation + prompt echo verified on Arculator by `make arculator`).
10. **R200-C02** — mode changes and screen banking.

## Known blockers

- **Save limits**: root-level leaf names; **old-map files are
  contiguous** (a save must fit inside one contiguous free fragment). A
  save larger than the largest free fragment is now *distinguished* from
  plain out-of-space (ADFS errno **98 `CompactReq`** at `0xBE0`,
  `OS_File 1` returns 98; `OS_FSControl 5` reports total + largest;
  `*Compact`/`adfs_map_compact` coalesces free space by moving root-level
  regular files). Multi-fragment files are a **new-map (R200-F08)**
  feature; nested directory reads bypass the single-entry directory cache.
- **R200-A01–A03** are a large refactor: the current image uses a bespoke
  boot sequence and four static module headers, not the real kernel/module
  structures. Everything else is currently layered on that base.
- **RDF (H01–H07)** depends on permissively licensed 26-bit ports of ROOL
  components; each needs a provenance header and licence review.
- **RPCEmu/32-bit** work is out of scope for this backlog; ROM200 stays
  26-bit.

## Updating this backlog

- Change status only with the corresponding test/capture in the same commit.
- Add a new ID rather than renumbering.
- Keep the “Immediate queue” to ten items; move completed items to the gate
  table and the change log below.
- Record every Arculator capture in `docs/arculator-validation.md`.

History of individual items is in the git log.
