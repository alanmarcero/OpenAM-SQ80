# OpenAM-SQ80

Hardware-level, clean-room cross-platform emulator of the **1987 SQ-80** 8-track multitimbral Cross-Wave hybrid synthesizer with expanded **24-voice** polyphony (3× stacked 8-voice hardware mainboards in ROM mode and 24 voices in standalone synth mode), built with C++20 and JUCE 8.

- **Windows x64:** VST3, CLAP, Standalone
- **macOS Universal (`arm64` + `x86_64`, macOS 11.0+):** VST3, AU, CLAP, Standalone, PKG installer
- **Linux x64:** VST3, LV2, CLAP, Standalone (`.zip` archive)

> **Unofficial preservation notice:** OpenAM-SQ80 is an independent, clean-room, open-source preservation project. **No proprietary ROM images are distributed in this repository**; supply your own legally obtained SQ-80 ROM dumps.

## Screenshots

![OpenAM-SQ80 front panel](docs/screenshots/preview.png)

[Install plugins with OpenVST Manager](https://github.com/alanmarcero/alan-m-OpenVSTManager/releases/latest) | [All plugins at alanmarcero.com/plugins](https://alanmarcero.com/plugins)

![OpenAM-SQ80 with expanded voice programmer deck](docs/screenshots/expanded.png)

## Architecture Highlights

- **Motorola MC68B09E (`2.000 MHz`):** Clean-room, zero-JUCE CPU core (`src/hw/Cpu6809e.h/.cpp`) covering Page 1/2/3 opcodes, indexed indirect & PCR addressing, `MUL`, `DAA`, `SEX`, `ABX`, `PSHS/PULS/PSHU/PULU`, `CWAI`, `SYNC`, `SWI/SWI2/SWI3`, `FIRQ`, `IRQ`, and edge-triggered `NMI`.
- **ES5503 DOC (`8.000 MHz`, `38,461.54 Hz` scan rate across 24 active oscillators):** Verified 1-slot `CA3` pipeline shift (`(N - 1) mod active` bit 7), `(CA3 << 1) | BS` 256 KB wave-ROM bank order (`[2202, 2204, 2203, 2205]`), `0x00` halt sentinel in all modes, sync-AM & swap modes, and 8-channel multiplexed ADC (pitch/mod wheels, data slider, CV pedal, battery check, filter autotune feedback).
- **MC68681 / SCN2681 DUART (`4.000 MHz`):** Dual UART (`31,250 bps` MIDI on Ch A, `62,500 bps` KPC on Ch B), exact `1,000.000 Hz` timer tick, and active-low `SOPBC`/`ROPBC` bank-select polarity.
- **24-voice polyphony (3× stacked mainboards & 24× `CEM3379` analog voices):** Three synchronized 8-voice hardware mainboards (primary board 0 owns the VFD, front panel, NVRAM, and SysEx readback; boards 1–2 wake on demand when polyphony exceeds 8 voices) with AD7524 `CV_MUX`, 4-pole resonant low-pass filter, VCA (`DCA4`), stereo panning, and exact boxcar zero-order-hold resampling (or switchable interpolated mode via Extended Settings).
- **KPC v1.50 & 2×40 14-segment `NEC FIP80B5R` VFD HLE:** Verified against live SQ-80 OS v1.80 execution, including `$FB` KPC escape routing, `$FA`/`$F9` underline spans, and 4-pass additive Kawase phosphor bloom.
- **SysEx, NRPN & Zero-ROM fallback:** Full `F0 0F 02 <ch> <cmd> ... F7` (`$01` single, `$02` 40-patch bank, `$0E` virtual button, `$10`/`$11` data slider), virtual `CART A` / `CART B` slots, MIDI NRPN (`CC 98/99` + `CC 6/96/97`), **`Alan M Bank A`** (`presets/Alan_M_SQ80_Bank_A.syx`, 40 translated patches from Alan Marcero's Prophet '08, Slim Phatty, JP-08, and SH-01A banks loaded on startup), the bundled factory v1.80 40-patch bank (`presets/sq80_factory_v180.syx`), and a clean-room 24-voice, 75-wave synthesized fallback engine so the plugin makes tuned sound before ROMs are loaded.
- **UI, Analog Unison & Integrated Programmer Deck:** Authentic 1987 SQ-80 front panel with `OPENAM` lip badge, Analog Unison strip (`UNISON`, `ANALOG`, `VOICES`, `DETUNE`, `SPREAD`), all 51 verified buttons, 61-key velocity + vertical-drag polyphonic aftertouch keybed, twin wheels, 3.5" floppy bay, cartridge slot, and a collapsible programmer deck exposing every voice parameter with live waveform previews and 4 draggable 3-level/4-time envelope graphs.

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/SYSEX.md](docs/SYSEX.md) for verified hardware memory maps, register polarity, button IDs, and 102-byte patch bit-packing.

