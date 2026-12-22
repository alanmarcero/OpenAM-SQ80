# OpenAM-SQ80 Preset Banks

This directory contains SysEx parameter-only preset banks (`.syx`) for OpenAM-SQ80.
No proprietary OS firmware binaries or PCM wave ROM dumps are stored in this repository.

## Licensing & Provenance

Source code in this repository and `Alan_M_SQ80_Bank_A.syx` (Alan Marcero's original
translated bank) are licensed under the Mozilla Public License 2.0 (`LICENSE`).
Third-party and historical factory synthesizer patch data in this directory are
**excluded** from the repository's MPL-2.0 source license and are distributed solely
for archival and preservation interoperability with user-supplied SQ-80 hardware
or ROM images.

| File | Patches | Format | Size | SHA-256 | Provenance |
| --- | ---: | --- | ---: | --- | --- |
| `Alan_M_SQ80_Bank_A.syx` | 40 | `F0 0F 02 00 02 ... F7` (All-40 bank, LSN-first nibblized) | 8,166 B | `4c9009f4dcc8c8794eeb83a237a1f278941f7c3210df5e244ea3eae1b4ed1b8a` | Alan Marcero original translated All-Stars bank (16 Prophet '08 + 10 Moog Phatty Rev1 + 8 JP-08 + 6 SH-01A patches calibrated against Ensoniq SQ-80 OS v1.80); loaded as primary default bank on startup |
| `sq80_factory_v180.syx` | 40 | `F0 0F 02 00 02 ... F7` (All-40 bank, LSN-first nibblized) | 8,166 B | `d2586e321823c3ae31f8372e768873e0de2de998f8478233f0dfca4dd24e8087` | Standard 1987 Ensoniq SQ-80 OS v1.80 factory internal bank (`0x3000..0x3FEF`, `BELTOM` through `SQ-BEL`), parameter bytes only |
