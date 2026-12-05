# Grain Shaper

Two plug-ins from one codebase:
- **Grain Shaper** - instrument (MIDI tracks): play a loaded sample as grains or as a sampler.
- **Grain Shaper FX** - audio effect (audio tracks, or after an instrument on a MIDI track): the same engine and
  rhythm lanes applied live to the track's own sound (12 s input buffer, Position = how far back, Hold, Dry/Wet Mix).

Granular sampler instrument (VST3 / AU / Standalone, Apple Silicon) with a ShaperBox-style rhythm editor.

Drag a sample onto the waveform (or click **Load Sample**) and play it from MIDI. The sample is embedded in your
Ableton project, so it reopens even if the original file moves.

## Controls (checkpoint 1)
- **Waveform**: click/drag to set the grain position; drag the triangle handles to set the region. Orange dots are live grains.
- **Grain**: Position, Scan (Freeze / Forward / Backward / Ping-Pong) and Scan Speed, Spray, Size (5 ms – 1 s),
  Density (1 – 200 grains/s), Window (Smooth / Tukey / Triangle / Hard), Reverse probability.
- **Pitch**: Pitch, Fine, Random pitch, Key Track (C3 = original pitch).
- **Space**: Pan Spread, Width. **Envelope**: ADSR. **Filter**: LP / HP / BP, Cutoff, Resonance. **Output**: Volume.

## Rhythm section (checkpoint 2)
- Lanes: **Volume, Position (moves the playhead), Pitch, Filter, Pan, Density, Trigger**. Each has On, Rate (or Free Hz), Grid, Depth, Smooth and a HALion-style Slope.
- Click a lane tab's dot, or double-click the tab, to switch the lane on/off.
- **Trigger** lane: grains only start on the drawn hits; Repeats ratchets each hit.
- **Edit** menu: copy, paste, invert, reverse, shift, randomize.
- Rates: 8 bars to 1/32, including dotted (D) and triplet (T). Swing. Mode: **Sync** (follows Ableton) or **Retrigger** (restarts on each new note).
- **Point** tool: click to add, drag to move, double-click to delete, Alt-drag/right-drag a segment to bend it, Shift = no snap.
- **Draw** tool: paint step blocks on the grid.
- **Shapes**: basic LFO shapes, ShaperBox-style gates/pumps/stairs, HALion Sonic-style step modulator (with slope) and trance gates.
- **Presets**: Playhead, Pitch, Filter, Gate, Combo and HALion-style groups; **Save** stores your own in `~/Music/Grain Shaper/Rhythms`.
- A Filter lane switches the filter to Low Pass if it is set to Off.

## Roadmap
1. ✅ Sample + granular engine + basic UI
2. ✅ Rhythm editor: 6 lanes, tempo sync, shapes, presets
3. ✅ Grain trigger lane, free-Hz rates, slope, edit tools, 67 shapes, 45 presets

Full user guide: see the Grain Shaper User Guide doc.
4. Patterns, presets, visuals, CPU polish

## Build
CI builds on every push to `main` and publishes the zip as the `latest` release.
Locally: `cmake -B build -DGS_BUILD_TESTS=ON && cmake --build build --config Release`.
