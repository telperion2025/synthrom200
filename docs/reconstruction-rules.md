# Reconstruction rules

Mandatory rules for work on the synthetic ROM (`rom/mksynthrom.c`, image
`roms/synthrom200`). Each one comes from a bug that has already happened.

## Target and validation

1. **One target: the 26-bit ARM2 A3000.** `roms/synthrom200` must run on
   ARM2 + MEMC1a + IOC + VIDC1. No 32-bit-only code.
2. **Arculator is the reference.** A change is done when
   `make arculator` passes on the 1, 2 and 4 MB A3000. Behaviour that only
   works on some other emulator does not count.
3. **Test from the user's side.** Prefer checks a user would see (type a
   command, look at the result) over self-reported markers. A passing marker
   only shows that the ROM agrees with itself.
4. **When a marker changes, explain it before accepting it.** Never
   regenerate `scripts/arculator-markers.expected` to make a test pass
   without stating why the new value is correct.

## Hardware facts the ROM must respect

5. **Logical is not physical.** Logical L maps to physical L + 0x8000. Code
   that publishes a value through the physical window (0x02000000+) and
   reads it back through a logical address (or the reverse) is wrong.
6. **USR mode cannot touch the physical window, MEMC, IOC or VIDC.** Only
   the supervisor prompt runs in USR mode; anything privileged it needs goes
   through a SWI.
7. **MEMC page size must be RAM/128** (8/16/32 KB for 1/2/4 MB); it also
   sets DRAM address multiplexing. Probe RAM with 8 KB pages.
8. **ARM2 `MUL Rd,Rm,Rs` is unpredictable when Rd == Rm.** `A_MUL` swaps
   the operands or fails the build; do not hand-encode multiplies.
9. **Set MEMC Vinit** whenever Vstart/Vend change; the display starts each
   frame at Vinit.
10. **VIDC shows the least significant pixel of each byte leftmost.** Fonts
    and VDU 23 definitions use the RISC OS convention (bit 7 leftmost) and are
    reversed during expansion.
11. **The keyboard speaks a protocol.** It stays silent until the host
    completes the HRST/RAK1/RAK2 handshake and enables scanning, then sends
    two bytes per key and waits for BACK/SACK.
12. **Vectors:** 0x00 reset, 0x04 undefined, 0x08 SWI, 0x0C prefetch abort,
    0x10 data abort, 0x14 address exception, 0x18 IRQ, 0x1C FIQ. Each has its
    own handler; nothing may write these words except OS_Claim/OS_Release.

## Emitted-code correctness

13. **PC-relative literals are 12-bit only.** Use a local pool or labels;
    the generator rejects out-of-range offsets and non-encodable immediates.
14. **Use labels (`asm.h`) for branches and literals.** Raw `rom[i_x]`
    patches break when code is inserted.
15. **Code placed after the prompt loop never runs unless something calls
    it.** The prompt loop does not return; kernel initialisation emitted
    after it is reached through the `kinit` call before ADFS registration.
16. **Never let the SWI dispatch clobber argument registers.** The
    dispatcher preserves r4-r12 and lr; r0-r3 reach handlers unchanged.
    Call SWIs as RISC OS software does, `A_SWI(OS_Name)`: the number comes
    from the instruction, never from a register. Handlers leave through
    `done_pc`, which sets V if an error was raised.

## Fixed memory map and layout

17. **Audit fixed-offset data for overlap before adding tables.** ROM data
    lives at fixed offsets (`R2_*`), RAM workspace at fixed addresses;
    register every new range in the fixed-range tables so the build checks
    it.
18. **Module headers follow the RISC OS layout** (+4 init, +8 finalise,
    +0C service, +18 command table); this ROM uses +0 as the chain link in its
    built-in headers. Loaded modules keep their start entry at +0; their list
    is in records of its own (`rom/modules.h`).
19. **When a table moves, update every pointer to it.**

20. **Leave application space (&8000 to the `OS_GetEnv` limit) to
    programs.** Kernel workspace lives below &8000, in the module area at
    &1800000 or in the heap at &1840000.
21. **Boot must not write to a disc.** `scripts/camp/programs.py` checks it.

## Process

22. **Regenerate and commit `rom/synthrom200.sha256` with every generator
    change**; `make verify-rom` and CI fail otherwise.
23. **Run `make check` before committing.** Commit only validated
    checkpoints.
24. **Keep third-party data out of the image.** Real ROMs and disc images are
    runtime data under their own terms and are never embedded or committed.
