# Project status (verified 2026-12-09)

This file records what is **actually verified in this repository**, so a
successor does not have to infer it from the vendored backlog (which is
imported from SOPHIE and mixes that project's test counts with this one).

## How to verify

```sh
make check      # build + unit tests + rom unit tests + boot acceptance + ROM hash
```

Green output today:

| Check | Result |
| --- | --- |
| `make test` (emu) | 193 assertions, 0 failed |
| `make -C rom test` (`asm_test`) | all passed |
| `sh rom/acceptance.sh` | 102 passed, 0 failed |
| `make verify-rom` | OK |
| generated ROM sha256 | `265e26c9d265c2769e35497d337d576fa786f9c7d07c0355dfd73ff8645f7e88` |

The 191 emulator assertions are: arm26 50, arm26_ext 15, mmio 9, machine 28,
host 11, fdc 33, edge 31, cmos 14.

## Arculator (reference emulator)

Arculator is the reference for the synthetic ROM. `sh scripts/arculator-test.sh`
builds Arculator (pinned commit) with a small trace hook, boots the ROM headless
as a 1 MB, 2 MB and 4 MB A3000, captures the screen and compares the RAM markers
with `scripts/arculator-markers.expected`.

Status (2026-12-11): **boots on 1 MB, 2 MB and 4 MB A3000s and accepts
keyboard input.** Banner `ROM200 M3` and `*` prompt on screen, no aborts, all
compared markers as expected; typed text (with Shift) is echoed and Return
passes the line to OS_CLI. The test types `HEAP` + Return and checks the
line buffer.

Keyboard: `key_scan` runs the Archimedes keyboard protocol over the KART:
answers HRST/RAK1/RAK2 with RAK1/RAK2/SACK, acknowledges the first key byte
with BACK and the second with SACK, and passes `row << 4 | column` (bit 7 set
on release) to `key_feed`. The prompt sends HRST to start the handshake.
Key codes are now the documented low-level key numbers (all < &80); the old
codes >= &80 overlapped the shifted half of the key table, so 9, 0, L, O, P
and most punctuation could not be typed. `key_feed` also inserted at
`head + count` while OS_ReadC dequeued from the tail index, so only the
first key of a line arrived; both now use the same index. The *DESKTOP
self-test no longer leaves the prompt as "Desk> ".

Known gaps at the prompt: commands typed at the prompt run but print
nothing (even `*HELP`; dispatcher/output path not yet investigated); the
built-in font has capitals only and no `N` or `>` glyph.

MEMC page size now follows RAM size (RAM/128: 8K for 1 MB, 16K for 2 MB,
32K for 4 MB and up). Boot probes RAM with 8K pages, which address DRAM
linearly on every size, then programs the control register and the CAM from
one of three ROM tables. Logical L still maps to physical L + 0x8000 on every
size, so the rest of the memory map is unchanged. Stage 3 recomputes the
control word from the detected size at logical 0x20. 512 KB machines (4K
pages) are not supported: Arculator does not decode 4K CAM writes.

Fixed for Arculator in this change:

- ARM2 `MUL Rd,Rm,Rs` with Rd == Rm is unpredictable; `A_MUL` now swaps the
  operands and fails the build if it cannot avoid the clash.
- MEMC Vinit is now set to the screen start wherever Vstart is set (it was
  always 0, so the display showed low RAM).
- Glyph bits follow the RISC OS convention (bit 7 = leftmost pixel) and are
  reversed for VIDC, which shows bit 0 leftmost (text was mirrored).
- Stopgap: the boot path no longer drops to USR mode. Its probes write the
  physically addressed RAM window and MEMC/IO, which abort in USR mode on real
  MEMC. Proper fix: do privileged work before entering USR mode or via SWIs.

Still open: the vector table routes prefetch abort to the SWI handler, FIQ to
the IRQ handler, and leaves undefined/data abort/address exception as zero
words, so faults fall into the IRQ handler and are silently skipped. They need
real handlers. (Arculator's source stores PC as address + 4 internally; its
`exception(0x0c, ...)` is the architectural SWI vector 0x08.)

## What the ROM does at runtime

Validated by `rom/acceptance.sh` using the **vendored SOPHIE headless
runner** (`emu/tools/romboot`, `emu/tools/sophie`):

- completes POST and memory setup with zero data aborts;
- reaches a stable SVC-mode idle loop and stays there for 150M cycles;
- prints a boot banner and a Supervisor `*` prompt on screen;
- echoes keyboard input and runs CLI commands.

**Not** validated on Arculator `synth200` (not available in the build
environment). Arculator boot is `R200-I04`/`R200-I07`, still open.

## Recent change: symbolic two-pass assembler

The generator (`rom/mksynthrom.c`) hand-encodes ARM words. Historically every
forward branch and PC-relative literal was resolved by capturing a word index
and patching `rom[i_x]` later; inserting one instruction silently invalidated
every later index. That fragility is why incremental edits kept breaking boot.

- `rom/asm.h` adds named labels and a deferred fixup list (branch / LDR / ADD
  literal), resolved in one pass by `ra_resolve()` at the end of the builder.
  It reuses the existing encoders, so migrated sites are byte-identical.
- `rom/asm_test.c` unit-tests the layer; run by `make -C rom test` and
  `make check`.
- Manual `rom[i_x]` patch sites were reduced from **954 to 37**, and
  `int i_x = (int)(c - rom)` captures from **644 to 97**, with the ROM hash
  unchanged after every step.

The remaining ~37 sites are uncaptured placeholders, aliased indices,
`rom[i_x + 1]` compounds, raw data-word writes, and one helper-scope case. They
are low value to migrate and are left deliberately.

## Recent change: R200-C02 mode changes and screen banking

- `VDU 22` now accepts numbered modes 0–15 using the public RISC OS 2 mode
  table (text resolution, pixel resolution, colour depth, bytes per row and
  screen size). It programs the VIDC control/CRTC registers, MEMC video
  start/end, resets the text window and clears the new screen.
- `OS_Byte 135` returns the current mode in `R2`; `OS_Byte 112`/`113` select
  the VDU and display screen banks (returning the previous bank), and
  `OS_Byte 250`/`251` read them back. Each bank is `ModeSize` bytes apart;
  out-of-range banks are rejected without changing the selection.
- The console text driver now honours the VDU block's screen base, bytes per
  row and colour depth. Glyph rows are expanded through a 4-depth ROM table,
  so 1/2/4/8bpp screens render the same 8x8 console font (including `VDU 23`
  redefinitions, which are expanded on the fly).
- Screen memory was moved from physical `0x02000000` to `0x02040000`
  (`vidstart = 0x40000`). The old base overlaps the logical pages the ROM maps
  at physical `0x8000`; clearing a 64K/160K mode there wiped the stack and
  font cache. Bank 0 is the default and `OS_Byte 113` reprograms MEMC.
- Verified by 17 new boot-acceptance checks: mode 13 geometry (40x32,
  320x256, 8bpp, `0x14000` bytes), bank selection/readback, a glyph drawn into
  bank 2, rejection of an invalid bank, MEMC `vidstart`, and 8bpp glyph
  expansion (`marker[580]=01010100`). Text rendering in every depth is
  exercised by the 8bpp probe; the longer RDF/Wimp path is still out of scope.

## Recent change: R200-F10 CSD and `*DIR`/`*LIB`

- `*DIR` and `*LIB` are now wired into the CLI command chain (their code
  existed but was unreachable), and the missing `"DIR TSTDIR"`, `"DIR $"` and
  `"LIB $"` command strings are emitted into ROM.
- `adfs_resolve` starts plain (unprefixed) paths at the CSD (`0x1F90`)
  instead of always at the root; `$`, `@`, `%` and `^` keep their explicit
  prefix semantics. This is the real CSD-relative path behaviour.
- Verified without a disc by two boot-acceptance checks: `DIR $` sets
  `CSDSEC=2` (`marker[588]`) and `LIB $` sets `LIBSEC=2` (`marker[58c]`).
- Command-chain order corrected: after adding `*DIR`/`*LIB`, their
  no-match paths now continue to `*CDIR` (and `*CDIR` to `*REMOVE`), so
  `*CDIR` remains reachable.
- Honest limit: the ADFS active-FS word is still zero in the late boot path
  (the mount pass lives after the infinite prompt loop), so named/relative
  path resolution and the guarded disc probes cannot yet be exercised
  end-to-end. Fixing that mount activation is the next F04/F10 tail.

## Recent change: early ADFS mount (F04/F10 prerequisite)

- The mount table at `0x1600`, its pointer (`0x338`) and count (`0x33C`)
  are now published before the supervisor prompt. They were previously only
  set in the unreachable code after the infinite prompt loop, which left the
  active-FS word (`0x324`) at zero.
- ADFS is registered through `OS_FSControl 2` and selected with reason 0
  before the prompt; `0x324` now reports FS 3. `OS_FSControl 5` reads the
  attached ADFS image's free map (marker `[5c8]`, e.g. `0x9f900` on a blank
  `mkadfs` image).
