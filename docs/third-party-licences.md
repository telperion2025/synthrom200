# Third-party licence inventory (R200-J02)

Scope: every component **bundled in this repository** (the synthetic ROM image
`roms/synthrom200`, the generator `rom/`, the emulator tier `emu/`, tools,
tests, CI, docs). Result: **everything bundled is original code licensed
Apache-2.0 under this repository's [LICENSE](../LICENSE) and [NOTICE](../NOTICE).
No GPL, LGPL or other copyleft code is bundled; no Acorn/ROOL ROM code or ROM
images are bundled.**

## Bundled components

| Component | Path | Origin | Licence |
| --- | --- | --- | --- |
| Synthetic ROM generator | `rom/mksynthrom.c`, `rom/Makefile`, `rom/acceptance.sh` | Clean-room work for synthrom200, ported from SOPHIE `emu/tools/mksynthrom.c` (branch `vibe/sophie-emulator-wp1-wp3-010867`) and extended; derived from public documentation only (RISC OS PRMs, ARM ARM, Acorn device docs) | Apache-2.0 (this repo) |
| Generated ROM image | `roms/synthrom200` | Built by `rom/mksynthrom` from the above; contains no third-party code | Apache-2.0 (this repo) |
| Emulator tier (CPU, MEMC/VIDC/IOC, FDC, CMOS, host, machine, tests, tools) | `emu/` | Vendored from the SOPHIE project (telperion2025/SOPHIE), written clean from primary specifications | Apache-2.0 (SOPHIE / this repo) |
| Top-level build, CI, docs | `Makefile`, `.github/`, `docs/`, `README.md` | synthrom200; `docs/rom200-gap-backlog.md`, `docs/rom-reconstruction-roadmap.md`, `docs/reconstruction-rules.md` vendored from SOPHIE with paths rewritten | Apache-2.0 (this repo) |

## Referenced but NOT bundled (behaviour/documentation references only)

These are studied as references and credited in [NOTICE](../NOTICE); none of
their code, ROMs or images are included in or distributed with this repo:

- **Acorn RISC OS 2.00 ROM images** — redistribution rights unconfirmed; never
  bundled (clean-room boundary).
- **ROOL RISC OS sources** — Apache-2.0; used as behavioural reference for
  26-bit APIs. No ROOL code is derived into this repo.
- **RISC OS PRMs** — Acorn documentation, reference only.
- **RPCEmu** (GPL v2) and **RPCEmu Extended** — GPL'd emulators; behaviour
  reference only, no code derived.
- **Arculator** — freeware, closed source; Archimedes-era behaviour reference
  only; used for validation captures on the maintainer's machine.
- **MAME Acorn device drivers** — register-layout facts only.
- **ARM Architecture Reference Manual** — ISA specification.

## GPL/LGPL check

`grep -ri` over the tree finds no GPL/LGPL licence text in any bundled file;
the only GPL mentions are in `NOTICE`/`docs/third-party-licences.md` describing
the non-bundled references above. The generated ROM image is pure original
hand-encoded ARM code plus original data tables.
