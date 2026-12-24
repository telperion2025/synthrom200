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
| R200-A01 | Enter the real kernel entry point and workspace layout | Partial | P0 | XL | **Increment:** a **KERN workspace descriptor block** at `0x1F10` is published at boot — `KERN` magic, pointer to the workspace-descriptor table (`0x71010`), stack top (`0x9000`) and initial SVC mode (`0x10`) — alongside the existing zero-page `KERN` marker, SWI/IRQ vectors (`0x300/0x304`). Validated by `synthrom-r200-kern-workspace` and `synthrom-r200-kernel-vectors`. **Still Partial:** not the real kernel entry/`KERN` workspace layout, mode-transition sequence or full descriptor/relocation (A02 subset). |
| R200-A02 | Reconstruct the real workspace descriptor and relocation | Partial | P0 | L | **Increment:** a ROM **workspace descriptor table** at `0x71010` (`{addr, value}` pairs, `0xFFFFFFFF` terminator) is applied by a **single `relocate_ws` pass**. It drives the module-list head (`0x564`=`0x10000`), module count (`0x68`=0), heap base/claim, the whole **`KERN` workspace block** at `0x1F10` (magic, descriptor-table pointer, stack top `0x9000`, initial SVC mode `0x10`) and the **zero-page `KERN` marker/vectors** (`0x300/0x304/0x308`); all the bespoke stores were removed. Validated by `synthrom-r200-ws-descriptor` (all 11 pairs, applied values and resulting `KERN` block) plus `synthrom-r200-kern-workspace`/`-kernel-vectors`. **Stage 1 done:** descriptor entries are now 3-word `{addr, value, flags}`; flags bit 0 relocates a ROM pointer (`0x038xxxxx`) to the physical DRAM copy (`0x020xxxxx`) in the same `relocate_ws` pass. Table populated with `{0x68,0,0}` and a relocate probe entry `{0x020001B8, ROM+0x70400, 1}` -> marker `0x1bc=02070400`; acceptance 40/40. **Found:** all boot code emitted after the supervisor prompt loop (service dispatch, module chain walk, finalise, the original relocate call) is *unreachable* - the prompt loop is infinite, so those passes never run (root cause of the `0x564`=0 blocker). **Still Partial:** `0x564` must be set by the stage-2 RMA module chain in the live path; wider stacks/zero-page fields remain (A01). |
| R200-A03 | Real module chain format, headers, init and finalisation | Partial | P0 | XL | **Increment:** ROM/RAM module headers use real RISC OS field offsets — `+0` next, **`+4` start/init**, **`+8` finalise**, **`+12` service**, `+16` title, `+20` help (0) — with the chain loader calling init from **`+4`** (convention **`R0`=module flags, `R12`=private word (header), `R14`=return**, restoring `R12` because the synthetic SWI ABI uses `R12` as the SWI number). Per public PRM the **help & command keyword table is at `+24`** and the SWI chunk at `+28` (now `0`); CLI reads `+24`. `+0` is a RAM-chain link overlay. **Finalisation** is now implemented: after the relocation pass a reverse-order walk (last module first) calls each non-zero **`+8`** handler through the shared BL trampoline, skipping modules 2/3 which have no finaliser. Modules 0 and 1 record finaliser calls (`0x10108`, `0x1010C`) and the last id (`0x10110`); validated by `synthrom-r200-module-header` (real `+8` on modules 0/1, zero on 2/3), `synthrom-r200-finalise` (m0=1, m1=1, last=0x10) and chain/count/list/area checks. **Still Partial:** headers are not relocated (ROM-resident code, no RMA copy/relocation), and the four static headers remain rather than being removed. |
| R200-A04 | Service calls (`OS_ServiceCall`, service dispatch) | Done | P0 | L | **Increment:** a `servicecall` dispatcher walks the module chain in order, calling each non-zero **`+0C` service handler** through a BL trampoline with **`R1`=service number, `R12`=private word (module header), `R13`=full-descending stack** (PRM conventions). Two modules now carry real service handlers: **module 0** records the call (`0xBF8` count, `0xBFC` last service) and **claims `&46`** by returning `R1=0`; **module 1** records its own call (`0x10100`) and is only reached when nothing earlier claimed. The dispatcher **stops on `R1=0`**. Boot probes issue `&46` (claimed → module 1 not called) then `&27` (unclaimed → both called) via **`OS_Byte 143`**, after the workspace pass. `synthrom-r200-servicecall` asserts `m0=2, last=&27`; `synthrom-r200-serviceclaim` asserts `m1=1, claims=1`; `synthrom-r200-swi-service` asserts the 25th SWI-table entry is `&30` with a ROM handler; `synthrom-r200-osbyte143` asserts R1=0 (claimed) vs 255 (not) and R2 pass-through. **SWI `&30` wiring:** the direct dispatcher is reached through a small SWI entry stub (`BL servicecall; B done_pc`), because the SWI dispatcher jumps to handlers with `MOV pc,r9` and expects them to finish at its shared `done_pc` (restores `r4`–`r10`/`lr` and returns from the exception); returning with `MOV pc,lr` leaves the dispatcher frame on the stack and corrupts early boot. **`OS_Byte 143`** (R1=service, R2=value) calls the same dispatcher and maps the result to R1=0/255, passing R2 through. **Register propagation:** the dispatcher keeps **`R0`–`R9` live** (its state is in `R10`/`R11` plus a stack frame), so a handler's changes are seen by later modules instead of being overwritten by loop bookkeeping; handlers preserve `R0`–`R9` and use `R10`/`R11` scratch. `synthrom-r200-service-propagate` has module 0 change `R2`/`R3` for unclaimed `&27` and module 1 records `R2=0x67, R3=0xAA`. **Done scope:** service-call machinery — SWI `&30`, `OS_Byte 143`, ordered chain, claim (`R1=0`) and `R0`–`R9` register propagation — all asserted by `make test`. Real per-service behaviour (`&46` mode change, `&27` reset actions) is tracked separately as **R200-B08**. |
| R200-A05 | Vectors (`OS_Claim`, `OS_Release`, `OS_AddToVector`) | Done | P0 | M | **Done:** SWI &1F/&20/&47 dispatch via special-cases to `claim_pc`/`release_pc`/`addvec_pc` over a 5-slot claim table at `0x1740` (vectors 0x08-0x18, 16-byte slots: old word, routine, workspace, claimed flag, chain count). Claim saves the old vector word and installs a branch to R1; Release restores it only if claimed by R1; AddToVector bumps the chain count. Boot probes on spare vector 0x10 (DABT — claiming 0x08 would divert every later SWI, since this machine vectors SWIs through low address 0x08) verified by the boot self-test markers (`make arculator`): claim=1, new word installed, release=1, original restored, chain count=1. SWI/IRQ vectors themselves are covered by the dispatcher/IRQ handler. |
| R200-A06 | Environment handlers and application space | Partial | P1 | L | **Increment:** `OS_ChangeEnvironment` (SWI &40, special-case dispatch since the 24-entry table is full) maintains an environment table at `0x17A0` — 13 slots (reason 0 memory limit, 1–12 handlers: undef/prefetch/data-abort/address-exception/error/callback/breakpoint/escape/event/exit/unused-SWI/upcall) × 12 bytes (`+0` handler/limit, `+4` workspace, `+8` buffer/save block). R1–R3 = 0 means read-only; non-zero replaces and returns the old value in the same register (PRM convention). Boot sets a 0x400000 memory-limit default, then sets/reads the error handler (reason 5, buffer 0x1A00) and the memory limit (reason 0): markers `0x194`=handler, `0x198=00000000` (old), `0x19c=00200000`. **Tail done:** the shared error-raise path (`raise_err_pc`) now calls the installed error handler (env slot 5) with R0 = error block; a default stub counts calls (marker `0x158=00000001`) and records the block pointer (`0x16c=00001a00`). Gotcha recorded: boot markers live at *physical* `0x02000100`+ (the MEMC maps logical page 0 to physical `0x8000`+), so the stub writes via `0x02000000+0x158`. Acceptance 33/33. **Tail done:** the ESC path (`sup_esc_pc`) now dispatches through `esc_dispatch_pc`, which calls the env slot 8 (escape) handler at `0x1800` with R12 = workspace if installed; probe markers `0x1ac`=1, `0x1b0`=0x2A; acceptance 39/39. **Still open:** exit/upcall/event dispatch through their slots, and application space is not usable. |
| R200-A07 | Real SWI chunk/dispatch machinery | Partial | P0 | L | The number comes from the SWI instruction and uses RISC OS 2 numbering, with the X bit, V-flag errors and error blocks. SWIs dispatch through a 27-entry table; `OS_WriteI+n` (&100-&1FF) is handled directly. The real chunk layout is not yet adopted. |
| R200-A08 | Error handling and message formatting | Partial | P1 | M | Full error block layout, error numbers/messages and `OS_GenerateError` reporting; no ad-hoc strings. |

