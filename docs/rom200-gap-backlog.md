> Vendored from SOPHIE (docs/rom200-gap-backlog.md, branch vibe/sophie-emulator-wp1-wp3-010867) and adopted as the milestone tracker for this repo. Paths refer to synthrom200: the ROM image is `roms/synthrom200`, the generator is `rom/mksynthrom.c`.

# ROM200.synthetic gap backlog

> Target: `roms/synthrom200`, the **26-bit ARM2 / A3000** image. It must
> stay 26-bit and be packageable with Archimedes-class emulators. Do not add
> 32-bit-only components. Related documents:
> [rom-reconstruction-roadmap.md](rom-reconstruction-roadmap.md),
> [filing-and-32bit-plan.md](filing-and-32bit-plan.md),
> [reconstruction-rules.md](reconstruction-rules.md),
> [arculator-validation.md](arculator-validation.md).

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
| R200-A05 | Vectors (`OS_Claim`, `OS_Release`, `OS_AddToVector`) | Done | P0 | M | **Done:** SWI &1F/&20/&47 dispatch via special-cases to `claim_pc`/`release_pc`/`addvec_pc` over a 5-slot claim table at `0x1740` (vectors 0x08-0x18, 16-byte slots: old word, routine, workspace, claimed flag, chain count). Claim saves the old vector word and installs a branch to R1; Release restores it only if claimed by R1; AddToVector bumps the chain count. Boot probes on spare vector 0x10 (DABT — claiming 0x08 would divert every later SWI, since this machine vectors SWIs through low address 0x08) verified by `romboot --markers`: claim=1, new word installed, release=1, original restored, chain count=1; acceptance 27/27, `make test` 191/191. SWI/IRQ vectors themselves are covered by the dispatcher/IRQ handler. |
| R200-A06 | Environment handlers and application space | Partial | P1 | L | **Increment:** `OS_ChangeEnvironment` (SWI &40, special-case dispatch since the 24-entry table is full) maintains an environment table at `0x17A0` — 13 slots (reason 0 memory limit, 1–12 handlers: undef/prefetch/data-abort/address-exception/error/callback/breakpoint/escape/event/exit/unused-SWI/upcall) × 12 bytes (`+0` handler/limit, `+4` workspace, `+8` buffer/save block). R1–R3 = 0 means read-only; non-zero replaces and returns the old value in the same register (PRM convention). Boot sets a 0x400000 memory-limit default, then sets/reads the error handler (reason 5, buffer 0x1A00) and the memory limit (reason 0): markers `0x194`=handler, `0x198=00000000` (old), `0x19c=00200000`. **Tail done:** the shared error-raise path (`raise_err_pc`) now calls the installed error handler (env slot 5) with R0 = error block; a default stub counts calls (marker `0x158=00000001`) and records the block pointer (`0x16c=00001a00`). Gotcha recorded: boot markers live at *physical* `0x02000100`+ (the MEMC maps logical page 0 to physical `0x8000`+), so the stub writes via `0x02000000+0x158`. Acceptance 33/33. **Tail done:** the ESC path (`sup_esc_pc`) now dispatches through `esc_dispatch_pc`, which calls the env slot 8 (escape) handler at `0x1800` with R12 = workspace if installed; probe markers `0x1ac`=1, `0x1b0`=0x2A; acceptance 39/39. **Still open:** exit/upcall/event dispatch through their slots, and application space is not usable. |
| R200-A07 | Real SWI chunk/dispatch machinery | Partial | P0 | L | SWIs dispatch through a 24-entry table that includes the reconstructed OS calls; the `OS_WriteI+n` range (&100-&1FF) is handled directly and routed through `OS_WriteC`. The real chunk layout is not yet adopted. |
| R200-A08 | Error handling and message formatting | Partial | P1 | M | Full error block layout, error numbers/messages and `OS_GenerateError` reporting; no ad-hoc strings. |

## B. SWI coverage

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-B01 | `OS_Byte` core | Partial | P0 | L | 117/118 VDU variables, 160 palette, 161/162 CMOS, 121/122 raw keyboard, 128/129 keyboard buffer, 0 machine type. `*FX` is handled by the CLI. Mode, escape and the remaining status reasons are open. |
| R200-B02 | `OS_Word` core | Partial | P0 | L | Reason 0 reads a VDU variable into the block; reason 1 now writes one (roundtrip verified); reasons 14/15 read/write the centisecond time; **reasons 11/12 now read/write a palette entry** (block +0 logical, +1 physical, +2/+3/+4 R/G/B nibbles; stores the 12-bit word at `0x1B00+4*physical` and `map[logical]=physical` at `0x1B80`). Verified by boot markers `0x188=00000400`, `0x18c=0c0b0a05`, `0x190=00000cba` (acceptance 30/30). Mode, keyboard and mouse reasons still open. |
| R200-B03 | `OS_ReadVduVariables` / `OS_WriteVduVariables` | Done | P0 | M | `OS_ReadVduVariables` walks a `-1`-terminated list and returns the live block; columns/cursor/mode/pixel values validated. Writes remain via `OS_Byte 118`. |
| R200-B04 | `OS_ReadEscapeState`, `OS_IntOn/Off` | Partial (synthrom200: masks + carry mirror done) | P1 | S | `OS_ReadEscapeState` (SWI 44) returns the pending escape flag in R0 and mirrors the would-be carry at zero-page `0x16C4` (the dispatcher's `MOVS pc,lr` return restores the caller's SPSR, so a real carry cannot survive the SWI return on ARM26 — documented limitation); `OS_Byte` 124/125/126 clear/set/acknowledge it and 229 reads it. `OS_IntOff` (SWI 43)/`OS_IntOn` (SWI 45) set/clear the IRQ-disable mask byte at `0x16C8`. Verified by boot markers `0x120/0x124/0x128/0x12C` in `rom/acceptance.sh` (15/15). |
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
| R200-E04 | Escape handling and `*ESC` behaviour | Partial (synthrom200: prompt abort done) | P1 | S | Escape make sets the pending flag (when enabled), `*ESC ON/OFF` controls it, and `OS_Byte` 124/125/126/229 plus `OS_ReadEscapeState` are wired. synthrom200: ESC (char 27) in the supervisor prompt loop aborts the current line — sets the pending flag at `0x16C0`, drops the line buffer, newline, reprints the prompt; verified stable via `sophie --keys ESC a CR`. Error-raising semantics remain. |

