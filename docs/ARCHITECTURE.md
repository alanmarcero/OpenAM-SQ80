# OpenAM-SQ80 Hardware Architecture

OpenAM-SQ80 emulates the digital mainboard and analog Curtis CEM3379 voice path of the
1987 Ensoniq SQ-80 8-voice, 8-track multitimbral Cross-Wave synthesizer inside the pure
C++20 static library `sq80_core` (zero JUCE dependency).

## Clocks (Verified Against OS v1.80)

| Domain | Frequency | Source / Divider | Notes |
| --- | ---: | --- | --- |
| Master / ES5503 DOC | `8.000 MHz` | Crystal | With `$60E1 = $2E` (24 active oscs), scan rate is `8,000,000 / (8 * 26) = 38,461.53846 Hz` |
| MC68B09E CPU E-clock | `2.000 MHz` | `8 MHz / 4` | Full Page 1 / Page 2 (`$10`) / Page 3 (`$11`) |
| MC68681 DUART `X1/CLK` | `4.000 MHz` | `8 MHz / 2` | `ACR = $60`, `CTUR:CTLR = $07D0` (2,000) -> `1,000.000 Hz` (1.000 ms) timer tick |
| MIDI UART (Ch A) | `31,250 bps` | External 16x (`CSRA = $EE`) | Turbo link option in Extended Settings reduces byte spacing for fast SysEx |
| KPC / VFD UART (Ch B) | `62,500 bps` | External 16x (`CSRB = $EE`) | `TxRDYB` masked in `IMR = $AB`; timer ISR `$99E6` jumps to `$99B5` to drain 1 byte/ms |

Pitch verification: bank-7 pitch table entry `b7:$7E9E = 23991` at `RES = 4` (`2^21` period)
yields `23991 * 38461.53846 / 2097152 = 439.9923 Hz`. With `SQ-BRS` (`OCT=+0`) on MIDI 69 (A4),
the firmware loads `FC = 2999`, `RES = 1` (`2^18` period) -> `440.011 Hz`. Note that the factory
`PIANO ` patch sets `OSC1 OCT = -1` (`0x18`), so MIDI 69 plays A3 (`220.005 Hz`) and MIDI 81 plays A4 (`440.011 Hz`).

## 6809E Memory Map

| Address Range | Size | Device / Backing | Notes |
| --- | ---: | --- | --- |
| `$0000..$1FFF` | 8 KB | Battery-backed OSRAM | Persisted in DAW state; cold-boot magic `00 01 02 03` at `$100C..$100F`; edit buffer `$0D30..$0D95`; 40 internal patches `$1010..$1FFF` |
| `$2000..$3FFF` | 8 KB | Cartridge slot | Bank-switched for 16 KB+ cartridges (`CART A` / `CART B`); keep DUART `IP2 = 0` when empty (`$8314` jumps to `$2000` if `IP2 == 1 && $3FFF == $55`) |
| `$4000..$5FFF` | 8 KB | DOSRAM / SEQRAM | Selected by mapper `$6C00` `D0` (see verified polarity below). DOSRAM holds the 8 voice structs at `$4070 + v * 0xE7`; SEQRAM is `8 x 8 KB = 64 KB` banked by `OP3:OP1` |
| `$6000..$63FF` | 256 regs | ES5503 DOC | 224 per-osc (`$00..$DF`) + `OSCIRQ` (`$E0`), `OSCEN` (`$E1`), `ADC` (`$E2`) |
| `$6400..$67FF` | 16 regs | MC68681 DUART | Active-low output port (`pin = ~OPR`) via `SOPBC` (`$640E`) / `ROPBC` (`$640F`) |
| `$6800..$6BFF` | - | AD7524 `CV_MUX` + motor | `v = A2:A0`; active-low strobes on `A6..A3`; `A7 = 0` latches floppy motor |
| `$6C00..$6DFF` | 1 bit | RAM mapper latch | `D0 = 0` selects banked SEQRAM; `D0 = 1` selects DOSRAM |
| `$6E00..$6FFF` | 4 regs | WD1772 FDC stub | Accessed via `DP = $6E` in OSROM low bank 2; NMI `$7719` unwinds 12-byte frame |
| `$7000..$7FFF` | 4 KB | OSROM Low (banked) | 8 banks (32 KB) selected by `OP3:OP1 = (~OPR >> 1) & 7` |
| `$8000..$FFFF` | 32 KB | OSROM High (fixed) | Reset `$830A`, IRQ `$853D`, FIRQ `$F6F8`, SWI2 `$82FF`, SWI3 `$8303`, NMI `$7719` |

## Newly Verified Register & Protocol Details (OS v1.80)

1. **Mapper `$6C00` polarity (`$D800..$D840`):** The sequencer RAM helpers execute `CLRB; STB $6C00`
   before touching banked SEQRAM at `$4000,U`, and `INCB; STB $6C00` to restore DOSRAM before returning.
   Thus **`D0 = 0` selects SEQRAM** and **`D0 = 1` selects DOSRAM** (not the inverse).