## B. SWI coverage

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-B01 | `OS_Byte` core | Partial | P0 | L | 117/118 VDU variables, 160 palette, 161/162 CMOS, 121/122 raw keyboard, 128/129 keyboard buffer, 0 machine type. `*FX` is handled by the CLI. Mode, escape and the remaining status reasons are open. |
| R200-B02 | `OS_Word` core | Partial | P0 | L | Reason 0 reads a VDU variable into the block; reason 1 now writes one (roundtrip verified); reasons 14/15 read/write the centisecond time; **reasons 11/12 now read/write a palette entry** (block +0 logical, +1 physical, +2/+3/+4 R/G/B nibbles; stores the 12-bit word at `0x1B00+4*physical` and `map[logical]=physical` at `0x1B80`). Verified by boot markers `0x188=00000400`, `0x18c=0c0b0a05`, `0x190=00000cba` (acceptance 30/30). Mode, keyboard and mouse reasons still open. |
| R200-B03 | `OS_ReadVduVariables` / `OS_WriteVduVariables` | Done | P0 | M | `OS_ReadVduVariables` walks a `-1`-terminated list and returns the live block; columns/cursor/mode/pixel values validated. Writes remain via `OS_Byte 118`. |
| R200-B04 | `OS_ReadEscapeState`, `OS_IntOn/Off` | Partial (synthrom200: masks + carry mirror done) | P1 | S | `OS_ReadEscapeState` (SWI 44) returns the pending escape flag in R0 and mirrors the would-be carry at zero-page `0x16C4` (the dispatcher's `MOVS pc,lr` return restores the caller's SPSR, so a real carry cannot survive the SWI return on ARM26 — documented limitation); `OS_Byte` 124/125/126 clear/set/acknowledge it and 229 reads it. `OS_IntOff` (SWI 43)/`OS_IntOn` (SWI 45) set/clear the IRQ-disable mask byte at `0x16C8`. Verified by boot markers `0x120/0x124/0x128/0x12C` in `make arculator`. |
| R200-B05 | `OS_ReadSysInfo`, `OS_ReadUnsigned`, `OS_ReadUnsigned` variants | Partial | P1 | S | `OS_ReadUnsigned` follows the PRM convention: R0 = base 2-36 with flags, R1 = string, exit R0 preserved, R1 = terminator, R2 = value; accepts `&` hexadecimal, `base_digits` prefixes and letters up to base 36. Validated for `1234` (base 10), `&1F` (31) and `2_1010` (10). `OS_ReadSysInfo 9` returns the OS version strings (`RISC OS 3.10`, build date, description, hardware) and zero for other reasons. synthrom200: exit R0 now carries the flag bits — bit 31 set on range error (digit >= base), bit 30 set when no digits were consumed; verified via markers `0x130=0000000a`, `0x134=4000000a`, `0x138=8000000a`. |
| R200-B06 | Full `OS_File`/`OS_FSControl`/`OS_GBPB` conventions | Partial | P0 | L | Reason codes and register conventions match RISC OS (not the synthetic reason/handle-in-`R0` convention); catalogue-with-info works. |
| R200-B07 | `OS_ChangeEnvironment`, `OS_CallAfter`, ticker events | Partial | P1 | M | `OS_ChangeEnvironment` done (R200-A06). **Increment:** `OS_CallAfter` (SWI &3B, special-case dispatch) registers a single-shot ticker event in a 4-slot list at logical `0x1840` (`+0` due cs, `+4` routine, `+8` R12 value; due = now(`0x3A0`)+R0); a `tick_check_pc` dispatcher hooked into the ReadC poll loop fires due events with R12 = stored value and clears the slot. Boot probe registers an interval-0 event with a stub: markers `0x164=00000001` (registered), `0x168>=1` (fired), `0x108=00001234` (R12 passed); acceptance 35/35. **Tail done:** `OS_CallEvery` (&3C, interval = R0+1 per PRM, re-arms `due += interval`) and `OS_RemoveTickerEvent` (&3D, matches routine+R12, clears slot; removals counted at physical `0x1A0`). Slots extended to 16 bytes (+12 interval); `tick_check` also advances the `0x3A0` tick in the idle poll loop so repeating events fire. Probes: markers `0x164`=3 registered, `0x168`=1 (single-shot fired once), `0x1a4`>1 (repeat fires), `0x1a8`=0x9ABC, `0x1a0`=1 (removed). Acceptance 38/38. |
| R200-B08 | `OS_ServiceCall` and service reasons used by ROM200 modules | Partial | P0 | M | The **service-call mechanism** is complete in R200-A04 (SWI `&30`, `OS_Byte 143`, ordered chain, claim, `R0`–`R9` propagation). Boot broadcasts reach both modules with the PRM register convention (`R1`=service, `R12`=private word); `&46` is claimed and `&27` is not. `synthrom-r200-servicecall`/`-serviceclaim`/`-osbyte143`/`-service-propagate` assert the path. **Still Partial:** the actual per-reason behaviour modules should perform (e.g. real `Service_ModeChange`/`Service_Reset` side effects) and service reasons beyond `&46`/`&27`. |

