# ROM200 boot behaviour analysis (behavioural spec for the synthetic ROM)

Condensed from [SOPHIE issue #3](https://github.com/telperion2025/SOPHIE/issues/3)
(body + all comments, 2026-11-24 to 2026-11-26). This is the observed behaviour of
the original Acorn RISC OS 2.00 ROM (`ROMS/ROM200`) in the SOPHIE Archimedes
machine model, and the reference point the synthetic ROM must reproduce (the
healthy parts) or avoid (the derail).

## Summary

Booting ROM200 runs faithfully for ~15.5M cycles, then derails into a march
through logical space in USR mode. ROM300 is stable (M2 met: stable kernel loop
at `pc=0x03822e30`, 70M+ cycles, zero data aborts, zero reboots).

## Reproduction (original ROM, SOPHIE @ main)

```sh
make -C emu tools/romboot
emu/tools/romboot ROMS/ROM200 15000000   # stable: pc=0381d978, SVC idle
emu/tools/romboot ROMS/ROM200 20000000   # derailed: USR-mode march (pc in 0x01xxxxxx)
```

## Timeline

- 0-1M cycles: POST/init completes; IOC T1 programmed (latch 0x7FFE).
- 1M-13.75M: CPU sits in a T0-latch polling wait loop (`0x0381d96c-0x0381d994`)
  - a ~1.7 s timed wait, not a device poll. No I2C, no FDC.
- 13.75M-15.5M: I2C bitbang to the PCF8583 via IOC CONTROL starts (reads regs
  0x12, 0x4a-0x50, 0xc0-0xd3, 0xc5, 0xfa + RTC 0x01-0x06; reg 0xc5 polled every
  ~73k cycles at the end). No CMOS writes.
- ~15.4984M (~1.94 s at 8 MHz): the ROM's **own T0 boot timeout** fires (poll
  exit `cmp r0,#1` at `0x0381d98c`); no device IRQ is involved.
- ~15.51M: VIDC/MEMC reprogrammed (`0x0380f2c0`, `0x038178ec`) -> soft-break /
  re-boot; banner routine `0x0380dd64` -> `svc 0x20001` at `0x0380dd88` -> SWI
  handler returns to `align4(lr+1)=0x0380dd90` (string data) -> UNDEF at
  `0x0380dd94` -> `svc 0x2b` (OS_GenerateError) -> reset entry `0x03800248` ->
  second pass via `[0x12c]=0x0380e6b4` -> `svc #1` at `0x0380e6b4` in USR ->
  `movs pc,lr` to `0x0380e6bc` (ROM string data) -> march through unmapped
  logical space. Alternative trace: control runs
  `0x0381da58 -> 0x0381db58 -> 0x0381c3d0 -> 0x0381ba20 -> 0x038005f0 -> b 0x01f0338c`
  - a branch into system-workspace DRAM containing garbage -> USR-mode march
  (`0x01f033ac movseq pc,lr`).

## Ruled out

- **CPU core**: every instruction on the derail path was verified against
  ARM2/ARM3 26-bit semantics - the core is faithful; the bad branch target is
  deterministic from `lr_svc=0x0380e6b8`, so the divergence is upstream
  guest/device state, not the core.
- **CMOS content**: CMOS RAM filled with 0xFF gives the same march; a single-byte
  sweep of every CMOS register ROM200 reads (x6 values) never triggers FDC
  access. The boot decision is not a single obvious CMOS byte at default values.
- **Disc presence**: the WD1772 FDC (`0x0331....`) and floppy latches
  (`0x0325....`) are never accessed in the whole boot - attached disc images are
  inert because the ROM never attempts disc I/O. With any attached ADFS disc the
  behaviour is identical.
- **Floppy drive status block** (`0x033B0000`, reads at `+0x04` bits 5-6 density,
  bits 3/4 error flags; `+0x08` motor latch): was an unmodelled stub returning
  0xFF ("all errors set"); now modelled in `ioc.c`. With a disc attached it
  returns 0x60/0x68 - but the boot still derails, so this block alone is not
  the gate.
- **ROM300**: unaffected (stable).

## Related ROM300 observation (same stall class)

With the 1MB-DRAM default (A3000-class), ROM300 is stable past 150M cycles but
never reaches a usable prompt: from ~78M it idles at `0x03812630-0x038126d8`
calling `svc 0x200d4` and `svc 0x2b` (OS_GenerateError) with CPSR I=1, polling
only RAM, with zero IOC/VIDC/MEMC accesses after ~78M. Screen clear happens at
~77M (20.5k zero writes to phys `0x02000000+`); display programmed at ~77M
(ctrl `0x050c`, vidend `0x27ff0`, vidstart `0x00000000`).

## MAME reference result (decisive experiment, GitHub Actions)

`mame aa3000 -bios 300` with ROM300/1MB boots to a visible text screen:

```
RISC OS 1024K
Acorn RamFS
No keyboard present - autobooting
Supervisor
*
```

So on the reference model the ROM reaches the Supervisor `*` prompt with text
on screen. In SOPHIE the same ROM stalls in an OS_GenerateError loop before
printing the banner - the divergence is in early POST device reads, not the
video path. MEMC register file, CAM page format, control bits, write-only
MEMC/VIDC windows and the physical window all match MAME's
`acorn_memc.cpp` / `aa310.cpp` mappings exactly, so the stall is not a decode
bug on the emulator side.

## Implication for the synthetic ROM

The synthetic ROM must implement a boot path that: completes POST and memory
setup, performs its timed waits and CMOS reads explicitly, prints the banner,
and enters a stable SVC idle loop / Supervisor prompt - without relying on the
original ROM's undocumented disc-boot gate (the unidentified common gate that
both ROM200 and ROM300 trip on in this machine model).
