# Audio Component
## Description

The audio component turns the compressed Bluetooth audio stream into sound from the speakers:

```
A2DP packets -> skip RTP header -> SBC decoder -> PCM ring buffer -> volume gain -> I2S -> MAX98357A amplifiers
```

- **Decoding.** Each A2DP media packet from BTstack is decoded from SBC to 16-bit stereo PCM and pushed into a ring buffer (`RING_FRAMES` = 16384 frames, about 370 ms).
- **Prebuffering.** Playback starts only once the buffer is half full (`PREBUFFER_FRAMES`), and pauses to refill if it runs dry, which avoids stutter.
- **Clock drift.** The phone's clock and the Pico's I2S clock never match exactly. When the buffer is too full, one frame is skipped; when it is too empty, one frame is repeated. This is inaudible and keeps latency steady.
- **Volume.** Samples are scaled by a software gain based on `volume` (up to `MAX_GAIN_PERCENT` at volume 10).
- **Visualizer feed.** Every sample sent to the speakers is also passed (as mono) to the spectrum component.

The ring buffer has one producer (the BTstack interrupt) and one consumer (the main loop), so it needs no lock.

## Important Functions

| Function | What it does |
|---|---|
| `audio_init()` | Sets up I2S output (DMA channel 0, PIO0 SM0). Call before `led_init()`. Returns the I2S buffer pool. |
| `pump_audio(pool)` | Moves decoded PCM into free I2S buffers, applying volume and drift correction. Call every main-loop pass. |
| `media_init()` | Starts the SBC decoder for a new stream and empties the buffer. |
| `handle_media_packet()` | BTstack media handler: decodes one A2DP packet into the ring buffer. |
| `audio_stream_pause()` | Drops buffered audio; the decoder stays ready. |
| `audio_stream_stop()` | Stops the decoder and drops buffered audio. |
| `audio_print_stats()` | Prints buffer statistics (underruns, I2S starvation) to serial while a stream is active. |