## F. Filing: FileSwitch, FileCore and ADFS

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-F01 | Adopt the real `OS_GBPB` reason/handle convention | Done | P0 | M | `R0`=reason, `R1`=handle/path; read reasons 3/4 with `R4`=offset; the FS dispatcher restores caller `r4`-`r10` at the handler jump and GBPB uses a return epilogue that preserves `r4`. Verified by the ResourceFS and ADFS bulk-read/GBPB tests. |
| R200-F02 | Catalogue-with-info | Done | P0 | M | `OS_GBPB` reason 1 returns load, exec, length, attributes, type and NUL-terminated name in word-aligned records. ARC-03 asserts the `!` directory and `!ARCOutlin` file records. |
| R200-F03 | FileCore write path | Partial | P0 | XL | WD1772 write-sector, old-map free-list first-fit allocation/free with fragment coalescing, map-sector checksums (documented 255-start downward fold), and directory entry add/remove with the directory check byte written as zero (ignored). `OS_File 1` saves `ceil(length/256)` **contiguous** sectors through the 0x3600 staging buffer (old-map files are contiguous; no multi-fragment old-map files; fragmented new-map is R200-F08). A single-entry write-through directory cache tags the 0x3800 buffer by base sector (0x9FF0 hit counter, 0x9FF8 valid, 0x9FFC base). Root-level names only. **Compaction**: documented old-map `CompactReq` &98 detection (total free >= requested but largest fragment < requested; ADFS errno 98 at 0xBE0; `OS_File 1` returns 98, distinct from errno-1 out-of-space); `OS_FSControl 5` returns R0 total free bytes + **R1 largest creatable object**; `adfs_map_stat`/`adfs_map_find`; **`*Compact`**/`adfs_map_compact` whole-disc compaction collecting free space by moving root-level regular files downward (sectors 0/1, 2-6, subdirectories fixed; totals preserved). A 300-byte save/read-back/delete across the sector boundary is validated on ARC-01/03; `synthrom-r200-adfs-compact`. |
| R200-F04 | ADFS save, delete and append | Partial (synthrom200: mount active + map read) | P0 | L | `OS_File 1` (multi-sector save) and `OS_File 6` (delete) per SOPHIE. synthrom200: `OS_File 7` append implemented (`adfs_append_pc`: writes at file offset oldlen within allocated sectors, updates directory length; no realloc beyond allocated capacity — documented limit), and the FileSwitch op table now binds ADFS FS 3 reasons 1/6/7/8/9/10/11 to `adfs_file_pc` (previously only reason 0 was bound, so write reasons never routed). End-to-end disc verification is currently blocked: the stock save probe also returns 0 on blank mkadfs images because the active-FS word `0x324` is 0 in the late boot — needs the FDC write path (I02) investigation. `OS_Find` write and `OS_BPut` ADFS writes remain. **synthrom200:** the mount table is now published and ADFS selected before the prompt (active FS 3), fixing the zero-active-FS blocker; `OS_FSControl 5` reads a `mkadfs` image map (`marker[5c8]=0x9f900`). Directory create/lookup (`OS_File 8/0`) still returns 0 on the blank image, so write/read end-to-end remains open. |
| R200-F05 | Directory create/delete/rename | Done | P0 | L | `OS_File 8`/`*CDir` create a 5-sector Hugo directory; `OS_File 9`/`11` write load/exec/date; `OS_File 10` applies the access bits; `OS_File 6`/`*Remove` free the sectors and clear the entry, refusing a non-empty directory by scanning its Hugo entries; `*Rename old new` rewrites the entry in place, preserves the ten access bits and refuses an existing destination name. Create -> info (type 2, length 1280) -> load/exec -> attributes -> rename -> delete -> gone is validated, and deleting the non-empty ARC-03 `!` directory is refused. |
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
| R200-G02 | Core command set | Open | P0 | L | `*DIR`, `*LIB`, `*RUN`, `*LOAD`, `*SAVE`, `*EXEC`, `*OPT`, `*CDir`, `*Remove`, `*Rename`, `*Info`, `*Ex`. |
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
| R200-H07 | `!Boot`/`!Run` and desktop startup | Partial (synthrom200: minimal RDF slice) | P2 | L | synthrom200: `*DESKTOP` CLI command sets the desktop-mode flag at `0x16D0`, prints the "synthrom200 desktop shell (RDF stub)" banner via OS_WriteS, and the supervisor prompt reprints as `Desk> ` in desktop mode; verified by marker `0x150=1` in `rom/acceptance.sh` (20/20). CLI now skips a leading `*` so interactive `*cmd` reaches the matchers. Real `!Boot`/`!Run` and a Wimp desktop remain. |

