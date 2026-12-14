# Event Log Component

## Description

The event log is a `printf` that is safe to call from interrupts. BTstack and lwIP callbacks run in a low-priority interrupt on core 0. Printing to USB serial from there can block, drop output and delay audio decoding.

`event_log()` only formats the message into a small ring buffer (`EVENT_LOG_LINES` = 16 messages of up to 128 characters) and does no I/O. The main loop prints the messages later with `event_log_flush()`. If the buffer is full, new messages are dropped and counted, and the count is printed with the next flush.

## Important Functions

| Function | What it does |
|---|---|
| `event_log(fmt, ...)` | Same arguments as `printf` (include the `\n`). Safe from any context: main loop, interrupt, either core. |
| `event_log_flush()` | **Main loop only.** Prints the oldest waiting message (at most one per call, to keep each loop pass short). Returns true if it printed something. |
