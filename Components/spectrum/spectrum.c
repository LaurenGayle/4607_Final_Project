/*
 * Audio spectrum visualizer for the LED matrix.
 *
 * Every frame (~30 per second) the newest SPECTRUM_FFT_SIZE samples (~23 ms
 * of audio) go through a Hann window and an FFT. The FFT bins are grouped into
 * one band per matrix column, spaced logarithmically like a piano keyboard so
 * the bass gets as many columns as the treble. Each band's level in dB sets
 * the bar height.
 *
 * Timing: a 1024-point float FFT takes about 1 ms on the RP2350 (hardware
 * FPU), well within the ~23 ms of audio queued in the I2S buffers, so running
 * it from the main loop does not interrupt playback.
 */
#include <math.h>
#include <string.h>
#include "pico/stdlib.h"
#include "config.h"
#include "led_matrix.h"
#include "spectrum.h"

#define N           SPECTRUM_FFT_SIZE
#define NUM_BANDS   LED_WIDTH          /* one band per column */

#define MIN_CEILING_DB  -50.0f   /* auto-scale never zooms in further than this (keeps hiss dark) */
#define CEILING_FALL_DB  0.07f   /* auto-scale relaxes ~2 dB per second after a loud part */
#define PEAK_FALL_ROWS   0.25f   /* peak dot fall speed (rows per frame) after the hold */

static_assert((N & (N - 1)) == 0, "SPECTRUM_FFT_SIZE must be a power of 2");
static_assert(NUM_LEDS == LED_WIDTH * LED_HEIGHT, "NUM_LEDS must equal LED_WIDTH * LED_HEIGHT");

/* Newest samples (circular) */
static int16_t  samples[N];
static uint32_t write_pos;
static uint32_t new_samples;     /* added since the last frame */

/* Tables built once by spectrum_init() */
static float window[N];          /* Hann window, also scales int16 to -1..1 */
static float twiddle_cos[N / 2];
static float twiddle_sin[N / 2];
static uint16_t band_start[NUM_BANDS + 1];   /* band b = bins band_start[b] .. band_start[b+1]-1 */
static float    band_gain[NUM_BANDS];

/* FFT work buffers */
static float fft_re[N];
static float fft_im[N];

/* Display state */
static float bar[NUM_BANDS];          /* current bar height in rows */
static float peak[NUM_BANDS];         /* peak dot height in rows */
static int   peak_hold[NUM_BANDS];    /* frames left before the peak dot falls */
static float ceiling_db = MIN_CEILING_DB;
static absolute_time_t next_frame;

/* ====================================================================== */
/* Setup                                                                  */
/* ====================================================================== */

void spectrum_init(void) {
    for (int n = 0; n < N; n++) {
        window[n] = 0.5f * (1.0f - cosf(2.0f * PI_F * n / (N - 1))) / 32768.0f;
    }
    for (int k = 0; k < N / 2; k++) {
        twiddle_cos[k] = cosf(2.0f * PI_F * k / N);
        twiddle_sin[k] = sinf(2.0f * PI_F * k / N);
    }

    /* Band edges spaced evenly on a log scale between the low and high frequency.
     * Each band gets at least one FFT bin (the lowest bands are one bin each). */
    const float bin_hz = (float)SAMPLE_RATE / N;
    for (int b = 0; b <= NUM_BANDS; b++) {
        float edge_hz = SPECTRUM_FREQ_LOW *
                        powf(SPECTRUM_FREQ_HIGH / SPECTRUM_FREQ_LOW, (float)b / NUM_BANDS);
        if (edge_hz < bin_hz) edge_hz = bin_hz;   /* skip DC (bin 0) */
        int bin = (int)lroundf(edge_hz / bin_hz);
        if (bin < 1) bin = 1;                                   /* skip DC (bin 0) */
        if (b > 0 && bin <= band_start[b - 1]) bin = band_start[b - 1] + 1;
        if (bin > N / 2) bin = N / 2;
        band_start[b] = (uint16_t)bin;
    }

    /* Music has less energy per Hz at high frequencies (roughly 1/f, "pink").
     * Multiplying each band's average by its frequency makes pink noise show
     * as a flat line; the tilt adds a little extra lift for the treble. */
    for (int b = 0; b < NUM_BANDS; b++) {
        float center_hz = 0.5f * (band_start[b] + band_start[b + 1] - 1) * bin_hz;
        float octaves_from_1k = log2f(center_hz / 1000.0f);
        band_gain[b] = (center_hz / 1000.0f) *
                       powf(10.0f, SPECTRUM_TILT_DB_OCT * octaves_from_1k / 10.0f);
    }

    spectrum_reset();
    next_frame = get_absolute_time();
}

void spectrum_reset(void) {
    memset(samples, 0, sizeof samples);
    memset(bar, 0, sizeof bar);
    memset(peak, 0, sizeof peak);
    memset(peak_hold, 0, sizeof peak_hold);
    ceiling_db = MIN_CEILING_DB;
    new_samples = 0;
}