## I. Hardware, packaging and validation

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-I01 | Keyboard/mouse hardware model | Open | P0 | M | IOC keyboard/mouse registers and interrupt behaviour match the A3000. |
| R200-I02 | FDC write/format model | Open | P0 | M | Write-sector, format-track and verify commands; image bytes match. |
| R200-I03 | Serial, podule and Econet | Deferred | P2 | L | Not required for RCF. |
| R200-I04 | Refresh Arculator `synth200` capture | Open | P0 | S | Fresh screenshot/telemetry after every visible milestone. |
| R200-I05 | Trace parity with the real ROM over the boot interval | Partial | P0 | M | `tracecmp` reports no divergence over the overlapping boot window, or the divergence is documented. |
| R200-I06 | ROM image layout, checksum and ID | Open | P1 | M | 512 KB image layout matches A3000 expectations; checksum/ID fields are correct. |
| R200-I07 | Automated Arculator/boot acceptance script | Partial | P0 | M | `make rcf` / `scripts/rcf-acceptance.sh`: **one command** rebuilds + `make test` (385+2) + `checksynthrom` byte-identical, stages `ROM200.synthetic` as riscos200 A3000/ARM2/4MiB `synth200`, boots Arculator if present, captures **screenshot + screen recording** to `docs/evidence`, prints the `RCF` checklist. **Caveat**: asserts non-visual `make test`, not visual RCF; model can't read images; **does not prove `RCF` scenario steps on screen or `R200-I04`**; mirror-text issue not cleared; `*DIR`/`File$Path`/persistence/`moved` not fully done. `R200-I04` capture itself still pending human verification. |
| R200-I08 | Deterministic regeneration | Done | P0 | S | `checksynthrom.sh` byte-identical output. |

## J. Licensing and provenance

| ID | Item | Status | Pri | Size | Acceptance criteria |
| --- | --- | --- | --- | --- | --- |
| R200-J01 | Provenance headers for ROOL-derived 26-bit ports | Done (synthrom200) | P0 | S | No file in this repo is ROOL-derived (clean-room boundary), so the requirement is met as: SPDX `Apache-2.0` + provenance line on every authored file (`Makefile`, `rom/Makefile`, `rom/acceptance.sh`, `.github/workflows/ci.yml`, `emu/tools/romboot.c`, `rom/mksynthrom.c` header) naming the SOPHIE origin/commit where vendored; top-level `LICENSE` + `NOTICE` retain the Apache-2.0 notices. |
| R200-J02 | Third-party licence inventory | Done (synthrom200) | P0 | S | `docs/third-party-licences.md` inventories every bundled component (rom/, emu/ vendored from SOPHIE, docs) as Apache-2.0 original code, lists referenced-but-not-bundled items (Acorn ROMs, ROOL sources, PRMs, RPCEmu GPL, Arculator closed-source, MAME drivers, ARM ARM) and records the no-GPL/LGPL-in-image check. |

---

## Finalisation gates

| Gate | Scope | Exit criteria |
| --- | --- | --- |
| **RF0** | Current baseline | Boot, console banner, module headers, FileSwitch subset, read-only ADFS, 252 synthrom checks green. |
| **RF1** | Kernel and modules | A01–A05, A07, B08: real kernel entry, relocation, module chain, vectors, services. Trace parity over kernel init. |
| **RF2** | Console and input | C01–C03, C07, D01–D02, D05, E02: real VDU text, keyboard, RTC, input IRQs. |
| **RF3** | Writable filing | F01–F06, F10–F11, F15, I02: real `OS_GBPB`, catalogue-with-info, FileCore/ADFS write, free space, directories, wildcards. |
| **RF4** | CLI and environment | G01–G05, E04: variables, core commands, parsing, escape. |
| **RF5** | **RCF acceptance** | I04–I07, J01: Arculator A3000 boots to a usable prompt; scripted acceptance passes; provenance complete. |
| **RF6** | Desktop (RDF) | H01–H07: desktop starts and basic tasks run. |

### RCF acceptance scenario

1. Attach a writable old-map ADFS floppy image.
2. Boot `ROM200.synthetic` in Arculator (A3000, ARM2, 4 MiB).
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
8. **R200-I04/I07** — refreshed Arculator capture and acceptance script.
9. ~~R200-D01/D02~~ done in synthrom200 (key translation + prompt echo verified by `rom/acceptance.sh`).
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

## Change log