## C. Console, VDU and video

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-C01 | Text VDU driver: cursor, scroll, windows, colours | Done | P0 | L | Window read/write, wrap, row clamp, scrolling, `VDU 30/31`, `VDU 17/20` monochrome colour, `VDU 28/26` text windows, `VDU 24` graphics-window capture, `VDU 8/9/10/11/12/13/127` cursor/clear/backspace and `VDU 23` redefinable glyphs backed by a 224-cell RAM font copied from the ROM at boot. |
| R200-C02 | Mode changes and screen banking | Partial (synthrom200: modes 0-15, banks, 1/2/4/8bpp console) | P0 | M | `VDU 22` selects numbered modes 0-15 via the public RISC OS 2 geometry table and programs VIDC/MEMC; `OS_Byte` 112/113/250/251 select and read VDU/display banks; `OS_Byte 135` reads the mode. Screen memory moved to physical `0x02040000` to avoid the low logical RAM mapping; console glyphs expand to 1/2/4/8bpp. 17 boot-acceptance checks. Real monitor selection, shadow screens and desktop bank use remain open. |
| R200-C03 | Palette programming | Partial (synthrom200: 161–163 done) | P0 | S | `VDU 19` writes the VIDC display palette (12-bit BGR) and `OS_Byte 160` reads/writes a 16-entry logical→physical map (identity at boot). synthrom200: `OS_Byte 161` writes a physical palette entry (RAM store at `0x1B00+4*i` plus VIDC palette register, old value returned in R2), `162` reads it, `163` reads via the logical map; the CMOS file moved to `OS_Byte 164/165`. Note the VIDC register index travels in the top byte of the written value. The 1bpp console renders physical entries 0/1; logical remapping is API-only until a paletted mode exists. Arculator capture remains. |
| R200-C04 | Graphics primitives | Open | P1 | L | Plot, line, rectangle, circle, flood fill and point per VDU 25; clipping honoured. |
| R200-C05 | Font rendering and scaling | Open | P1 | M | VDU 23,0..; bitmap font, scaling and character placement match the real console. |
| R200-C06 | Mouse pointer and pointer shapes | Open | P1 | M | Pointer definition, colours, position and on/off. |
| R200-C07 | VDU variables and `OS_Byte`/`OS_Word` integration | Partial | P0 | M | The block is populated and the console syncs cursor x/y; the text driver does not yet consume columns/windows for wrapping. |

