/*
 * Configuration: pins, timings and sizes for every component.
 */
#ifndef DEMO_CONFIG_H
#define DEMO_CONFIG_H

#include <stdbool.h>
// Enable serial statistics and loop timing diagnostics
#define APP_DEBUG_STATS 1

// LCD screen
#define LCD_I2C          i2c0
#define LCD_SDA_PIN      4
#define LCD_SCL_PIN      5
#define LCD_ADDR         0x27      /* 0x3F is also tried automatically */
#define LCD_REFRESH_MS   50        /* how often the display text is re-checked */
#define LCD_RETRY_MS     1000      /* wait after an I2C error before trying again */
#define LCD_I2C_BYTE_TIMEOUT_US 50000 /* per I2C byte (~90 us normally); long enough to ride out interrupts */

// Buttons
#define BTN_VOL_UP_PIN   13
#define BTN_VOL_DOWN_PIN 15
#define BTN_MODE_PIN     14
#define DEBOUNCE_US      20000     /* 20 ms */
#define LONG_PRESS_MS    800       /* hold button this long to play / pause / fast forward / rewind */

#define NUM_MODES        3
#define VOLUME_MIN       0
#define VOLUME_MAX       10
#define VOLUME_START     5
#define VOLUME_SHOW_MS   3000      /* how long line 2 shows the volume */
#define MAX_GAIN_PERCENT 60        /* software gain at volume 10; volume 5 = 30 % (tested level) */

// Song title on the LCD
#define TITLE_MAX        96        /* longest title kept (characters) */
#define SCROLL_STEP_MS   350       /* scroll speed for long titles */
#define SCROLL_HOLD      4         /* steps to pause at the start of the title */
#define SCROLL_GAP       "   "     /* spacing between the end and the start when scrolling */

// LED matrix
#define LED_PIN          16        /* GPIO driving the matrix DIN */
#define NUM_LEDS         256       /* 16x16 matrix */
#define BRIGHTNESS       16        /* 0-255. Keep low: 256 LEDs at full white draw a lot of current */
#define LED_REFRESH_MS   100       /* static modes are resent this often, so a lost frame fixes itself */

/* Matrix geometry: how LED numbers along the data line map to (x, y).
 * In the drawing functions x = 0 is the left column and y = 0 the bottom row.
 * Default: LED 0 bottom-left, rows wired left-to-right, then right-to-left
 * (serpentine). If the spectrum looks mirrored, upside down or zig-zagged,
 * flip the settings below (the chase in LED_Matrix_Test shows the wiring path). */
#define LED_WIDTH            16
#define LED_HEIGHT           16
#define LED_SERPENTINE       1     /* 1 = every other strip runs backwards */
#define LED_WIRED_BY_COLUMNS 0     /* 1 = strips run vertically instead of horizontally */
#define LED_FLIP_X           0     /* 1 = LED 0 is on the right */
#define LED_FLIP_Y           0     /* 1 = LED 0 is on the top */

// Audio spectrum on the LED matrix
#define MODE_SPECTRUM        3     /* mode number (Mode button) that shows the spectrum */
#define SPECTRUM_FRAME_MS    33    /* ~30 frames per second */
#define SPECTRUM_FREQ_LOW    50.0f     /* left column starts here (Hz) */
#define SPECTRUM_FREQ_HIGH   16000.0f  /* right column ends here (Hz) */
#define SPECTRUM_RANGE_DB    42.0f     /* loudness range shown from bottom to top row */
#define SPECTRUM_TILT_DB_OCT 1.5f      /* dB per octave, + above 1 kHz / - below: music has weak highs */
#define SPECTRUM_FALL_ROWS   0.6f      /* how fast bars drop (rows per frame) */
#define SPECTRUM_PEAK_HOLD   15        /* frames a peak dot waits before falling */
#define PI_F 3.14159265358979323846f

// Bluetooth / audio
#define DEVICE_NAME        "Pico Speaker 00:00:00:00:00:00" /* zeros replaced with BT address */
#define SAMPLE_RATE        44100
#define SAMPLES_PER_BUFFER 256          /* stereo frames per I2S buffer */
#define NUM_I2S_BUFFERS    16
#define AVRCP_CONNECT_DELAY_MS 2000     /* connect AVRCP ourselves if the source hasn't */

#define I2S_DATA_PIN       28           /* DIN */
#define I2S_CLOCK_PIN_BASE 26           /* BCLK = GP26, LRC = GP27 */

// PCM ring buffer: 16384 stereo frames = 64 KB = ~370 ms at 44.1 kHz
#define RING_FRAMES        16384
#define PREBUFFER_FRAMES   (RING_FRAMES / 2)   /* level to reach before playback starts */
#define DRIFT_HIGH_FRAMES  (RING_FRAMES * 3 / 4)
#define DRIFT_LOW_FRAMES   (RING_FRAMES / 4)

#endif /* DEMO_CONFIG_H */