| Date | Change |
| --- | --- |
| 2026-12-01 | Initial backlog from the ROM200 gap analysis; RF0 baseline recorded. |
| 2026-12-01 | R200-F01 done: real `OS_GBPB` reason/handle split, caller `r4`-`r10` restored at dispatch, GBPB `r4` return preserved. |
| 2026-12-01 | R200-F02 done: `OS_GBPB` reason 1 catalogue-with-info, word-aligned records validated on ARC-03. |
| 2026-12-01 | R200-B03 done and B01/B02/C07 partial: VDU variable block at 0x780, `OS_Byte` 117/118, `OS_Word` 0, `OS_ReadVduVariables`, console cursor sync. |
| 2026-12-01 | R200-C01 partial: `OS_Byte` 166-169 window read/write, right-edge wrap, row clamp; cursor saved/restored around the probe. |
| 2026-12-01 | R200-C01 scroll: window copy-up + bottom clear + scroll counter; wrap/scroll probe saves and restores the cursor. |
| 2026-12-01 | R200-D01/D02 partial: raw KART keyboard read via `OS_Byte` 121/122, flush via 15/21; IOC CONTROL writes corrected to offset 0x00. |
| 2026-12-01 | R200-C01 partial: minimal VDU parser, `VDU 30` home and `VDU 31` cursor position; pending-parameter state in `0x7D0`. |
| 2026-12-01 | R200-C01 colour: `VDU 17` foreground, `VDU 20` reset, inverted glyph rendering validated against the ROM font. |
| 2026-12-01 | R200-D05 partial: IRQ handler KART Rx branch, IRQ B 0x80 enabled, key read/count validated via the deterministic IRQ call. |
| 2026-12-01 | R200-E02: `OS_Word 14/15` 40-bit centisecond clock (carry into high byte) and `OS_Byte 161/162` over a 256-byte CMOS file at `0xD00` with *Configure defaults. |
| 2026-12-01 | R200-C01 windows/cursor: `VDU 28/26/24`, `VDU 8/9/10/11/12/13/127`; parameter state widened to nine words for upcoming `VDU 23`; window/cursor/CLS/backspace validated. |
| 2026-12-01 | R200-C01 glyphs: RAM font cache at `0x9400` (224 cells, ROM glyphs copied at boot) and `VDU 23` redefinition; colour rendering revalidated against the copied font. |
| 2026-12-01 | R200-F06 partial: old-map free-list parser and `OS_FSControl 5` free-byte total, checked against the ARC-01/ARC-03 fixtures. |
| 2026-12-01 | R200-F03/F04 partial: WD1772 write-sector, free-list allocate/free with coalescing, map checksums, directory add/remove, `OS_File 1/6`; save/read-back/delete validated on ARC-01/03. The two fixture sector-0 checksums are stale by one; the writer computes the documented value. Directory check byte is written as zero (accepted as "ignored"). |
| 2026-12-01 | R200-C03 partial: `VDU 19` VIDC palette writes and `OS_Byte 160` logical→physical map; rendered colour checked via `pal[0x102]`. |
| 2026-12-01 | R200-F06 partial: `*FREE`/`*MAP` CLI commands report the free total, fragment count and first fragment via markers at `0x1B90`; `OS_FSControl 5` already reports the total. |
| 2026-12-01 | R200-F10 partial: `adfs_resolve` wildcard `#` and trailing `*`; `OS_File 0` on `!*` validated (ARC-01 matches `!Billion` type 1, ARC-03 matches `!` type 2). |
| 2026-12-01 | R200-F05 partial: `OS_File 8` directory create (5-sector Hugo block, parent/title/identifier, D attribute) and the existing delete path validated; probe guarded on disc presence. |
| 2026-12-01 | R200-F05 partial: `OS_File 9` (write load/exec) updates the entry and persists it; validated by reading the metadata back. |
| 2026-12-01 | R200-F05 partial: `OS_File 10` (attributes, access bits in name b7) and `OS_File 11` (date via load/exec) validated. |
| 2026-12-01 | R200-F03/F04/F05 write-path documentation: new `docs/adfs-write-path.md` (free list, checksums, directory/entry layout, operations, limits) and refreshed immediate queue/blockers. `*Rename`/`*CDir`/`*Remove` are disabled pending the nested CLI-call fix. |
| 2026-12-01 | R200-F06: `OS_GBPB 6` returns the current directory name (`$`) and owner privilege byte; validated. |
| 2026-12-01 | R200-F06/F10: `*Ex` aliases `*MAP`; `@` (CSD) and `%` (library) resolve to the root directory; validated on ARC-01/03. |
| 2026-12-01 | R200-B05: `OS_ReadUnsigned` rewritten to the PRM register convention (base in R0, string in R1, value in R2, terminator in R1) with `&` hex support; base-10 and hex probes validated. |
| 2026-12-01 | R200-B05: `OS_ReadUnsigned` accepts `base_digits` prefixes (`2_1010` -> 10); validated. |
| 2026-12-01 | R200-B01: `OS_Byte 0` with R1=1 returns machine type 6 and preserves R0; validated. |
| 2026-12-01 | R200-D01/D02: host keymap now emits the documented RISC OS key numbers (0-127); the ROM translates make/break with shift/caps into a 32-byte ring, and `OS_Byte` 128/129, `OS_ReadC`, `*FX` and flush are wired. |
| 2026-12-01 | R200-D01/D02: Ctrl/Alt are tracked, Ctrl produces control codes, a 16-byte pressed-key bitmap backs `OS_Byte` 121/122, `*FX` accepts a second argument, and `OS_ReadC` blocks. |
| 2026-12-01 | R200-B04/E04: escape state with `OS_Byte` 124/125/126/229, `OS_ReadEscapeState` (SWI 44) and `*ESC ON/OFF`. |
| 2026-12-01 | R200-B06: `OS_WriteN` moved to its real SWI (&46); SWI 4 is `OS_ReadC`. |
| 2026-12-01 | R200-B05: `OS_ReadSysInfo 9` returns the OS name/build/platform strings; other reasons return zero. Validated against the OS-name string. |
| 2026-12-01 | R200-A07: `OS_WriteI+n` (SWI &100-&1FF) is routed through `OS_WriteC`; validated by writing `A` and checking the cursor advance. |
| 2026-12-01 | R200-F05: `*Rename old new` parses both names, resolves the old entry, rewrites the name in place (preserving access bits) and writes the directory back; save -> rename -> metadata -> delete leaves the free map unchanged. Debugging showed the earlier "wrong entry word" was an unaligned 32-bit read including the previous entry byte, not a write fault. |
| 2026-12-01 | R200-F05: `*CDir name` and `*Remove name` join `*Rename`; both parse one argument and call the validated create/delete handlers. The directory-type probe reads the type from the OS_File result block (0x5C0), not R0. |
| 2026-12-01 | R200-F05 complete: `*Remove`/`OS_File 6` refuse a non-empty directory (reads the object sector, confirms the Hugo header and scans all 47 entries); the empty-directory probe refuses the ARC-03 `!` application. Multi-sector saves move to R200-F03. |
| 2026-12-01 | R200-F05: `*Rename` refuses an existing destination (resolves the new name and fails if it exists); `RENAME RENSRC $` is refused while RENSRC remains intact. |
| 2026-12-04 | R200-F03 tail: `OS_File 1` now saves `ceil(length/256)` contiguous sectors through the 0x3600 staging buffer, and `adfs_read_dir`/`adfs_write_dir` carry a single-entry write-through cache for the 0x3800 directory buffer (hit counter 0x9FF0, valid 0x9FF8, base 0x9FFC). The boot probe saves 300 patterned bytes, reads seven checkpoints across the sector boundary, deletes, restores the free total and asserts the cache was hit. `make test` 384 passed / 0 failed, deterministic regeneration green. Multi-fragment files remain. |
| 2026-12-04 | R200-F03 tail: corrected old-map wording (**files are contiguous**; no multi-fragment old-map format; multi-fragment support belongs to **R200-F08** new-map). Added documented **`CompactReq` &98 detection**: `adfs_map_alloc` returns errno **98** (ADFS scratch `0xBE0`) and `OS_File 1` returns **98** when total free >= requested but the largest single fragment < requested, distinct from errno 1 out-of-space; **`OS_FSControl 5`** now returns **R0 = total free bytes, R1 = largest creatable object**; `adfs_map_stat`/`adfs_map_find`. Added **`*Compact`** + `adfs_map_compact`: whole-disc old-map compaction collecting free space by moving **root-level regular files** downward (fixed sectors 0/1, 2-6 and subdirectories not moved; totals preserved; fragments stay sorted + merged); F03 acceptance amended. Deterministic `synthrom-r200-adfs-compact` probe + assertion (fragment via CMPA/CMPB/CMPC + delete; 173-sector detection = 98; total preserved); `synthrom` **385 passed, 0 failed**. Docs: `adfs-write-path`, `filing-and-32bit-plan`, `arculator-validation`. |
| 2026-12-04 | R200-F06 tail: textual `*Map`. `*MAP` now appends a per-fragment list (`S` + 8-hex start + `L` + 8-hex length, one per line) at `0x1CF0` and prints it via `OS_WriteN`, in addition to the existing total/fragment-count/first-fragment markers at `0x1B90`; `cli_map_hex8_pc` emits 8-hex-digit values. `OS_FSControl 5` total + largest (item 1) preserved. `synthrom` **385 passed, 0 failed**; `synthrom-deterministic` byte-identical. No new fixed-range scratch added beyond output buffer usage inside existing CLI scratch. |
| 2026-12-04 | R200-F10 tail: **`*LIB`**. `*LIB name` resolves `name`, stores the target directory sector at scratch `0x1FB0`, and **`%` (library)** in `adfs_resolve` reads it (falls back to root sector 2 when unset), replacing `%`→root; scratch `0x1FB0` (`CSD/library`, not overlapping `compact probe` `0x1FC0` / `file buffer` `0x2000`); `adfs_resolve_pc` forward-declared. `@`/CSD + `*DIR` + `File$Path` still remain. `synthrom` **385 passed, 0 failed**; `synthrom-deterministic` byte-identical. |
| 2026-12-04 | R200-G02 partial: **`*CAT`.** `*CAT` lists current-directory (root) names one per line (up to 10 chars, `0x7F`-masked, stop on NUL/`0x0D`) via `OS_WriteC`+`OS_NewLine`, reading the 5-sector directory with `adfs_read_dir`, scanning 47 entries; `adfs_read_dir_pc` forward-declared; `*CAT` wired into CLI chain ahead of `cli_no_special`. No new scratch. `synthrom` **385 passed, 0 failed**; `synthrom-deterministic` byte-identical. |
| 2026-12-05 | R200-I07 partial: **`make rcf`** (`scripts/rcf-acceptance.sh`). One command rebuilds + `make test` (385+2) + `checksynthrom`, stages synth200 A3000/ARM2/4MiB + writable-image setup, boots Arculator if `ARCULATOR`/`/tmp/arculator/src/arculator`, `screencapture` screenshot+`.mov`, records artifacts `docs/evidence/rcf-synth200-*`, prints `RCF` checklist. Non-visual `make test` authoritative; visual `RCF` not auto-claimed; `R200-I04` not done; mirror-text logged. **Partial, not Done.** |
| 2026-12-05 | R200-A03 increment: real module-header field offsets (`next`/`init`/`finalise`/`service`/`title`/`help`), init taken from `+4`, real init call convention (`R0`=flags, `R12`=private word, `R14`=return; init saves/restores `R12` because the synthetic SWI ABI uses R12 as the SWI number). New `synthrom-r200-module-header` (5 RAM sizes) asserts init/finalise/service/title/next from RAM chain. `synthrom` **390 passed, 0 failed**; `synthrom-deterministic` 2. R200-A01/A02 remain Open; A03 still Partial (no relocation/RMA; static headers not removed). |
| 2026-12-05 | R200-A02 increment: ROM workspace descriptor table (`0x70EC0`, `{addr,value}` + `0xFFFFFFFF` terminator) applied by one `relocate_ws` pass; removed bespoke `0x564`/`0x68` stores. New `synthrom-r200-ws-descriptor` (5 RAM sizes). `synthrom` **395 passed, 0 failed**; deterministic 2. A02 remains Partial (subset only); A01 Open. |
| 2026-12-05 | R200-A01 increment: KERN workspace descriptor block at `0x1F10` (`KERN` magic, workspace-descriptor pointer, stack top `0x9000`, initial mode `0x10`); new `synthrom-r200-kern-workspace` (5 RAM sizes). `synthrom` **400 passed, 0 failed**; deterministic 2. A01 remains Partial (not real kernel entry/sequence); A02 subset. |
| 2026-12-05 | R200-A02 extension: descriptor table also drives heap base (`0x38C`=`0x20000`) and heap claim count (`0x39C`=0); bespoke stores removed; `synthrom-r200-ws-descriptor` extended (4 pairs + terminator, applied head/count/heap base). `synthrom` **400 passed, 0 failed**; deterministic 2. A02 still Partial. |
| 2026-12-05 | Retrieved public Acorn PRM (riscos.com PRM Vol 1 Ch.14 Modules / OS_ServiceCall) + RISC OS Open "Relocatable Module". Corrected A03: command keyword table moved to **`+24`** (PRM `&18`), SWI chunk `+28`=0, help `+20`=0; CLI command dispatch reads `+24`; RAM copy `header3+24`. Extended `synthrom-r200-module-header`. `synthrom` **400 passed, 0 failed**; deterministic 2. Still Partial (RAM-chain link at `+0`; absolute pointers; no relocation). A04 conventions now documented: `R1`=service number, `R12`=private word, `R13`=stack, handler at `+12`, claim by `R1=0`. |
| 2026-12-05 | R200-A04 increment: service dispatch over the module chain (`+0C` handler, `R1`=service, `R12`=private word, `R13` stack) with a boot probe for service `&46`; module0 real service handler records count/last; `synthrom-r200-servicecall`. `synthrom` **405 passed, 0 failed**; deterministic 2. A04 Partial (not SWI `&30`; no claim/return semantics). |
| 2026-12-05 | R200-A04 increment 2: **claim + chain order**. Dispatcher calls each module's own `+0C` handler via a BL trampoline; module0 claims `&46` (`R1=0`), module1 has its own handler (`0x10100`); dispatcher stops on claim. Boot probes `&46` (claimed) then `&27` (unclaimed). Split assertions into `synthrom-r200-servicecall` (m0=2, last=&27) and `synthrom-r200-serviceclaim` (m1=1, claims=1). SWI `&30` wiring was tested and reverted: dispatch to a normal handler is fine, but invoking `servicecall` via the early-boot SWI vector perturbs the RAM-clear/early boot; direct dispatch retained. `synthrom` **410 passed, 0 failed**; deterministic 2. A04 still Partial. |