## D. Input

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-D01 | Keyboard driver and key translation | Done (synthrom200) | P0 | L | `OS_Byte` 128/129 and `OS_ReadC` (SWI 4) read a 32-byte ring filled by the IRQ or by polling KART; make/break, left/right shift, caps, Ctrl and Alt are tracked, and Ctrl+letter/`@[\\]^_` produce the control codes. A 16-byte pressed-key bitmap backs `OS_Byte` 121/122. International layouts remain. |
| R200-D02 | Key buffer and `*FX` behaviour | Done (synthrom200, prompt echo) | P0 | M | A 32-byte ring (0x1680/0x1690) and a 16-byte pressed-key bitmap back `OS_Byte` 121/122/128/129 and `OS_ReadC` (blocking); 15/21 flush KART and the ring. `*FX reason[,arg1[,arg2]]` parses decimal or `&`-hex with `OS_ReadUnsigned` and calls `OS_Byte`; 4/18/19/22 are accepted no-ops. Function-key expansion remains. |
| R200-D03 | Mouse driver | Open | P1 | M | Quadrature/buttons, pointer position, `OS_Word 21` and mouse events. |
| R200-D04 | Joystick | Deferred | P2 | S | Not required for RCF. |
| R200-D05 | Input IRQs and event dispatch | Partial | P0 | M | The IRQ handler services KART Rx full (reads the key, counts it) and IRQ B is enabled; real exception delivery, an IRQ stack/register save and event dispatch remain. |

