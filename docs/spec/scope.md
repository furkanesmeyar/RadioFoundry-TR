<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
<!-- Copyright (c) 2026 Furkan Esmeyar TA1XF -->

# Band scope

Tools > Scope shows a span of a band as a spectrum and a waterfall. The receiver steps across the span, one point
every few milliseconds, and reads the signal level at each: a swept scope, not an SDR. The radio's receiver chip gives
a level, not I/Q samples, so the scope shows where signals are and how strong, not what they carry.

- Switch: `CONFIG_SCOPE` (`docs/build-config.md`), off by default.
- Firmware: `core/radio/scope.c` (the sweep and its publication, no RTOS), the scope's part of `core/radio/radio_sm.c`
  (taking and giving back the receiver), its pacing in `core/radio/radio_task.c`, `core/ui/ui_scope.c` (the screen),
  `gfx_scroll_down` (`core/ui/gfx.c`). A board may offer `hal_radio_t.rx_probe`, a quick retune; without it every
  point is a whole `rx()`.
- Tests: `tests/host/scopeTest.c` (the sweep), the scope flows of `tests/host/uiFlowTest.c` (the simulator makes up a
  band with three carriers).

## 1. The sweep

| Item | Value |
|---|---|
| Points | 101 (100 steps), fewer on a panel narrower than that; at most `SCOPE_MAX_POINTS` (160) |
| Spans | 100 kHz, 250 kHz, 500 kHz, 1 MHz, 2.5 MHz (the default), 5 MHz, 10 MHz: steps of 1, 2.5, 5, 10, 25, 50, 100 kHz, so the points fall on the channel raster |
| A point | `SCOPE_STEP_MS` (4 ms): the level of the frequency tuned at the last step, then the next one tuned |
| A sweep | about 0.4 s for 101 points; the screen draws a row for each |
| Level | `hal_radio_t.status()`'s `rssi_dbm`, stored as dBm + 160 in a byte (0: not read) |

The span is moved, not cut, to stay inside the band that holds its middle (`board.bands`, the receive-only ranges
too while they are on); one wider than that band is refused.

`SCOPE_STEP_MS` comes from a bench measurement of how fast a receiver chip's level settles after a retune (a radio's
hardware page has its figures): about 2 ms there, so 4 ms leaves a margin. Every point has the same dwell, so a
slower drift of the reading after that shifts the whole sweep alike, not one point.

## 2. The receiver

`RREQ_SCOPE` with a span takes the receiver; with none it gives it back.

| While the scope runs | Behavior |
|---|---|
| Entering | The scan or dual watch stops, a reception ends, the DMR (and P25, NXDN) engine lets go, the board goes to FM. The speaker stays shut: the state stays idle |
| The poll | Returns early: no squelch, scan, APRS beacon, battery saving or codeplug reload |
| Requests | Only beeps, the volume and the settings; others are dropped. Switching off gives the receiver back first |
| PTT | Gives the receiver back to the channel, then transmits there as always |
| Dual watch | The UI doesn't ask for it again while `radio_view_t.scope` is set; it comes back when the scope ends |
| Leaving | The channel is tuned again, with its mode and squelch |

`hal_radio_t.rx_probe`, where a board has it: the receiver chip's frequency and receive state only, inside the front
end the last `rx()` switched on; another band's frequency returns false and the core calls `rx()`.

The finished sweep goes from the radio task to the UI under a sequence counter (odd while written): the UI copies it
without a lock and tries again at its next frame when the counter moved.

## 3. The screen

Tools > Scope (after Map; no number key). It opens on the channel's frequency, 2.5 MHz wide.

| Part | What it shows |
|---|---|
| Title | "Scope" and the span |
| Spectrum | A bar a point, from the noise floor up, 40 dB over it filling the area; a dotted line at the middle |
| Line | The middle frequency; the strongest point (to the kHz) and its level |
| Waterfall | A 2-pixel row a sweep on top, the older ones flowing down. Its history is the frame buffer, scrolled (`gfx_scroll_down`), so it costs no RAM; another screen drawn over it clears it |

Colors count from the noise floor, the sweep's median followed with some inertia: under 4 dB navy, then blue, cyan,
green, yellow, red from 27 dB.

| Key | Does |
|---|---|
| Up, 3, the knob right | A narrower span |
| Down, 1, the knob left | A wider span |
| 4 6, Left, Right | Move a quarter of the span |
| 5 | The strongest point to the middle |
| OK | Listen to the strongest point: the scope stops and the VFO takes its frequency (`CONFIG_VFO`) |
| Back | Stops the scope and leaves (the screen's `leave`) |

While the scope runs the screen redraws at the fast rate and keeps the spectrum and waterfall between sweeps. When
the scope ended without the screen (PTT), it says so and OK starts it again.