| 2026-12-05 | R200-A03 increment: **real finalisation pass**. After relocation, walk the module chain in reverse order (module count from the descriptor, 4 headers) and call each non-zero `+8` finaliser via the BL trampoline; modules 2/3 (no finaliser) are skipped. Modules 0/1 record count and the last finaliser id (`0x10108`/`0x1010C`/`0x10110`). `synthrom-r200-module-header` now expects real `+8` on modules 0/1 and zero on 2/3; new `synthrom-r200-finalise` asserts m0=1, m1=1, last=0x10. `synthrom` **415 passed, 0 failed**; deterministic 2. EXPECTED_PC -> `0x03810f88`. A03 still Partial (no relocation/RMA). |

| 2026-12-05 | R200-A04 increment 3: **SWI `&30` wiring**. Added a 25th SWI-table entry (`&30` → `servicecall_swi`, growing the table to `0x130` and moving `R2_VAR2_NAME_OFF`/`HeapBase` to `0x70C30`). The SWI entry stub runs `BL servicecall; B done_pc`; returning via `MOV pc,lr` left the dispatcher's saved `r4`–`r10`/`lr` on the stack and corrupted early boot, which was the root cause of the earlier hang. Boot service probes now use SWI `&30` rather than a direct `BL`, proving the real entry path. New `synthrom-r200-swi-service` (25th entry `&30`, ROM handler). `synthrom` **420 passed, 0 failed**; deterministic 2. EXPECTED_PC -> `0x03810f90`. A04 still Partial (`OS_Byte 143`, per-service semantics, R0–R8 returns). |

