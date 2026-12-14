# FFT Spectrum Component

## Description

The spectrum component draws a live audio visualizer on the LED matrix (mode 3):

```
samples -> last 1024 samples -> Hann window -> FFT -> 16 log-spaced bands -> dB -> bar heights -> LED matrix
```

- The audio component passes in every sample that goes to the speakers, so the bars match what you hear (including volume).
- About 30 times a second (`SPECTRUM_FRAME_MS`), it runs a 1024-point FFT (about 43 Hz per bin at 44.1 kHz).
- The FFT bins are grouped into 16 bands spaced logarithmically from 50 Hz (left column, bass) to 16 kHz (right column, treble), one band per column.
- Loudness is converted to dB, with a tilt of 1.5 dB per octave, because music has weaker highs. The scale adjusts itself, so quiet and loud songs both fill the matrix.
- Bars fall smoothly and peak dots hold briefly before dropping. Colors change with the row height.

Tuning values (frequency range, dB range, fall speed, peak hold) are in `config.h`.

## Important Functions

| Function | What it does |
|---|---|
| `spectrum_init()` | Builds the window, twiddle-factor and band tables. Call once at startup. |
| `spectrum_add_sample(sample)` | Adds one mono sample. Called by `pump_audio()` for every sample sent to the speakers. |
| `spectrum_update()` | Call every main-loop pass. Every `SPECTRUM_FRAME_MS`, runs the FFT, draws the bars and sends the frame. Returns true if a new frame was drawn. If no samples arrived (paused or disconnected), the bars fall to zero. |
| `spectrum_reset()` | Clears the bars and peaks, for example when switching into spectrum mode. |
