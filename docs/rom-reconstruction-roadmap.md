> Vendored from SOPHIE (docs/rom-reconstruction-roadmap.md, branch vibe/sophie-emulator-wp1-wp3-010867) and adopted as the milestone tracker for this repo. Paths refer to synthrom200: the ROM image is `roms/synthrom200`, the generator is `rom/mksynthrom.c`.

# Clean-room ROM reconstruction roadmap

> Mandatory implementation and validation rules, including the layout,
> dispatcher, literal-pool and RAM-probe findings, are in
> [`reconstruction-rules.md`](reconstruction-rules.md). Follow them before
> changing `rom/mksynthrom.c`. The filing-stack and 32-bit execution
> plan is in [`filing-and-32bit-plan.md`](filing-and-32bit-plan.md). The
> ROM200 finalisation work is tracked item-by-item in
> [`rom200-gap-backlog.md`](rom200-gap-backlog.md); that backlog supersedes
> the ROM200 rows of the summary table below where they disagree.

## Targets

- `roms/synthrom200`: **26-bit ARM2 / A3000**, validated in Arculator
  `synth200`. Must remain 26-bit; no 32-bit-only components.
- `ROMS/ROM300.synthetic`: **32-bit RISC PC/StrongARM** profile, intended to
  host permissively licensed 32-bit OS components and be packaged with
  RPC-class emulators such as RPCEmu. Arculator cannot validate it; use
  RPCEmu or a future 32-bit SOPHIE core.
- `ROMS/ROM300.a7000.synthetic`: **secondary** 32-bit A7000/ARM7500 profile
  built from the same 32-bit base with a different machine descriptor
  (integrated video, no VRAM, limited expansion). It must not delay the
  A3000 or RISC PC checkpoints. RPCEmu does not emulate A7000; validation is
  pending an A7000-capable emulator or hardware.

The two synth300 profiles share source; the build selects the machine
descriptor (memory map, video, podule/network set, machine ID). A unified
image that detects both machines can be added later if the OS layer supports
it, but separate images are the default for packaging.

## Priority order

1. **A3000 / synth200 (26-bit)** — primary, Arculator- and SOPHIE-validated.
2. **RISC PC / synth300 (32-bit StrongARM)** — primary, RPCEmu-validated.
3. **A7000 / synth300 variant** — secondary, validation pending.

## Packaging goal

Both images are self-contained ROM files, MIT-licensed as distributed (with
third-party acknowledgements), suitable for packaging with Archimedes and
RPC-class emulators. Raspberry Pi is explicitly not a target; ROOL covers it.

## Objective

`roms/synthrom200` and `ROMS/ROM300.synthetic` are **incremental
clean-room reconstructions** of the real ROM200/ROM300 images. The target is
behavioural equivalence, not a permanent boot fixture.

The current images are early checkpoints:

- ROM200 reaches Stage 5: reset, MEMC/CAM, RAM detection, kernel-init side
  effects, exception vectors, one SWI/IRQ turn, USR mode, a minimal SWI
  dispatcher and a text console banner.
- ROM300 now shares the reconstructed kernel: boot, console banner, module
  area, FileSwitch/RAMFS and the same stable spin.

Neither is a kernel or desktop replacement yet. A "passed" synthetic test only
means the reconstructed subset still matches its current expectations.

## Ground rules

- Do not copy bytes from the real ROMs. Use the oracle disassemblies and
  primary hardware documentation to reconstruct behaviour.
- Real ROM300 running in Arculator remains the desktop oracle.
- SOPHIE remains the fast differential runner and hardware-model validator.
- Each new stage needs a deterministic automated check, an Arculator check
  where applicable, and a trace comparison against the real ROM where the
  paths overlap.
- A synthetic image may stop at the end of its implemented stage, but that is
  only a checkpoint, not a compatibility goal.

## Current checkpoints