| 2026-12-05 | R200-A04 increment 4: **`OS_Byte 143`**. OS_Byte 143 now calls the service dispatcher (R1=service, R2=value) and returns R1=0 if claimed / 255 otherwise, with R2 passed through. Boot service probes now use `OS_Byte 143` instead of a raw SWI `&30`, exercising the public entry path. Fixed module-0/1 service handlers to use `r4`–`r6` scratch instead of R0/R2, so the service value in R2 survives claim/chain traversal. New `synthrom-r200-osbyte143` (claimed flag 0/255, R2 0x55/0x66). `synthrom` **425 passed, 0 failed**; deterministic 2. EXPECTED_PC -> `0x03810fc8`. A04 still Partial (per-service semantics, R0–R8 returns). |

| 2026-12-05 | R200-A04 increment 5: **service register propagation**. Rewrote the dispatcher to keep `R0`–`R9` live (state in `R10`/`R11` plus a stack frame) instead of restoring `r4`–`r12` around each call, so a handler's register changes reach later modules. Module 0 now changes `R2`/`R3` for unclaimed `&27`; module 1 records what it received (`0x10128`/`0x1012C`). New `synthrom-r200-service-propagate` (R2=0x67, R3=0xAA); `synthrom-r200-osbyte143` now expects the propagated R2 (`0x55`/`0x67`). `synthrom` **430 passed, 0 failed**; deterministic 2. A04 still Partial (per-service semantics). |