## E. Interrupts, time and events

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-E01 | Vsync IRQ and event dispatch | Open | P1 | M | Vsync events reach the pointer/Wimp-capable layer. |
| R200-E02 | Real-time clock, date and 5-byte time | Done | P0 | M | A software RTC (2026-01-01 base, 40-bit centisecond count at `0xC00`) is read/written by `OS_Word 14/15` with carry into the high byte, and `OS_Byte 161/162` read/write a 256-byte CMOS file at `0xD00` seeded with the *Configure defaults. The counter advances with the centisecond tick counter maintained by the IRQ handler; continuous ticking waits on the live interrupt path (D05). |
| R200-E03 | `OS_CallAfter` / ticker events | Open | P1 | M | Timed callbacks and ticker removal. |
| R200-E04 | Escape handling and `*ESC` behaviour | Partial (synthrom200: prompt abort done) | P1 | S | Escape make sets the pending flag (when enabled), `*ESC ON/OFF` controls it, and `OS_Byte` 124/125/126/229 plus `OS_ReadEscapeState` are wired. Escape in the supervisor prompt sets the escape condition through `OS_Byte 125` (which calls the installed escape handler in SVC mode), drops the line, starts a new line and reprints the prompt; verified on Arculator. Error-raising semantics remain. |

## F. Filing: FileSwitch, FileCore and ADFS

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-F01 | Adopt the real `OS_GBPB` reason/handle convention | Done | P0 | M | `R0`=reason, `R1`=handle/path; read reasons 3/4 with `R4`=offset; the FS dispatcher restores caller `r4`-`r10` at the handler jump and GBPB uses a return epilogue that preserves `r4`. Verified by the ResourceFS and ADFS bulk-read/GBPB tests. |
| R200-F02 | Catalogue-with-info | Done | P0 | M | `OS_GBPB` reason 1 returns load, exec, length, attributes, type and NUL-terminated name in word-aligned records. ARC-03 asserts the `!` directory and `!ARCOutlin` file records. |
| R200-F03 | FileCore write path | Partial | P0 | XL | WD1772 write-sector, old-map free-list first-fit allocation/free with fragment coalescing, map-sector checksums (documented 255-start downward fold), and directory entry add/remove with the directory check byte written as zero (ignored). `OS_File 1` saves `ceil(length/256)` **contiguous** sectors through the 0x3600 staging buffer (old-map files are contiguous; no multi-fragment old-map files; fragmented new-map is R200-F08). A single-entry write-through directory cache tags the 0x3800 buffer by base sector (0x9FF0 hit counter, 0x9FF8 valid, 0x9FFC base). Root-level names only. **Compaction**: documented old-map `CompactReq` &98 detection (total free >= requested but largest fragment < requested; ADFS errno 98 at 0xBE0; `OS_File 1` returns 98, distinct from errno-1 out-of-space); `OS_FSControl 5` returns R0 total free bytes + **R1 largest creatable object**; `adfs_map_stat`/`adfs_map_find`; **`*Compact`**/`adfs_map_compact` whole-disc compaction collecting free space by moving root-level regular files downward (sectors 0/1, 2-6, subdirectories fixed; totals preserved). A 300-byte save/read-back/delete across the sector boundary is validated on ARC-01/03; `synthrom-r200-adfs-compact`. |
| R200-F04 | ADFS save, delete and append | Partial (synthrom200: mount active + map read) | P0 | L | `OS_File 1` (multi-sector save) and `OS_File 6` (delete). synthrom200: `OS_File 7` append implemented (`adfs_append_pc`: writes at file offset oldlen within allocated sectors, updates directory length; no realloc beyond allocated capacity — documented limit), and the FileSwitch op table now binds ADFS FS 3 reasons 1/6/7/8/9/10/11 to `adfs_file_pc` (previously only reason 0 was bound, so write reasons never routed). End-to-end disc verification is currently blocked: the stock save probe also returns 0 on blank mkadfs images because the active-FS word `0x324` is 0 in the late boot — needs the FDC write path (I02) investigation. `OS_Find` write and `OS_BPut` ADFS writes remain. **synthrom200:** the mount table is now published and ADFS selected before the prompt (active FS 3), fixing the zero-active-FS blocker; `OS_FSControl 5` reads a `mkadfs` image map (`marker[5c8]=0x9f900`). Directory create/lookup (`OS_File 8/0`) still returns 0 on the blank image, so write/read end-to-end remains open. |
| R200-F05 | Directory create/delete/rename | Done | P0 | L | `OS_File 8`/`*CDir` create a 5-sector Hugo directory; `OS_File 9`/`11` write load/exec/date; `OS_File 10` applies the access bits; `OS_File 6`/`*Remove` free the sectors and clear the entry, refusing a non-empty directory by scanning its Hugo entries; `*Rename old new` rewrites the entry in place, preserves the ten access bits and refuses an existing destination name. The three commands accept paths, work on the directory that holds the object, and keep directories in name order; `programs.py` checks the resulting disc. Not done: `*Rename` between directories ("Bad rename"), and updating the name stored inside a renamed directory. Create -> info (type 2, length 1280) -> load/exec -> attributes -> rename -> delete -> gone is validated, and deleting the non-empty ARC-03 `!` directory is refused. |
| R200-F06 | Free-space map and disc information | Partial | P0 | M | The old-map free list is parsed; `OS_FSControl 5` returns total free bytes **and** largest creatable object; `*FREE`/`*MAP`/`*Ex` report the total, fragment count and first fragment (validated against ARC-01/03); **`*MAP` also emits a textual fragment list** (`S<hex> L<hex>` per free fragment, appended to `0x1CF0` and printed via `OS_WriteN`). `OS_GBPB 6` returns the current directory (`$`, owner privilege). |
| R200-F07 | Format | Open | P1 | M | `OS_FSControl 6`/`*Format` produces a mountable old-map image. |
| R200-F08 | New-map (E+/F) support | Open | P1 | L | New-map directories and free-space structures; old-map remains the default. |
| R200-F09 | Hard disc / IDE backend | Open | P1 | L | ADFS hard-disc geometry and partition handling. |
| R200-F10 | Wildcards, CSD and library paths | Partial (synthrom200: *DIR/*LIB + CSD-relative resolve) | P0 | M | `adfs_resolve` matches `#` (one character) and a trailing `*` (rest of the component); validated with `OS_File 0` on `!*` against ARC-01/03. The `@` (CSD) and `%` (library) path elements resolve via their stored sectors. **synthrom200:** `*DIR` and `*LIB` are now reached by the CLI (previously unreachable despite code existing), the missing command strings are emitted, and unprefixed paths start at the CSD (`0x1F90`) rather than always at the root. No-disc boot checks verify `DIR $`→CSD 2 and `LIB $`→LIBSEC 2. `File$Path`, named/relative path end-to-end (blocked by ADFS active-FS mount activation) and disc-backed tests remain. |
| R200-F11 | Metadata writes and timestamps | Partial | P0 | M | `OS_File 1/2/3/4/9/18`, load/exec/attributes and date stamps persist. |
| R200-F12 | Real RAMFS directory filesystem | Open | P1 | L | Replace the single-record RAMFILE toy with a directory FS. |
| R200-F13 | Real ResourceFS descriptors/messages/sprites | Partial | P1 | M | Standard resource descriptor format and message/sprite lookup. |
| R200-F14 | NetFS | Deferred | P2 | XL | Not required for RCF. |
| R200-F15 | FileSwitch completeness | Partial | P0 | L | Full path canonicalisation, FS switching, open-file table, `OS_Args` and error semantics. |

## G. CLI, shell and system variables

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-G01 | Full system variables and expansion | Partial | P0 | M | `File$Path`, `Run$Path`, `File$Dir`, `Boot$*`, macro expansion, `OS_ReadVarVal`/`SetVarVal`. |
| R200-G02 | Core command set (`*RUN` runs Absolute programs from ADFS) | Partial | P0 | L | `*DIR`, `*LIB`, `*RUN`, `*LOAD`, `*SAVE`, `*EXEC`, `*OPT`, `*CDir`, `*Remove`, `*Rename`, `*Info`, `*Ex`. |
| R200-G03 | `*FX`, `*KEY`, `*ALIAS`, `*SET` | Partial (synthrom200: *SET/*ERROR done) | P0 | M | synthrom200: `*SET name value` parses args, converts via `OS_ReadUnsigned`, stores via `OS_SetVarVal` (verified: marker `0x154`=42 after `*SET GTest 42`); `*ALIAS`/`*KEY` accepted no-ops; `*FX` parsing from D02. Persistence and real *KEY expansion remain. |
| R200-G04 | `*IF`/`*ELSE`/`*ENDIF`/`*ERROR` | Partial (synthrom200: *ERROR done) | P1 | M | synthrom200: `*ERROR` raises through the shared error path (raise count 0x1A08 increments, verified markers `0x15C`/`0x160`). `*IF`/`*ELSE`/`*ENDIF` remain. |
| R200-G05 | Command abbreviation and parsing | Partial (synthrom200: prefix abbreviation implemented) | P1 | M | synthrom200: module-command compare loop accepts a typed word end (NUL/space) as a prefix match (disassembly-verified); positive end-to-end verification is blocked because the module-list head `0x564` is 0 in this build (pre-existing A02 gap). Quoting/redirection remain. |
| R200-G06 | `*BASIC`, `*DESKTOP`, `*SHUT` | Open | P1 | M | Depends on the relevant modules (RDF). |

## H. Modules and desktop (RDF)

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-H01 | Wimp | Open (documented stub) | P2 | XL | Desktop starts, windows open/close/drag, redraw and task switching. synthrom200: stub only — no Wimp; ROOL 5.3 desktop code is 32-bit-only and cannot enter the 26-bit image (reconstruction-rules target rule). |
| R200-H02 | Font manager | Open (documented stub) | P2 | L | Outline/bitmap font selection and rendering. Stub only in synthrom200. |
| R200-H03 | SpriteExtend / SpriteUtils | Open (documented stub) | P2 | L | Sprite loading, plotting and scaling. Stub only in synthrom200. |
| R200-H04 | BASIC | Open (documented stub) | P2 | XL | BASIC interpreter runs simple programs. Stub only in synthrom200. |
| R200-H05 | Filer, TaskManager, Supervisor | Open (documented stub) | P2 | L | Desktop file management and task control. Stub only in synthrom200. |
| R200-H06 | ColourTrans, Draw, Hourglass | Open (documented stub) | P2 | L | Supporting desktop modules. Stub only in synthrom200. |
| R200-H07 | `!Boot`/`!Run` and desktop startup | Partial (synthrom200: minimal RDF slice) | P2 | L | synthrom200: `*DESKTOP` CLI command sets the desktop-mode flag at `0x16D0`, prints the "synthrom200 desktop shell (RDF stub)" banner via OS_WriteS, and the supervisor prompt reprints as `Desk> ` in desktop mode; verified by marker `0x150=1` in `make arculator`. CLI now skips a leading `*` so interactive `*cmd` reaches the matchers. Real `!Boot`/`!Run` and a Wimp desktop remain. |

## I. Hardware, packaging and validation

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-I01 | Keyboard/mouse hardware protocol | Partial (keyboard done) | P0 | M | Keyboard: the ROM runs the Archimedes keyboard protocol over the KART (HRST/RAK1/RAK2 handshake, two-byte key data with BACK/SACK) and uses the documented low-level key numbers; verified on Arculator by typing at the prompt. Mouse data (enable bit, `&3x` packets) and interrupt-driven input remain. |
| R200-I02 | FDC write/format model | Open | P0 | M | Write-sector, format-track and verify commands; image bytes match. |
| R200-I03 | Serial, podule and Econet | Deferred | P2 | L | Not required for RCF. |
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
3. **R200-F10 tail** — real CSD (`*DIR`), library (`*LIB`, `File$Path`). *(library `*LIB` + `%`→library done; `*DIR`/CSD + `File$Path` remain.)*
4. **R200-G02** — core CLI command set (`*CAT`, `*SAVE`, `*LOAD`, `*FREE`). *(`*CAT`, `*FREE`, `*SAVE`, `*LOAD`, `*RENAME`, `*Remove`, `*CDir`, `*Compact`, `*LIB` done; rest of set remains.)*
5. **R200-G01** — system variables and expansion.
6. **R200-B04/B05** — escape/interrupt state and `OS_ReadSysInfo`.
7. **R200-F11** — metadata writes/timestamps (partly covered by `OS_File 9/10/11`).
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