2. **Backup battery ADC channel (`$BBE7..$BC07`):** The firmware selects `OP3:OP1 = 5` (`LDD #$0E0A; STD $640E`),
   reads `$60E2` twice via `$F481`, restores bank 0 via `$A669`, and runs `CMPA #$19; BLS $BC07`.
   Values `<= $19` skip `WARNING -- BATTERY VOLTAGE IS LOW`; `Sq80Board` returns `0x10` on channel 5.
3. **KPC serial escape `$FB` and ready byte (`$86F4`, `$873E..$8766`, `b6:$77C5..$7860`):**
   - `$FB` prefixes KPC command bytes forwarded by the 1380-65003 (`$FB $F0`, `$FB $FD`, `$FB $FF`, `$FB $E5`, `$FB $D9`).
   - `$C8` displays `KEYBOARD PROCESSOR ERROR 02 / SERVICE REQUIRED`.
   - `$C7` sets `[$0014] = $8766` and displays `KEYBOARD PROCESSOR ERROR 01 / RE-CALIBRATE KEYBOARD`.
   - `$FF` (`$875C: CMPB #$FF`) sets `[$0014] = $8766` cleanly with zero error screen, and satisfies `$86EC` (`CMPB #$C0`).
4. **1380-65003 VFD underline commands (`$BBD2` and live trace):**
   - `$FA <n>` sets underline on the next `n` character cells starting at the current cursor (e.g. `$86 $FA $06` underlines `BELTOM`).
   - `$F9 <n>` clears underline on the next `n` character cells starting at the current cursor.
   - `$D6` clears display and homes cursor; `$D8` clears display, homes, and hides cursor; `$D0`/`$D1` toggle inline highlight; `$80..$CF` set cursor `0..79`.
5. **MIDI SysEx enable flag (`$00E3`):** `0` = keys only, `1` = +controllers, `2` = +PC, `3` = +song select (cold-boot default),
   `4` = `KEYS+CT+PC+SS+SX` (enables SysEx receive).
6. **ES5503 256 KB wave-ROM addressing (`$ED75..$ED92`):**
   - Linear bank index is `(CA3 << 1) | BS`, mapping `[0, 1, 2, 3]` -> `[2202, 2204, 2203, 2205]`.
   - Oscillator `N`'s `CA3` (`A17`) is stored in oscillator `(N - 1) mod activeOscs`'s control register (`$A0 + prev`) bit 7.
   - Byte `0x00` halts the oscillator in all modes; interpolated mode (`!authenticDac`) never interpolates across `0x00`.
7. **AD7524 `CV_MUX` (`$F19B..$F20E`):**
   - `$68F0 + v` (`A3 = 0`): CEM3379 Filter Cutoff
   - `$68E8 + v` (`A4 = 0`): CEM3379 Resonance (`$FF` self-oscillates during autotune)
   - `$68D8 + v` (`A5 = 0`): CEM3379 Stereo Pan
   - `$68B8 + v` (`A6 = 0`): CEM3379 DCA4 (VCA)
   - `$68F8 + v`: all mux strobes off (settling / deselect)

## Verified Front-Panel Button Map (`code = id + 2`)

| ID | Button | ID | Button | ID | Button |
| ---: | --- | ---: | --- | ---: | --- |
| `0` | SEQ | `17` | Soft Bottom 2 | `34` | Locate |
| `1` | Cart A | `18` | Soft Bottom 3 | `35` | Play |
| `2` | Cart B | `19` | Soft Bottom 4 | `36` | OSC 1 |
| `3` | Internal | `20` | Soft Bottom 5 | `37` | OSC 2 |
| `4` | 1 / SEQ 1-4 | `21` | Soft Top 5 | `38` | OSC 3 |
| `5` | 2 / SEQ 2-5 | `22` | LFO 1 | `39` | ENV 1 |
| `6` | 3 / SEQ 3-6 | `23` | ENV 2 | `40` | DCA 1 |
| `7` | 4 / Song 1-2 | `24` | Master | `41` | DCA 2 |
| `8` | Compare | `25` | Create / Erase | `42` | DCA 3 |
| `9` | Data Up | `26` | Select (Tracks) | `43` | LFO 2 |
| `10` | Data Down | `27` | Record | `44` | LFO 3 |
| `11` | Write | `28` | Storage (Disk) | `45` | Filter |
| `12` | Soft Top 1 | `29` | Edit | `46` | ENV 4 |
| `13` | Soft Top 2 | `30` | Mix-MIDI | `47` | ENV 3 |
| `14` | Soft Top 3 | `31` | Stop-Cont | `48` | DCA 4 |
| `15` | Soft Top 4 | `32` | MIDI | `49` | Modes |
| `16` | Soft Bottom 1 | `33` | Control | `50` | Split-Layer |