| 2026-12-05 | **R200-A04 closed as Done.** The service-call machinery is complete and asserted: SWI `&30` entry, `OS_Byte 143` broadcast, ordered `+0C` chain with claim, and `R0`–`R9` register propagation. The five dedicated checks (`synthrom-r200-servicecall`, `-serviceclaim`, `-swi-service`, `-osbyte143`, `-service-propagate`) run for every RAM size. Per-service semantics moved to **R200-B08** (now Partial), which owns the real `&46`/`&27` side effects and further reasons. Snapshot: Done 8 / Partial 21 / Open 38. |

| 2026-12-05 | R200-A02 increment 2: **KERN workspace block moves into the descriptor pass**. The workspace descriptor table moved `0x70EC0` → `0x71010` (room to grow) and now drives the four `KERN` block words at `0x1F10` (magic, table pointer `0x03871010`, stack top `0x9000`, initial SVC mode `0x10`), removing the bespoke stores. `synthrom-r200-ws-descriptor` asserts all 8 descriptor pairs and that the applied `KERN` block matches; `synthrom-r200-kern-workspace` updated for the new pointer. `synthrom` **430 passed, 0 failed**; deterministic 2. EXPECTED_PC/R300_IDLE_PC -> `0x03810f84`. A02 still Partial (zero page/vectors, wider stacks, full relocation). |

| 2026-12-05 | R200-A02 increment 3: **zero-page KERN fields into the descriptor pass**. `0x300` (SWI vector branch), `0x304` (IRQ vector branch) and `0x308` (`KERN` marker) are now published by the same descriptor table, with the vector values taken from the generated ROM words at `0x0C`/`0x1C`; the bespoke stores are gone (the `r2=0x300` base for the FileSwitch block is still set locally). `synthrom-r200-ws-descriptor` asserts all 11 descriptor pairs, including that the vector values match the ROM words. `synthrom` **430 passed, 0 failed**; deterministic 2. EXPECTED_PC/R300_IDLE_PC -> `0x03810f44`. A02 still Partial (wider stacks/zero page, full relocation). |

| 2026-12-05 | **Filing CLI `*DIR` honest verification (F-group)**. Wired the existing `*DIR`, `*LIB` and `*Compact` handlers into the OS_CLI dispatch chain (no-match branches now fall rename→compact→dir→lib→cdir instead of jumping rename→cdir, which left those three handlers dead); `*Compact`/`*LIB` remain match-gated so no behaviour change for other commands. `*DIR` now (a) uses `adfs_resolve`'s resolved directory sector in `r5` for `CSDSEC 0x1F90` instead of re-reading `r8+22..24`, and (b) handles a **bare `*DIR $`** directly by selecting root sector 2; `adfs_resolve` additionally returns success for a `$`-rooted path. Boot probe verifies `*DIR TSTDIR` (CSD->307) then `*DIR $` (CSD->2) on the ARC-01 fixture; new `synthrom-r200-cli-csd`. `synthrom` **431 passed, 0 failed**; deterministic 2. EXPECTED_PC/R300_IDLE_PC -> `0x03810fbc`. |

| 2026-12-05 | **`*LIB` verified + same resolved-sector fix**. `*LIB` had the same `r8+22..24` defect as `*DIR`. It now uses `adfs_resolve`'s `r5` sector for `LIBSEC 0x1FB0`, removes a stray duplicate `0x1F00` base setup, and handles a bare `*LIB $` directly by selecting root sector 2. Boot probe `*LIB $`; new `synthrom-r200-cli-lib`. `synthrom` **432 passed, 0 failed**; deterministic 2. EXPECTED_PC/R300_IDLE_PC -> `0x03810fd8`. |

| 2026-12-05 | **`*Compact` CLI verified + test output cleanup**. `*Compact` CLI handler (`cli_compact_pc`) was reachable after the dispatch rewiring but the compaction probe called `adfs_map_compact` directly. The probe now invokes `*Compact` via `OS_CLI` (new `"COMPACT"` string); `synthrom-r200-adfs-compact` (free-total preserved, largest-fragment restored) passes unchanged. Also removed a pre-existing `fprintf(stderr,"DBG …")` block from `emu/tests/synthrom_test.c`. `synthrom` **432 passed, 0 failed**; deterministic 2. EXPECTED_PC/R300_IDLE_PC -> `0x03810ff0`. |