## Bring Your Own ROMs (BYOROM)

Provide the SQ-80 OS + wave ROMs as loose files or inside a `.zip` archive (identified by CRC32 / size / signature, not filename).

### Primary OS v1.80 7-chip set

| Chip | Size | CRC32 | Notes |
| --- | ---: | --- | --- |
| `sq80rom.low` | 32 KB | `97ecd9a0` | OS v1.80 low EPROM (required) |
| `sq80rom.hig` | 32 KB | `f83962b1` | OS v1.80 high EPROM (required) |
| `2202.bin` | 64 KB | `dffd538c` | Wave ROM bank 0 (required) |
| `2204.bin` | 64 KB | `4937c6f7` | Wave ROM bank 1 (required) |
| `2203.bin` | 64 KB | `9be8cceb` | Wave ROM bank 2 (required) |
| `2205.bin` | 64 KB | `0f917d40` | Wave ROM bank 3 (required) |
| `sq80_kpc_150.bin` | 32 KB | `8170b728` | Optional MC68HC11 KPC v1.50 EPROM |

Combined 256 KB wave ROM `SQ80m voice rom 020.bin` (CRC32 `8734b7f7`, already ordered `[2202, 2204, 2203, 2205]`) and OS v1.50 (with a checksum warning on `SQ80_1.5.0_LO_BF8D.BIN`) are also recognized.

### Discovery order

Use the **LOAD ROM** button, drag-and-drop a `.zip` / folder / `.bin` onto the window, or place files in any of these paths (skipped when `--norom` or `OPENAM_SQ80_NOROM=1` is set):

1. Previously saved path
2. `<Documents>/OpenAM-SQ80/ROMs/`
3. `<Documents>/OpenAM-SQ80/roms/`
4. `<Documents>/Alan Marcero/OpenAM-SQ80/ROMs/`
5. `<cwd>/roms/`
6. `<plugin_or_exe>/roms/` and `<plugin_or_exe>/`
7. `<Downloads>/`

## Building & Testing

```bash
# Configure (fetches JUCE 8.0.9 + clap-juce-extensions, or pass local paths)
cmake -B build -DCMAKE_BUILD_TYPE=Release \
  -DOPENAM_SQ80_JUCE_DIR=/path/to/JUCE \
  -DOPENAM_CLAP_DIR=/path/to/clap-juce-extensions

# Build plugins, tests, and screenshot tool (serialize builds to avoid RAM spikes)
cmake --build build --config Release --parallel

# Run CTest suites (ROM-dependent tests skip cleanly when no dump archive is found)
ctest --test-dir build --output-on-failure
```

Optional CMake flags:
- `-DOPENAM_SQ80_TRADEMARK_FREE=ON` - replace third-party faceplate branding.
- `-DOPENAM_SQ80_EMBED_ROM_DIR=/path/to/roms` - local-only ROM embedding (never publish or commit).
- `OPENAM_SQ80_DUMP_DIR=/path/to/dumps` - point hardware tests at your local SQ-80 dump archive.

## License

Distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** — see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md). Bundled UI fonts under `fonts/` are licensed under the SIL Open Font License 1.1 (`fonts/OFL-*.txt`).

- Historical/community third-party `.syx` banks under `presets/` are excluded from the AGPL-3.0 source grant; see [`presets/README.md`](presets/README.md).