| Area | ROM200 | ROM300 |
| --- | --- | --- |
| Reset / MEMC / VIDC / IOC | Stage 0 | shared Stage 0 |
| RAM probe / CAM / clear | Stage 1 | shared Stage 1 |
| Kernel-init side effects | Stage 2 | shared Stage 2 |
| Physical-mode stub | Stage 3 | — |
| Exception vectors / SWI / IRQ / USR | Stage 5 | shared Stage 5 |
| Visible VIDC output | 640x256 1bpp console + SWI banner | shared console banner |
| SWI dispatch / text output | partial: table-driven dispatch and console | shared |
| Real kernel entry | partial: SWI/IRQ vectors, `KERN` marker, table-driven SWI dispatch and an error block (OS_GenerateError/OS_Exit) and typed errors for missing file/open, bad handles, missing FS and unknown CLI/SWI; real-ROM module structures not yet reconstructed | shared |
| Kernel-owned RAM module area | partial: module area, heap, variables, dynamic mounts, FS-keyed tables and RAMFS | shared |
| FileSwitch-style args | partial: FS-keyed dispatch, ResourceFS/RAMFS, FSControl, canonical paths, handles, OS_BPut persistence, writable ResourceFS SCRATCH, commands and errors | shared |
| Module chain | partial: four static module headers + init entries | not started |
| ResourceFS descriptors | partial: name/data table + OS_Find/OS_BGet/OS_File | not started |
| Module commands / OS_CLI | partial: command table + `*RESOURCES` handler | not started |
| Modules / ResourceFS / messages | init entry only; runtime module list and ResourceFS not started | not started |
| Filing systems / desktop | not started | not started |

## Milestones

1. **M0 — hardware reset profile.** Match reset-time MEMC/VIDC/IOC register
   state and vector fetch sequence.
2. **M1 — memory architecture.** Match RAM detection, CAM programming and
   memory clear behaviour, including protected/unmapped pages.
3. **M2 — kernel initialisation.** Match workspace layout, vector table,
   supervisor/IRQ stacks, zero-page variables and mode transitions.
4. **M3 — kernel entry and SWI dispatch.** Enter the real kernel entry point,
   build the SWI dispatch table, and implement the first OS calls needed for
   observable progress.
5. **M4 — text and console output.** Implement enough `OS_WriteC`/`OS_WriteS`
   / `OS_NewLine` / error-reporting behaviour to replace the fixed test
   pattern with guest-generated output.
6. **M5 — modules and ResourceFS.** Initialise the module chain, resource
   filesystem, messages and service calls.
7. **M6 — filing systems and desktop.** Add FileCore/ADFS or the minimal
   filesystem path needed for desktop startup, then validate against the real
   ROM300 desktop in Arculator.

ROM200 now has a partial M3/M4/M5 checkpoint: a SWI dispatcher decodes the SWI
instruction, services OS_WriteC and OS_NewLine, and draws a text banner; a
four static module headers with initialisation entries are then walked and
each init routine prints through the same dispatcher. The fourth module is a
ResourceFS placeholder, and a descriptor table is then walked through
OS_WriteS to print the resource names. The **next target is real kernel
entry and a multi-module chain** so the reconstruction moves from its own
static header into the structures the real ROM uses. ROM300 can follow the
same milestones once its early boot is mapped in comparable detail.

## Differential validation

`romboot` can emit periodic CPU/device state:

```sh
emu/tools/romboot roms/ROM300 5000000 --trace /tmp/real.trace --trace-every 10000
emu/tools/romboot ROMS/ROM300.synthetic 5000000 --trace /tmp/synth.trace --trace-every 10000
emu/tools/tracecmp.py /tmp/real.trace /tmp/synth.trace
```

The comparator reports the first differing sample and field. Early divergence
is expected while a stage is incomplete; the goal is to remove it one
milestone at a time. The trace covers PC/CPSR, MEMC control/CAM state, VIDC
mode, IOC IRQ state and bus-abort counters. It is a baseline: later milestones
should add bus-write/event tracing for MEMC, VIDC and IOC register writes.

## Definition of progress

A stage is complete when:

1. its reconstructed code is generated deterministically from
   `rom/mksynthrom.c`;
2. its expected state is asserted by `make test`;
3. its visible/device effects are validated in Arculator;
4. its trace matches the real-ROM trace over the overlapping boot interval; and
5. the next unimplemented behaviour is explicitly documented rather than
   hidden behind a fixed spin loop.

