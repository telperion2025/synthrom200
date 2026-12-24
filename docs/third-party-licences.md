# Third-party licence inventory (R200-J02)

Scope: every component **bundled in this repository** (the generator `rom/`,
the generated image `roms/synthrom200`, test scripts, CI, docs). Result:
**everything bundled is original code licensed Apache-2.0 under this
repository's [LICENSE](../LICENSE) and [NOTICE](../NOTICE). No GPL, LGPL or
other copyleft code is bundled; no Acorn/ROOL ROM code or ROM images are
bundled.**

## Bundled components

| Component | Path | Origin | Licence |
| --- | --- | --- | --- |
| Synthetic ROM generator | `rom/mksynthrom.c`, `rom/asm.h`, `rom/asm_test.c`, `rom/Makefile`, `rom/verify.sh` | Clean-room work for synthrom200, derived from public documentation only (RISC OS PRMs, ARM ARM, Acorn device docs) | Apache-2.0 (this repo) |
| Generated ROM image | `roms/synthrom200` | Built by `rom/mksynthrom` from the above; contains no third-party code. The console font is original. | Apache-2.0 (this repo) |
| Arculator test driver | `scripts/arculator-test.sh`, `scripts/arculator-markers.expected` | Original | Apache-2.0 (this repo) |
| Top-level build, CI, docs | `Makefile`, `.github/`, `docs/`, `README.md` | Original | Apache-2.0 (this repo) |

## Used at test time but NOT bundled

- **Arculator** (GPL v2, https://github.com/sarah-walker-pcem/arculator;
  downloaded from the copy https://github.com/telperion2025/arculator) — the
  reference emulator. `scripts/arculator-test.sh` clones a pinned commit into
  the ignored `.arculator/` directory, adds a small trace hook to that local
  copy and builds it. Nothing from Arculator is committed here or enters the
  ROM image.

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
- **MAME Acorn device drivers** — register-layout facts only.
- **ARM Architecture Reference Manual** — ISA specification.

## GPL/LGPL check

No bundled file contains GPL/LGPL licence text; GPL is mentioned only in
`NOTICE` and this inventory, describing the non-bundled references above.
The generated ROM image is original hand-encoded ARM code plus original data
tables.