- Boot acceptance now checks: mount count 2, select result 1, active FS 3,
  and — in a second `romboot --disc` run with a generated blank image — a
  non-zero free-byte total read from the disc.
- ADFS directory primitives are now verified on a generated blank image:
  the early probe calls `adfs_mkdir` and `adfs_resolve` directly (avoiding
  the CLI error path) and asserts mkdir succeeds, the created `TSTDIR`
  resolves to a non-zero sector, and a `$` control resolves to sector 2.
- `adfs_mkdir` no longer writes the spurious `"Hugo"` bytes at offsets 1–4;
  the canonical signature is written only at 1275–1278.
- The FS dispatcher had a stale three-instruction sequence that overwrote
  the table-entry pointer with `0x5E8` before loading the handler. Removing
  it makes FileSwitch routing work.
- `OS_File` reason arms now **call** their ADFS handlers (mkdir has a
  call/return stub) and return through the SWI handler's common epilogue
  instead of bypassing it with `MOV pc,lr`.
- End-to-end verified: `OS_File 8` creates `E2EDIR` through FileSwitch and
  returns normally (markers `[5f8]=1`, `[5fc]=aa`). The underlying direct
  mkdir/resolve checks still pass.
- `OS_File 0` read-back now reports **type 2** for the created directory.
  Two fixes were needed: read the object start sector from entry bytes
  22–24 (it was using the entry length), and inspect the fifth directory
  sector where the `"Hugo"` signature lives at offset 1275.
