# Space Suite

**Version 0.2.1** · GPL-3.0-or-later

Includes a full preset browser: factory presets plus your own saved, duplicated,
imported and exported presets.

Reverb, delay and modulation in one CLAP + LV2 plugin for Linux, and CLAP +
VST3 + AUv2 on macOS. Space Suite puts the three “time and movement” jobs
into one fixed chain, using the same panel language as Comp Suite and Patina.

- **REAPER embedded mixer UI:** the CLAP build exposes `cockos.reaper_embedui`
  as a responsive TCP/MCP mixer strip with live values, meters and drag/click
  editing, and double-click opens the full floating editor.

![Space Suite — Reverb page](docs/reverb.png)

![Space Suite — Space Ghost preset](docs/space-ghost.png)

## Signal flow

```text
Input trim
  → Modulation (Chorus / Flanger / Phaser / Dimension)
  → Delay (Digital / Tape / Analog / Ping-Pong)
  → Reverb (Plate / Room / Hall / Spring)
  → Output trim → Output
```

Each section has its own `ON` and `MIX`; the page tabs only choose which
controls are on screen. The header chain strip shows the current section
states and lets you switch them directly.

## Pages

### Reverb

- **Plate**, **Room**, **Hall**, **Spring**.
- Size, Decay, Pre-delay, Tone, Width, Duck, Mix.
- **Freeze** holds the tail without a new input.

### Delay

- **Digital**, **Tape**, **Analog**, **Ping-Pong**.
- Tempo divisions (1/1 … 1/32, dotted 1/8) or free time. Sync uses the manual BPM knob in 0.1.0; host tempo sync is planned for 0.2.
- Feedback, Tone, Mod, Width, Duck, Mix.
- The current division or free-time value is shown under the time knob.

### Mod

- **Chorus**, **Flanger**, **Phaser**, **Dimension**.
- Rate, Depth, Feedback, Width, Mix.
- A small animated LFO display shows rate, depth and stereo width.

## Global controls

Input, Output, Mix, Bypass, and the chain enable buttons. The input and output
meters are stereo, with the page accent colour. While a knob is dragged, the
footer shows its exact value.

## Presets

The factory bank covers Plate, Room, Hall, Spring, Delay, Mod, Ambient, Vocal,
Drums and Mix Bus. **Space Ghost** is the mandatory vocal preset: big bright
plate, dotted tape repeat, wide Dimension movement. It does not make you the
actual Space Ghost, but it gets close.

## 0.2.0

- Delay sync follows the host tempo in CLAP and LV2 (`time:Position`), with a
  manual BPM fallback. The BPM control hides when host sync is active.
- Spring reverb gained a dedicated short dispersive allpass tail and stronger
  damping for a more spring-like chirp.
- Fixed LV2 unit metadata (`%`, dB, Hz, ms, BPM).
- User preset saving is implemented; factory and user presets share the same
  browser.

## REAPER embedded mixer UI

The CLAP build implements REAPER's `cockos.reaper_embedui` inline editor
extension for TCP and MCP mixer slots:

- **Responsive strip:** below 140 px it lays out a single scrollable column
  with large controls and live values beside them; at 140 px and wider it
  switches to a compact three-column grid. A scrollbar appears whenever the
  strip is taller than the slot.
- **Signal-order modules:** INPUT, MOD, DELAY, REVERB and OUTPUT, with power
  in the header, every parameter reachable, short knob labels, and output
  meters beside the output fader.
- **Main-panel look and formatting:** the faceplate gradient, header, knob
  caps and module accents mirror the main panel skin, and every live readout
  and drag bubble uses the same value formatting as the CLAP/LV2 parameters.
- **Interaction:** drag knobs and the output fader, wheel to nudge controls or
  scroll the strip, click pills to toggle or cycle modes/divisions, and
  double-click anywhere to open the full editor in its own floating window.
  Edits flow back through the shared parameter state and ask the host to
  process on the next block.

## Build

On Linux this requires CMake 3.16+, a C++17 compiler, Cairo, FreeType, X11 and
the LV2 development headers. `lilv` is optional for the LV2 host test. On
macOS the editor uses Cocoa instead of X11, LV2 is skipped, and the build
produces CLAP, VST3 and AUv2 bundles.

```sh
git submodule update --init --recursive
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

Install for the current user:

```sh
cmake -S . -B build \
  -DCLAP_DIR="$HOME/.clap" \
  -DLV2_DIR="$HOME/.lv2"
cmake --build build -j
cmake --install build
```

`~/.clap` and `~/.lv2` are the per-user plugin directories most hosts scan.

On macOS, install the toolchain with
`brew install cmake pkg-config cairo freetype dylibbundler`, then configure
with `-DCMAKE_OSX_ARCHITECTURES=arm64` (or `x86_64`). The build writes
`build/clap/SpaceSuite.clap`, `build/vst3/SpaceSuite.vst3` and
`build/au/SpaceSuite.component`.

## Status

0.1.0 is the first complete build: three pages, four reverb modes, four delay
modes, four modulation modes, factory presets, LV2 and CLAP, and the Comp Suite
panel chrome. Future work: Spring model refinement, convolution/IR reverb
mode, and user preset saving.

## Licence

GPL-3.0-or-later. The UI skeleton is adapted from Comp Suite; the reverb from
Vocal Suite; the delay from Amp Suite. See `THIRD_PARTY_NOTICES.md`.
