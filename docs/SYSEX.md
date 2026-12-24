# OpenAM-SQ80 SysEx & 102-Byte Patch Format

All ESQ-1 / SQ-80 SysEx frames use LSN-first nibblization (`byte & 0x0F`, then `(byte >> 4) & 0x0F`)
with **no checksum**:

```text
F0 0F 02 <ch:0..15> <cmd> <payload...> F7
```

## Supported Commands

| Cmd | Length | Meaning |
| --- | ---: | --- |
| `$01` | 210 B | Single Program Dump (102 raw bytes = 204 nibbles -> edit buffer `$0D30`) |
| `$02` | 8,166 B | All-40 Program Bank Dump (4,080 raw bytes = 8,160 nibbles -> `$1010..$1FFF`) |
| `$0E` | 7 B | Virtual front-panel button press (`<buttonCode>`) |
| `$10` / `$11` | 7 B | Data entry slider value (`0..127`) |

## 102-Byte Program Control Block (Verified Against Live OS v1.80 VFD)

### Name (`0..5`)
6 ASCII bytes (space-padded, `0x20..0x7E`).

### Envelopes (`6..45`, 4 x 10 bytes: ENV1=6, ENV2=16, ENV3=26, ENV4=36)
| Offset | Field | Encoding |
| ---: | --- | --- |
| `+0` | `L1` | Signed `-63..+63` shifted left 1 (`(val << 1) & 0xFE`) |
| `+1` | `L2` | Signed `-63..+63` shifted left 1 |
| `+2` | `L3` | Signed `-63..+63` shifted left 1 |
| `+3` | `T1` | Unsigned `0..63` (bits `5..0`) |
| `+4` | `T2` | Unsigned `0..63` (bits `5..0`) |
| `+5` | `T3` | Unsigned `0..63` (bits `5..0`) |
| `+6` | `T4` / `2R` | Bits `5..0` = `T4` (`0..63`); bit `7` = SQ-80 2nd release (`R`) |
| `+7` | `LV` | Bits `7..2` = `0..63`; bits `1..0` are kept as read (bit `0` = linear/exponential flag) |
| `+8` | `T1V` | Unsigned `0..63` (bits `5..0`) |
| `+9` | `TK` | Unsigned `0..63` (bits `5..0`) |

### LFOs (`46..57`, 3 x 4 bytes: LFO1=46, LFO2=50, LFO3=54)
| Offset | Field | Encoding |
| ---: | --- | --- |
| `+0` | `FREQ` / `WAV` | Bits `5..0` = `0..63`; bits `7..6` = `0:TRI, 1:SAW, 2:SQR, 3:NOI` |
| `+1` | `L1` / `MOD[3:2]` | Bits `5..0` = `L1` (`0..63`); bits `7..6` = high 2 bits of `MOD` source |
| `+2` | `L2` / `MOD[1:0]` | Bits `5..0` = `L2` (`0..63`); bits `7..6` = low 2 bits of `MOD` source |
| `+3` | `DELAY` / `HUM` / `RST` | Bits `5..0` = `0..63`; bit `6` = `HUMAN`; bit `7` = `RESET` |

### Oscillators & DCAs (`58..87`, 3 x 10 bytes: OSC1=58, OSC2=68, OSC3=78)
| Offset | Field | Encoding |
| ---: | --- | --- |
| `+0` | `OCT` / `SEMI` | `(oct + 3) * 12 + semi` (`0x24 = 36` is `OCT=+0 SEMI=00`) |
| `+1` | `FINE` | Bits `7..3` = `0..31` |
| `+2` | `MOD1` / `MOD2` | Low nibble = `MOD1` (`0..15`); high nibble = `MOD2` (`0..15`) |
| `+3` | `MOD1 AMT` | Signed `-63..+63` shifted left 1 |
| `+4` | `MOD2 AMT` | Signed `-63..+63` shifted left 1 |
| `+5` | `WAVE` | `0..74` (`0=SAW .. 74=DRUMS5`) |
| `+6` | `DCA ON` / `LVL` | Bit `7` = output enable; bits `6..1` = level (`0..63`) |
| `+7` | `DCA MOD1/2` | Low nibble = `MOD1`; high nibble = `MOD2` |
| `+8` | `DCA M1 AMT` | Signed `-63..+63` shifted left 1 |
| `+9` | `DCA M2 AMT` | Signed `-63..+63` shifted left 1 |

### Filter, DCA4, Modes, Split/Layer & Pan (`88..101`)
| Byte | Bits `6..0` / Nibbles | Bit `7` Mode Flag |
| ---: | --- | --- |
| `88` | Bits `6..1` = `DCA4` (`ENV4`) amount `0..63` | `AM` (OSC1 -> DCA2) |
| `89` | Bits `6..0` = `VCF FREQ` `0..127` | `SYNC` (OSC1 -> OSC2) |
| `90` | Bits `4..0` = `VCF RES (Q)` `0..31` | - |
| `91` | Low nibble = `VCF MOD1`, high nibble = `VCF MOD2` | (part of `MOD2`) |
| `92` | Bits `6..0` = `VCF MOD1 AMT` (7-bit signed `-63..+63`) | `VC` (voice restart) |
| `93` | Bits `6..0` = `VCF MOD2 AMT` (7-bit signed `-63..+63`) | `MONO` |
| `94` | Bits `6..1` = `VCF KEYBD` `0..63` | `ENV` (env restart) |
| `95` | Bits `5..0` = `GLIDE` `0..63` | `OSC` (osc restart) |
| `96` | Bits `6..0` = `SPLIT-KEY` MIDI note (`0..127`) | `SPLIT DIR` |
| `97` | Bits `6..0` = `LAYER` program index | `LAYER ON` |
| `98` | Bits `6..0` = `SPLIT` program index | `SPLIT ON` |
| `99` | Bits `6..0` = `SPLIT-LAYER` program index | `SPLIT-LAYER ON` |
| `100` | Bits `7..4` = `PAN` (`0..15`, `8` = center); bits `3..0` = `PAN MOD SRC` | (part of `PAN`) |
| `101` | Bits `6..0` = `PAN MOD AMT` (7-bit signed `-63..+63`) | `CYC` (envelope cycle / no sustain hold) |

## Modulation Sources (`0..15`)
`0:LFO1, 1:LFO2, 2:LFO3, 3:ENV1, 4:ENV2, 5:ENV3, 6:ENV4, 7:VEL, 8:VEL-X, 9:KBD, 10:KBD2, 11:WHEEL, 12:PEDAL, 13:XCTRL, 14:PRESS, 15:*OFF*`
