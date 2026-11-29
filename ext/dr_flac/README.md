# dr_flac (vendored)

The FLAC decoder the port uses for the new voice clips (`mods/voice-clips`, read by `native/voiceclips.c`).

- What: `dr_flac.h`, the single-header FLAC decoder of [dr_libs](https://github.com/mackron/dr_libs) by David Reid (mackron), v0.13.5.
- Source: `https://raw.githubusercontent.com/mackron/dr_libs/09e1d68709127b32e74c0029e04198df6ee0b4b2/dr_flac.h`
  (commit `09e1d68709127b32e74c0029e04198df6ee0b4b2`, 2026-11-16).
- SHA-256 of `dr_flac.h`: `bd569c910a7c465e481fd50af84e2871e81e2154e30ac510d98f953cc0d5a546`.
- Unmodified.
- License: public domain (Unlicense) or MIT No Attribution, your choice: [LICENSE](LICENSE), copied from the end of the header.
- Built only in `native/flacdec.c` (`DR_FLAC_IMPLEMENTATION`, `DR_FLAC_NO_OGG`; CRC checks on), with `-isystem ext/dr_flac` so the
  repo's warning flags do not apply to it. Not in `make VANILLA=1`.
