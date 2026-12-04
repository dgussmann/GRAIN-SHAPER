# Grain Shaper

Granular sampler instrument (VST3 / AU / Standalone, Apple Silicon) with a ShaperBox-style rhythm editor.

Drag a sample onto the waveform (or click **Load Sample**) and play it from MIDI. The sample is embedded in your
Ableton project, so it reopens even if the original file moves.

## Controls (checkpoint 1)
- **Waveform**: click/drag to set the grain position; drag the triangle handles to set the region. Orange dots are live grains.
- **Grain**: Position, Scan (Freeze / Forward / Backward / Ping-Pong) and Scan Speed, Spray, Size (5 ms – 1 s),
  Density (1 – 200 grains/s), Window (Smooth / Tukey / Triangle / Hard), Reverse probability.
- **Pitch**: Pitch, Fine, Random pitch, Key Track (C3 = original pitch).
- **Space**: Pan Spread, Width. **Envelope**: ADSR. **Filter**: LP / HP / BP, Cutoff, Resonance. **Output**: Volume.

## Roadmap
1. ✅ Sample + granular engine + basic UI
2. Rhythm editor (Volume lane) synced to tempo
3. Position, Pitch, Filter, Density, Pan lanes; LFO mode; grain trigger lane
4. Patterns, presets, visuals, CPU polish

## Build
CI builds on every push to `main` and publishes the zip as the `latest` release.
Locally: `cmake -B build -DGS_BUILD_TESTS=ON && cmake --build build --config Release`.