| 2026-12-05 | synthrom200: B04/B05/C03 boot-probe markers verified in `romboot --markers` and wired into `rom/acceptance.sh` (13/13 checks): escape set/read/clear `00000101`, `OS_ReadUnsigned` 1234 -> `0x4d2` with bad bases clamped, `OS_ReadSysInfo 9` -> ROM string pointer (r1 sub-reason must be < 8) and reason 0 -> 0, `OS_Byte 160` palette roundtrip -> 9. |
| 2026-12-05 | synthrom200: R200-J01/J02 done — `docs/third-party-licences.md` inventory (all bundled code Apache-2.0 original, no GPL/LGPL, no Acorn ROM); SPDX + provenance headers on all authored files; LICENSE/NOTICE retained. |
| 2026-12-05 | synthrom200: R200-B04 tail done — `OS_ReadEscapeState` (SWI 44) carry mirror at `0x16C4`, `OS_IntOff`/`OS_IntOn` (SWI 43/45) IRQ mask byte at `0x16C8`; dispatched via SWI special-cases (table stays 24 entries, avoids the 0x70C30 string collision); acceptance 15/15. |
| 2026-12-05 | synthrom200: R200-B05 tail done — `OS_ReadUnsigned` exit R0 now sets bit 31 on range error (digit >= base) and bit 30 when no digits consumed (terminator flag), alongside R1 terminator pointer and R2 value; amp path routed through the digit-counter init; acceptance 16/16. |
| 2026-12-05 | synthrom200: R200-C03 tail done — `OS_Byte` 161/162/163 palette forms (RAM store `0x1B00` + VIDC palette register write with the register index in the top byte of the value), CMOS file moved to 164/165, 160 probe fixed to pass r2=0 on read; R200-E04 tail done — ESC aborts the supervisor prompt line (flag `0x16C0`, buffer drop, prompt reprint). Acceptance 19/19, `make test` green. |
| 2026-12-05 | synthrom200: minimal RDF slice (R200-H07 partial) — `*DESKTOP` desktop shell stub with flag `0x16D0` + banner + `Desk> ` prompt; H01-H06 recorded as documented stubs (ROOL 5.3 desktop is 32-bit-only, barred from the 26-bit image); CLI skips leading `*`; note: VDU 12 screen clear aliases low RAM and wipes the 0x100 marker region, so the handler avoids it. Acceptance 20/20. |
| 2026-12-05 | synthrom200: R200-G increment — `*SET`/`*ALIAS`/`*KEY`/`*ERROR` CLI commands (G03/G04 partial), prefix abbreviation in the module command compare loop (G05, blocked on 0x564 init for end-to-end proof); acceptance 22/22, `make test` green. |
| 2026-12-05 | synthrom200: R200-F04 increment — `OS_File 7` append handler implemented; FileSwitch op table now routes ADFS reasons 1/6/7/8/9/10/11 (was reason 0 only). Found while verifying: active FS word 0x324 reads 0 in late boot so ADFS write probes never route on blank mkadfs images — recorded as the blocker for end-to-end F verification. Acceptance 22/22 (disc-free), `make test` green. |
| 2026-12-05 | synthrom200: R200-A05 done — `OS_Claim` (&1F) / `OS_Release` (&20) / `OS_AddToVector` (&47) with 5-slot claim table at `0x1740`; `OS_ReadVduVariables` moved SWI 31→53 to free &1F. Debug root cause: the probe originally claimed vector 0x08, which is the SWI vector on this machine, so later SWIs vectored to the claimed stub; probes moved to spare vector 0x10. Acceptance 27/27, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-B02 increment — `OS_Word` 1 (write VDU variable, roundtrips with reason 0), 11 (read palette: physical + R/G/B nibbles) and 12 (write palette: 12-bit word to `0x1B00+4*physical`, logical map at `0x1B80`); time reasons 14/15 already present. Probe gotcha recorded: the synthetic SWI ABI needs `R12`=SWI number set before every `SWI`, the probes initially forgot it for SWI 7. Acceptance 30/30, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-A06 increment — `OS_ChangeEnvironment` (SWI &40) with env table at `0x17A0` (13 slots x 12 bytes: handler/limit, workspace, buffer); R1-R3=0 reads, non-zero sets returning the old value; memory-limit default 0x400000; probes for error handler (reason 5) and memory limit (reason 0). Acceptance 32/32, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-A02 stage 1 — descriptor table now 3-word `{addr,value,flags}` with a relocate flag (ROM `0x038xxxxx` -> physical DRAM `0x020xxxxx`) applied in `relocate_ws`; probe marker `0x1bc=02070400`. Also found: all boot code after the supervisor prompt loop is unreachable (infinite loop), so the module-chain/finalise/relocate passes there are dead — stage 2 must run in the live path. Acceptance 40/40, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-A06 tail 2 — ESC path dispatches the installed escape handler (env slot 8 at `0x1800`, R12=workspace) via `esc_dispatch_pc`; markers `0x1ac`=1, `0x1b0`=0x2A. romboot `--markers` range extended to 0x1B4. Acceptance 39/39, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-B07 tail — `OS_CallEvery` (&3C, re-arming, interval R0+1) and `OS_RemoveTickerEvent` (&3D) on the 16-byte-slot event list; `tick_check` advances the `0x3A0` tick per idle poll so repeats fire (markers `0x1a4`>1, `0x1a0`=1, `0x1a8`=0x9ABC, `0x164`=3). romboot `--markers` range extended to 0x1B0. Acceptance 38/38, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-B07 increment — `OS_CallAfter` (SWI &3B) with a 4-slot event list at logical `0x1840` and a `tick_check_pc` dispatcher in the ReadC poll loop; single-shot events fire with R12 = stored value (markers `0x164`=1, `0x168`>=1, `0x108`=0x1234). Idle-stability check relaxed from exact-pc to pc-in-ROM+SVC since the poll loop now includes the dispatcher. Acceptance 35/35, `make test` 191/191. |
| 2026-12-05 | synthrom200: R200-A06 tail — the shared error-raise path now invokes the installed error handler (env slot 5) with R0=error block; default stub proves invocation (markers `0x158`=1, `0x16c`=0x1A00). Debug root cause: markers are physical (`0x02000100`+); the MEMC maps logical page 0 to physical `0x8000`+, so ROM-side logical writes to `0x158` landed at phys `0x8158`, invisible to `romboot --markers`. Acceptance 33/33, `make test` 191/191. |