void spectrum_add_sample(int16_t sample) {
    samples[write_pos] = sample;
    write_pos = (write_pos + 1) & (N - 1);
    new_samples++;
}

/* ====================================================================== */
/* FFT (in place, radix 2)                                                */
/* ====================================================================== */

static void fft(float *re, float *im) {
    /* Reorder into bit-reversed index order */
    for (uint32_t i = 1, j = 0; i < N; i++) {
        uint32_t bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }

    /* FFT Butterfly Implementation 
    *  https://www.guitarscience.net/papers/fftalg.pdf - reference logic and code
    */
    for (uint32_t len = 2; len <= N; len <<= 1) { 
        uint32_t half = len >> 1;
        uint32_t step = N / len;
        for (uint32_t start = 0; start < N; start += len) {
            for (uint32_t k = 0; k < half; k++) {
                float wr = twiddle_cos[k * step];
                float wi = -twiddle_sin[k * step];      /* e^(-j 2 pi k / len) */
                uint32_t a = start + k, b = a + half;
                float tr = re[b] * wr - im[b] * wi;
                float ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr;
                im[b] = im[a] - ti;
                re[a] += tr;
                im[a] += ti;
            }
        }
    }
}

/* ====================================================================== */
/* Frame: FFT -> band levels -> bar heights -> LEDs                       */
/* ====================================================================== */

static void compute_bars(void) {
    /* No new audio since the last frame (paused / stopped): show silence */
    if (new_samples == 0) memset(samples, 0, sizeof samples);
    new_samples = 0;

    /* Oldest sample first, windowed */
    for (int n = 0; n < N; n++) {
        fft_re[n] = samples[(write_pos + n) & (N - 1)] * window[n];
        fft_im[n] = 0.0f;
    }
    fft(fft_re, fft_im);

    /* Power normalised so a full-scale sine wave is about 0 dB */
    const float power_scale = 16.0f / ((float)N * N);
    float level_db[NUM_BANDS];
    float loudest_db = -200.0f;

    for (int b = 0; b < NUM_BANDS; b++) {
        float sum = 0.0f;
        for (int k = band_start[b]; k < band_start[b + 1]; k++) {
            sum += fft_re[k] * fft_re[k] + fft_im[k] * fft_im[k];
        }
        int bins = band_start[b + 1] - band_start[b];
        if (bins == 0) bins = 1;
        float power = sum * power_scale / bins * band_gain[b];
        level_db[b] = 10.0f * log10f(power + 1e-12f);
        if (level_db[b] > loudest_db) loudest_db = level_db[b];
    }

    /* Auto-scale: the top row follows the loudest band, then slowly relaxes */
    if (loudest_db > ceiling_db) {
        ceiling_db = loudest_db;
    } else {
        ceiling_db -= CEILING_FALL_DB;
        if (ceiling_db < MIN_CEILING_DB) ceiling_db = MIN_CEILING_DB;
    }
    const float floor_db = ceiling_db - SPECTRUM_RANGE_DB;

    for (int b = 0; b < NUM_BANDS; b++) {
        float target = (level_db[b] - floor_db) / SPECTRUM_RANGE_DB * LED_HEIGHT;
        if (target < 0.0f) target = 0.0f;
        if (target > LED_HEIGHT) target = LED_HEIGHT;

        /* Bars jump up instantly and fall smoothly */
        bar[b] -= SPECTRUM_FALL_ROWS;
        if (target > bar[b]) bar[b] = target;
        if (bar[b] < 0.0f) bar[b] = 0.0f;

        /* Peak dot: sits on the highest point, waits, then drifts down */
        if (bar[b] >= peak[b]) {
            peak[b] = bar[b];
            peak_hold[b] = SPECTRUM_PEAK_HOLD;
        } else if (peak_hold[b] > 0) {
            peak_hold[b]--;
        } else {
            peak[b] -= PEAK_FALL_ROWS;
            if (peak[b] < 0.0f) peak[b] = 0.0f;
        }
    }
}

/* Green at the bottom -> yellow in the middle -> red at the top */
static void row_color(int y, uint8_t *r, uint8_t *g) {
    float t = (float)y / (LED_HEIGHT - 1);
    *r = t < 0.5f ? (uint8_t)(510.0f * t) : 255;
    *g = t < 0.5f ? 255 : (uint8_t)(510.0f * (1.0f - t));
}

static void draw_bars(void) {
    led_clear();
    for (int x = 0; x < NUM_BANDS; x++) {
        int lit = (int)(bar[x] + 0.5f);
        for (int y = 0; y < lit; y++) {
            uint8_t r, g;
            row_color(y, &r, &g);
            led_set_pixel(x, y, r, g, 0);
        }
        int peak_row = (int)(peak[x] + 0.5f) - 1;
        if (peak_row >= lit) {
            led_set_pixel(x, peak_row, 255, 255, 255);
        }
    }
}

bool spectrum_update(void) {
    if (!time_reached(next_frame)) return false;
    next_frame = make_timeout_time_ms(SPECTRUM_FRAME_MS);

    compute_bars();
    draw_bars();
    led_show();
    return true;
}
