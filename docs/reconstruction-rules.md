> Vendored from SOPHIE (docs/reconstruction-rules.md, branch vibe/sophie-emulator-wp1-wp3-010867) and adopted as the milestone tracker for this repo. Paths refer to synthrom200: the ROM image is `roms/synthrom200`, the generator is `rom/mksynthrom.c`.

# Reconstruction rules

These rules encode hard-won findings from building the clean-room ROM200/ROM300
images in `rom/mksynthrom.c`. They are mandatory for further kernel,
module, FileSwitch and ResourceFS work.

## Targets

0. **Priority builds are A3000 and RISC PC.** `roms/synthrom200` is the
   **26-bit ARM2 / A3000** target and must never require 32-bit-only code.
   `ROMS/ROM300.synthetic` is the **32-bit RISC PC / StrongARM** target and
   may embed 32-bit permissive components. The **A7000/ARM7500** profile
   (`ROM300.a7000.synthetic`) is defined but secondary; do not let it delay
   the A3000 or RISC PC checkpoints. Arculator `synth200` validates only the
   26-bit image; the 32-bit images need a 32-bit-capable emulator or a 32-bit
   SOPHIE core. Do not blur the targets in one build.

## Scope and sourcing

1. **Source policy.** Never copy bytes from `ROMS/ROM200`, `ROMS/ROM300`, or
   their disassemblies into the synthetic images. Real ROMs remain runtime
   oracles (Arculator desktop, trace comparison). Open-source components may
   be embedded when their licence is MIT, BSD-2/3 or Apache-2.0 compatible, with
   notices and provenance retained. GPL/LGPL code must never enter an image.
   Synthetic images are MIT (`ROMS/LICENSE`); host code remains Apache-2.0.
   See `third-party-licences.md`.
2. **ROOL source may be close guidance, including for 26-bit ports.** A 26-bit
   implementation derived from Apache-2.0 ROOL code remains subject to
   Apache-2.0 for that derived portion; preserve notices, record the source
   version/files, and state that the file was modified. Pure behavioural
   reimplementation remains MIT. Do not target Raspberry Pi: ROOL already
   covers that platform; the synthetic ROMs target emulator-packaged
   Archimedes/RPC-class machines.
2. **State capability truthfully.** ResourceFS is read-only. Writable files and
   persistence currently belong to RAMFS via OS_BPut (SWI 11). Do not describe
   ResourceFS as writable until the overlay path is actually validated.
3. **A passed synthetic test only means the reconstructed subset matches its
   current expectations.** It is not evidence of real-ROM equivalence.

## Emitted-code correctness

4. **PC-relative literals are 12-bit only.** `A_LDR`, `A_ADD_IMM` and similar
   helpers mask offsets to 12 bits, so a long-range literal pool silently
   truncates. Use a local pool (`b over; literal; ldr rd,[pc,#-12]`) or keep
   the literal within range. Long-range literals have broken boot before. The
   generator now rejects out-of-range load/store offsets and non-encodable
   immediates at build time; do not bypass those guards.
5. **Never let the SWI dispatch search clobber argument registers.** The
   dispatcher saves `r4`-`r10` and `lr`, then uses `r4`-`r10` for the table
   search. `r0`-`r3` must survive to handlers. Filing-system handlers now see
   the caller's `r4`-`r10` because the dispatcher restores them (no writeback)
   immediately before jumping; direct SWI handlers still see the search
   registers unless they reload from `[sp]`. A handler that returns a value in
   `r4` (OS_GBPB next offset) must use the GBPB-style epilogue:
   `add sp,sp,#4; ldmia sp!,{r5-r10,lr}; movs pc,lr`, so the saved `r4` does
   not overwrite the return value.
6. **Check every emitted immediate is encodable.** `A_IMM12` cannot encode
   arbitrary constants such as `0x3008` or `0x404`. Build them with
   `mov`/`lsl`/`add` against a base register, and fail the build loudly rather
   than mask silently.
7. **Prefer data-driven tables over duplicated handler code.** Duplicated
   find/file/GBPB paths drift and make layout regressions look like filesystem
   bugs. Shared routines parameterised by a record pointer are the intended
   direction.

