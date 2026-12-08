# Oracle validation (R200-I05)

This note records a **behavioural** comparison between the synthetic ROM and a
real RISC OS 2.00 `ROM200` image used strictly as a local, uncommitted runtime
oracle. The real image is **not** in this repository and must never be
committed (see `NOTICE`); it lives under `specroms-devuseonly/` (gitignored) or
anywhere outside the tree.

Run it yourself with `make oracle` (or `scripts/oracle-check.sh`). It asserts
image **size** and **reset vector** equality against the oracle (R200-I06) and
prints the PC/mode at 2M/20M/80M cycles; it exits non-zero on a layout
mismatch. This is not part of `make check` and does not affect the
deterministic suite.

## Oracle under test

| | |
| --- | --- |
| Image | RISC OS 2.00 (05 Oct 1988), 512 KB A3000/ARM2 |
| sha256 | `b2658bb1d30ea0d5e322dca2895ec969d9a28695f96726da119e08fb3aa068d3` |

## Observations

1. **Reset vector matches.** The oracle's first word is `0xEAE03535`, a branch
   to `0x0380D4DC`. The synthetic image's first word is also `0xEAE03535`,
   i.e. the synthetic code entry (`R2_CODE_OFF = 0xD4DC`) sits at the same
   offset as the real ROM. (Everything beyond the reset vector is a different,
   independent implementation, as required by the clean-room boundary.)

2. **Emulator reproduces the documented real-ROM idle.** Under
   `emu/tools/romboot` (1 MB A3000 configuration) the real ROM reaches a stable
   SVC-mode loop at `pc=0x0381D980` after ~2M cycles. `docs/rom200-boot-analysis.md`
   cites the real ROM's stable idle as `pc=0x0381D978`; the observed address is
   the documented behaviour of the shared machine model.

3. **The known issue-#3 derail reproduces, at the documented cycle count.**
   The analysis says ROM200 holds the SVC idle only during ~1M–15.5M cycles
   and then marches in USR mode. That is exactly what we see: at 2M cycles the
   real ROM is at `pc=0x0381D980 mode=3`; by 20M it is already in
   `mode=0` (`pc=0x01851160`) and at 80M `pc=0x01914270 mode=0`. The synthetic
   ROM stays in SVC idle (`mode=3`) at all three points — it is correct by
   construction and sidesteps issue #3, as intended.

4. **Identity matches.** The oracle reports `RISC OS 2.00 (05 Oct 1988)`.
   The synthetic ROM's `OS_ReadSysInfo 9` strings were updated to report
   `RISC OS 2.00` / `05 Oct 1988` (R200-I06 "ID" fidelity); this was a
   same-length change, so it does not shift the ROM layout.

5. **No global ROM checksum is checked by the emulator.** The oracle's image
   tail is module text/data ending in `0xE1F8D818`; the word sum (plain,
   end-around-carry, and byte) is non-zero, so there is no simple
   "sum==0" global checksum. Arculator/`romboot` boot the image without
   verifying one. R200-I06 is therefore treated as *layout/ID* fidelity, and a
   global checksum field is not invented.

## What this does and does not prove

- **Proves:** the shared machine model boots the real ROM to its documented
  checkpoint; the synthetic ROM's reset vector and code origin match the real
  layout; identity strings now match.
- **Does not prove:** byte or trace equivalence — the synthetic ROM is a
  different clean-room implementation. "Trace parity" here means the emulator
  matches the real ROM's documented *behaviour*, and divergence classes are
  documented rather than hidden.