- `*CDIR` is now verified end-to-end: the CLI path returns normally and
  creates a directory that `OS_File 0` reports as type 2
  (markers `[608]=aa`, `[60c]=1`, `[610]=2`).
- `OS_File 1` save is verified end-to-end: a file is written, `OS_File 0`
  reports type 1 and the correct length, and the ADFS write completes (the
  FDC write takes roughly 10M cycles, so the disc acceptance run uses 25M).
- `OS_File 6` delete is verified end-to-end: delete returns success, the
  file is gone, and the free map still allocates a new directory afterwards.
- `*RENAME` is verified end-to-end: the CLI returns, the old name is gone,
  and the new name resolves.
- Named `*DIR` now sets the CSD: the non-`$` path was incorrectly falling
  through to the `*LIB` handler before reaching the resolver. Directory
  creation/save pass the CSD as the parent sector, and rename derives its
  parent from the CSD instead of an uninitialised register.
- Directory **write** now uses the parent sector too (the read path was
  already fixed); `adfs_delete` also derives its parent from the CSD
  instead of an uninitialised register.
- The resolver's directory check now looks for `"Hugo"` at byte 1275
  (fifth sector + 251), matching `mkdir` and `OS_File 0`. It previously
  checked bytes 1–4, which only the root directory happens to carry, so
  resolving any name inside a newly created directory failed.
- Saving inside a non-root CSD is verified: the save returns success, a
  plain relative name resolves, and `D1DIR.D1FILE` resolves from the root.
  Mount, create, `*CDIR`, read-info, save, delete, rename, named `*DIR`,
  and CSD-relative save/resolve are all verified end-to-end.
- `OS_File 7` append is verified end-to-end inside a CSD: it returns
  success, the directory length grows from 8 to 24, and the 16 appended
  bytes read back from the file sector match the source buffer.
- Honest limit: append only grows a file within its already-allocated
  sectors (capacity stays at the current sector-rounded length); extending
  into new sectors/allocating more space is still open.
- RCF target is now explicitly **green boot on Arculator**: `make rcf`
  reports the deterministic gates and prints the manual visual checklist;
  automated desktop capture remains intentionally disabled.

## What is genuinely open

The repository is **not** a finished ROM200 replacement. The near-term target
is RCF (boots on an A3000 to a working console); RDF (desktop) is a much larger
programme.

