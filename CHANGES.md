# OpenAM-SQ80 changes

## 1.0.9
- Added top-level MIDI Learn and MIDI Unlearn items to every parameter right-click menu (including Analog Unison and envelope node group menus) with an in-editor MIDI Learn banner and Esc or click-to-cancel.
- Ignored MIDI Channel Mode Messages (CC 120-127) during MIDI Learn, routed learned Analog Unison CCs live into DSP and UI, and synced unlearn and override clears immediately to audio.

## 1.0.8
- Switched Windows builds to `ClangCL` (`/O2 /clang:-O3`), added `6809E` direct ROM/RAM and banked-memory fast paths across all 3 stacked mainboards, added bounded audio-thread lock spin-retry, and pre-allocated state serialization buffers outside `boardMutex_`.

## 1.0.7
- Added a 20 px bottom version footer bar showing the plugin version in the bottom-right corner across collapsed, expanded, and keybed-hidden views without overlapping the status strip, controls, or resize grip.

## 1.0.6
- Raised polyphony to 24 voices in both the clean-room standalone engine and hardware ROM mode (3× stacked 8-voice mainboards with on-demand wake for boards 1–2, note-to-board ownership tracking, mono routing to board 0, and unchanged single-voice loudness).
- Fixed Windows CI validation and release packaging to target the `Release` VST3, CLAP, and Standalone artefacts explicitly and fail on `pluginval` errors or empty VST3 binaries.

## 1.0.5
- Wired the DUART `IP2` cartridge-present line and 8 KB EEPROM cartridge image builder so faceplate `Cart A` and `Cart B` program selections update the edit buffer and toolbar immediately.
- Improved `75%` zoom status-strip legibility, widened the `A>B` toolbar button, and released mouse notes and pitch bend when hiding the keybed.
- Direct value entry parses formatted parameter values, popup menus anchor to their target controls, and resetting to default clears active MIDI CC overrides.

## 1.0.4
- ENV 4 (DCA4) levels L1, L2 and L3 cover the full bipolar hardware range (-63 to +63). Before, the host parameter and editor deck stopped at 0 to +63. Saved sessions keep their existing 0 to +63 levels and CC mapping ranges.

## 1.0.3
- With the ROM, a program chosen with a faceplate soft button reaches the plugin: the toolbar, the deck and the host values follow it, and deck edits change that program. Before, the plugin stayed on the previous program, and a deck edit changed the previous program instead.
- Right-click and Alt-click on a top-bar button do nothing. Before, they ran the button: for example, KEYS hid the keybed and > stepped to the next patch.
- The top-bar buttons show their tooltips. Before, no tooltip showed.

## 1.0.2
- With the ROM, All Notes Off (CC 123) and All Sound Off (CC 120) end held notes and lift the sustain pedal. The firmware ignores both messages, so held notes kept sounding. Without the ROM, CC 120 silences the plugin at once (a note still sounded 20 ms later).
- With the ROM, the Panic button ends held notes and lifts the sustain pedal (it sent only CC 120, which the firmware ignores).
- Notes start at their position in the host block (they started at the beginning of the block, up to 42.7 ms early at 2048 samples).
- In ROM mode, note timing no longer depends on the host buffer size.
- Patch loads keep the low bits of each envelope level, which hold the linear/exponential flag (manual p. 202). Every load cleared them, and 36 of the 40 factory patches set them.
- Voice pan follows the linear law in the CEM3379 datasheet: a centered voice keeps its level, and a hard-panned voice is 3 dB louder (the equal-power law gave both the same level).
- The SoftClip limiter passes audio below 0.70 of its ceiling unchanged.
- Without the ROM, KYBD and KYBD2 are no longer swapped, and the LFO square wave stays positive, as the manual gives.
- The plugin reports a 146 s tail, which covers the longest release (T4 63) and the Post-FX ring, so offline bounces keep the whole ring (it reported 0.5 s).
- Right-click or Alt-click on an envelope node opens the parameter menu for its time and level.
- The ANALOG quick menu has a Lock / MIDI CC item for the unison model, body and vintage parameters.
- Switch parameters such as Unison restore as fully on or off when a session loads.
- In the Standalone, Rec WAV records the output and the metronome clicks.
- Extended Settings no longer shows the Master Tune A4 and Show Tooltips controls, which had no effect.
- Standalone crash recovery checks the settings file the app writes, and validator runs no longer overwrite the last-session file.
