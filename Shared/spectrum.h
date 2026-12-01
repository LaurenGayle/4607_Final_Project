/*
 * Audio spectrum visualizer for the LED matrix.
 *
 *   samples -> last SPECTRUM_FFT_SIZE samples -> Hann window -> FFT
 *           -> 16 log-spaced frequency bands -> dB -> bar heights -> LED matrix
 *
 * Column 0 (left) is the bass (SPECTRUM_FREQ_LOW), the right column the
 * treble (SPECTRUM_FREQ_HIGH). The scale adjusts itself to the loudness of
 * the music, so quiet and loud songs both fill the matrix.
 */
#ifndef DEMO_SPECTRUM_H
#define DEMO_SPECTRUM_H

#include <stdbool.h>
#include <stdint.h>

#define SPECTRUM_FFT_SIZE 1024   /* 43 Hz per FFT bin at 44.1 kHz. Must be a power of 2 */

/* Builds the window, twiddle and band tables. Call once at startup. */
void spectrum_init(void);

/* Adds one mono audio sample (call for every sample sent to the speakers). */
void spectrum_add_sample(int16_t sample);

/* Every SPECTRUM_FRAME_MS: runs the FFT on the newest samples, draws the bars
 * and sends the frame to the LED matrix. Call every main-loop iteration.
 * Returns true if a new frame was drawn. If no samples arrived since the last
 * frame (paused / disconnected) the bars fall to zero. */
bool spectrum_update(void);

/* Clears the bars and peaks (e.g. when switching into spectrum mode). */
void spectrum_reset(void);

#endif /* DEMO_SPECTRUM_H */