## Fixed memory map and layout

8. **Audit fixed-offset data for overlap before adding tables.** ROM data lives
   at fixed offsets (`R2_*`) and RAM scratch at fixed addresses (`0x1400`
   handles, `0x1600` mounts, `0x1980` variables, `0x2000` buffer, `0x3000`
   RAMFS, `0x3200` reserved overlay, `0x9000` stack, `0x10000` module area,
   `0x20000` heap). A string range overlapping the SWI table once silently
   corrupted handlers; always document the byte range and assert it fits.
9. **When a table moves, update every dependent pointer and test.** Moving the
   FileSwitch table or mount table requires updating the published FSCB pointer,
   the ROM template, tests that assert the exact pointer, and the boot map.
10. **Module command code offsets are relative to the RAM module header
    (`0x100C0`), not to ROM.** Relocating the command table without recomputing
    offsets produces a wild jump. A RAM-relative command table exists precisely
    because the header lives in RAM.
11. **Do not diagnose RAM size from an ad-hoc harness with a larger buffer.**
    The probe correctly reports the RAM size passed to `machine_init`. A 16 MiB
    buffer with a 4 MiB machine config will be detected as the largest probe
    entry. Always give the machine the same size you allocate; use
    `romboot --ram 4M` (or the matching size) for manual runs.
12. **Code growth is a real hazard even when early bytes look identical.**
    Adding handlers has changed boot timing/behaviour without changing the
    clear-loop instructions. Bisect by feature (routines first, then callers,
    then boot wiring) instead of assuming the new feature is wrong.

## FileSwitch and handles

13. **Route OS_Find close (`r0 == 0`) to the generic close path from every
    filing system.** If a per-FS find handler treats close as a filename
    lookup, the slot is never released and later opens take the wrong handle.
14. **Handle slots are 16 bytes at `0x1400`.** Uses: in-use, start, extent,
    position. Any per-handle side data (for example a writable-record pointer)
    must live in a parallel array, not by widening slots without updating all
    index arithmetic.
15. **OS_BPut must grow the extent and update the owning record's size.** A
    write past the extent that only advances the position loses the data on
    close.
16. **FS operation entries are keyed by `(FS number, reason)`.** A new filing
    system needs a full reason set (File, Args, Find, BGet, GBPB); partial sets
    fall through to the reject path.

## Validation protocol

17. **Regenerate both images after any generator change.** ROM200 is 512 KiB,
    ROM300 is 2 MiB, and both must be regenerated before the deterministic
    check (`tools/checksynthrom.sh`). A stale image fails the reproducibility
    test.
18. **Run the full suite, then Arculator.** `make -C emu test` must pass
    (`238 core + synthrom + 2 reproducibility`). Then validate ROM200 in
    Arculator `synth200` and record marker telemetry plus a capture. Mark
    ROM300 Arculator evidence as pending unless a `synth300` capture was
    actually produced.
19. **One `synthrom` check costs five assertions** because the ROM200 block
    runs across five RAM sizes. Update README/docs counts accordingly.
20. **Commit only validated checkpoints.** Keep the tree clean, do not push
    without explicit instruction, and never commit a build whose boot is
    slower, wilder, or less deterministic than the previous checkpoint.
21. **Match the component to its target.** 26-bit components only in
    synth200; 32-bit components only in synth300. Record the target and the
    component's architecture in the provenance table before integrating it.
22. **Keep third-party data out of the MIT grant.** Real ROMs, the ROOL
    Pi/Broadcom image and disc images are runtime data under their own terms,
    not MIT. Never embed their bytes in `*.synthetic`.
23. **The build guards are part of the contract.** `mksynthrom` now fails on
    non-encodable immediates, 12-bit load/store overflow, misaligned or
    out-of-26-bit branches, overlapping fixed ROM/RAM ranges, handlers outside
    the ROM window, and module command offsets below `0x100C0`. A guard
    failure means the generated layout is wrong; fix the code or the range
    table, never silence the guard.