| Area | Item | State |
| --- | --- | --- |
| Console | `R200-C02` mode changes and screen banking | **Implemented (subset)** — numbered modes 0–15, `VDU 22`, `OS_Byte` 112/113/250/251 and 135, MEMC video start/end, banked drawing, and 1/2/4/8bpp console glyph expansion. Screen memory moved to `0x02040000` so large modes do not overlap mapped low RAM. Real mode timings/monitor selection and the desktop's use of multiple banks remain open. |
| Filing | `R200-I02` FDC write/format model | Write-sector **implemented and tested** (`emu/mach/fdc.c`, `fdc_test` write-sector case); format-track deliberately streams/discards for data-only images. The vendored backlog marks this Open — that is stale. |
| Input | `R200-D03` mouse driver (`OS_Word 21`) | **Implemented (subset)** — get/set position, read buttons, get/set active at 0x1A80; quadrature/pointer shape not modelled (R200-I01/I04). 5 acceptance checks. |
| Input | `R200-D05` input IRQs/event dispatch | **Implemented (subset)** — IRQ prologue saves/restores r0-r12,lr; `OS_Byte 13/14` event enable/disable + `OS_GenerateEvent` (SWI 34) with mask at `0x1AA0` and dispatch counter `0x1AA4`; 2 acceptance checks. Real hardware IRQ exception delivery (IRQ-mode stack, level-sensitive timer) still deferred. |
| Hardware | `R200-I04`/`I07` Arculator capture + acceptance | **Open** |
| Desktop | `R200-H01`–`H06` Wimp/Font/Sprite/BASIC/Filer/ColourTrans | **Not implemented** (documented stubs only) |
| Desktop | `R200-H07` `*DESKTOP` | Minimal stub (sets desktop flag) |
| Filing | `R200-F04` ADFS mount/read/write | **Partial (mount fixed)** — ADFS is registered and active before the prompt; the map is read from an attached `mkadfs` image. Directory create/lookup and write end-to-end still fail on the blank image. |
| Filing | `R200-F10` wildcards/CSD/library | **Partial (subset)** — `*DIR`/`*LIB` dispatch fixed and plain paths resolve from CSD; `File$Path`, disc-backed end-to-end and ADFS mount activation remain. |
| Filing | `R200-F08` new-map, `F12` RAMFS, `F13` ResourceFS | Partial/Open |

### I-series status

| Item | State |
| --- | --- |
| `R200-I01` keyboard/mouse hardware | Keyboard model present (KART). Mouse: **synthetic `IOC_MOUSE` (0x08) button register** + `ioc_mouse_set()` host API, tested by `machine_test`, read by `D03` (`romboot --mouse N` proves the end-to-end path). Quadrature/pointer still not modelled. |
| `R200-I02` FDC write/format | Write-sector implemented + tested; format-track deliberately discards for data-only images. |
| `R200-I03` serial/podule/Econet | Deferred (not required for RCF). |
| `R200-I04` Arculator capture | **Manual / not automated** — `make rcf` detects an Arculator binary but does not drive a visual boot or claim one. |
| `R200-I05` behavioural oracle | **Done (behavioural)** via `make oracle` / `docs/oracle-validation.md`: the real ROM200 (local, uncommitted oracle) boots to the documented idle `pc=0x0381d980` then derails to USR at ~15.5M (issue #3); the synthetic ROM stays in SVC idle. No byte/trace equivalence claimed. |
| `R200-I06` ROM layout/ID | **Aligned + checked**: `make oracle` asserts size and reset vector (`0xEAE03535`) match the real ROM; code origin `0xD4DC`; `OS_ReadSysInfo 9` reports `RISC OS 2.00` / `05 Oct 1988`. No global checksum exists (oracle sums non-zero); none invented. |
| `R200-I07` automated acceptance | **`make rcf`** (`scripts/rcf-acceptance.sh`): runs build + unit tests + rom tests + boot acceptance + verify-rom, then reports Arculator availability honestly. |
| `R200-I08` deterministic regeneration | Done. |

| CLI | `R200-G04` `*IF`/`*ELSE`/`*ENDIF` | **Implemented (subset)** — single level, numeric truthiness (`*IF 0` false, otherwise true), gate state at `0x1A90`; commands are skipped while a block is inactive. 4 acceptance checks. Full expression parsing remains open. |

| CLI | `R200-G01` system variables | **Partial** — variables persist across commands (persistent name pool `0x9004`); single-pass `<Name>` expansion in CLI lines implemented (decimal value via pow10 itoa; scratch at `0x9104`) with `|` escaping (`|<>` literal). Complete for the integer-variable model (recursion is moot for integer values). |

### Correction to earlier claims

A previous session reported RF3/RF4/RF6 "complete" and H01–H06 "added". That is
not accurate for this repository:

- **H01–H06 do not exist** in `rom/mksynthrom.c`; only the pre-existing H07
  `*DESKTOP` stub is present.
- **RF3** writable filing is closer than stated: the FDC write-sector path
  exists and is tested (`fdc_test`); what remains is end-to-end ADFS write
  verification, and format-track is a deliberate limitation for data-only
  images.
- **RF5** (Arculator) and **RF6** (desktop) are open.
- RF0–RF2 are substantially real and covered by the acceptance test.

## Documentation caveat

`docs/rom200-gap-backlog.md` and `docs/rom-reconstruction-roadmap.md` are
vendored from SOPHIE. Their change-log entries citing "`synthrom` 385/432
passed" refer to SOPHIE's `emu/tests/synthrom_test.c`, which is **not present
in this repository**. In this repository `make test` is 191 assertions plus the
`asm_test` unit tests. Treat the backlog as a milestone tracker, not as this
repo's test log.
