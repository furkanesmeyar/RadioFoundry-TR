<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
<!-- Copyright (c) 2026 Furkan Esmeyar TA1XF -->

# SSTV receive

Tools > SSTV shows slow-scan television pictures received over FM: the picture coming in, row by row, and the last
one after it ends. The radio decodes the common amateur modes from their VIS code and keeps the picture in RAM until
the next one or a restart.

- Switch: `CONFIG_SSTV` (`docs/build-config.md`), off by default. Needs `CONFIG_APRS_RX`: the audio comes from the APRS
  receive path.
- Firmware: `core/sstv/sstv.c` (the decoder and the kept picture, no RTOS), its feed in `aprs_ax25_rx_service`
  (`core/aprs/aprs_ax25.c`), `core/ui/ui_sstv.c` (the screen).
- Host: `tools/sstvgen.py` makes SSTV audio from a picture or a test card.
- Tests: `tests/host/sstvTest.c` (every mode from a test card, noise, a sender's clock offset, a gap in the audio, a
  bad VIS code), the SSTV flows of `tests/host/uiFlowTest.c` (`sstvwav:` feeds a WAV to the decoder).

## 1. Modes

| Mode | VIS | Picture | Color | A line (period) | Sync |
|---|---|---|---|---|---|
| Robot 36 | 8 | 320 x 240 | Y, then R-Y on even lines and B-Y on odd ones | 150 ms | 9 ms at the start |
| Robot 72 | 12 | 320 x 240 | Y, R-Y, B-Y | 300 ms | 9 ms at the start |
| Martin M1 | 44 | 320 x 256 | G, B, R | 446.446 ms | 4.862 ms at the start |
| Martin M2 | 40 | 320 x 256 | G, B, R | 226.798 ms | 4.862 ms at the start |
| Scottie S1 | 60 | 320 x 256 | G, B, R | 428.22 ms | 9 ms before R; another before the first line |
| Scottie S2 | 56 | 320 x 256 | G, B, R | 277.692 ms | as S1 |
| Scottie DX | 76 | 320 x 256 | G, B, R | 1050.3 ms | as S1 |
| PD 50 | 93 | 320 x 256 | Y, R-Y, B-Y, Y (two lines a period) | 388.16 ms | 20 ms at the start |
| PD 90 | 99 | 320 x 256 | as PD 50 | 703.04 ms | 20 ms |
| PD 120 | 95 | 640 x 496 | as PD 50 | 508.48 ms | 20 ms |
| PD 180 | 96 | 640 x 496 | as PD 50 | 754.24 ms | 20 ms |

Pixels are 1500 Hz (black) to 2300 Hz (white); sync is 1200 Hz. The color difference (R-Y, B-Y) is 128 at no
color, as JFIF's Cb and Cr (ITU-T T.871), and converted to RGB with JFIF's full-range formulas.

## 2. Audio

While Tools > SSTV is open (`sstv_listen`), the APRS receive path runs on any FM channel, not only on the APRS
frequency, and feeds both decoders: SSTV everywhere, APRS on the APRS frequency. Leaving the screen gives the path
back to APRS alone. Off FM the screen asks for an FM channel and nothing is decoded.

The audio is the APRS path's ([aprs.md](aprs.md) 5.3): 8 kHz on the shared PCM stream, or the board's own receive
path at its rate (8-16 kHz). The stream follows the squelch, so a weak picture can lose rows when the squelch closes.
When no audio arrives for 60 ms (`SSTV_GAP_MS`), the decoder is told how long the gap was (`sstv_rx_gap`): the
picture's clock runs on, the rows heard after the gap land where they belong, and the missing rows stay blank. While
the path runs, the squelch holds 300 ms through fades and battery saving is off, as for APRS.

### 2.1 From a satellite

Pictures from a satellite (the ISS sends PD 120 or PD 180 on 145.800 MHz FM during its SSTV events) come in with a
Doppler shift of up to about 3.5 kHz on 2 m that changes through the pass. With `CONFIG_SATELLITE_TLE`, 5 on a
tracked satellite's page ([satellite.md](satellite.md) 5) opens Tools > SSTV over it. The page stays on the stack, so
tracking goes on and keeps retuning the receiver to the Doppler-corrected downlink while the picture comes in. The
retunes keep the receive path running (an FM tune with SSTV listening does not release it), and the short break in
the audio around a retune is a gap the picture's clock runs through (2). The SSTV screen shows the satellite and the
correction in force ("ISS -1.2 kHz"), or why there is none (below the horizon, unavailable), on the waiting screen
and over the picture. Back returns to the satellite's page, still tracking.

The shift itself does not move the picture's tones: FM carries them as the deviation, and an offset carrier only adds
a constant the decoder's mix-down filters out. The correction keeps the signal in the receiver's passband, where a
3.5 kHz offset would distort the audio on a narrow channel.

## 3. Frequency

The audio is mixed down around 1700 Hz, low-pass filtered (fourth-order Butterworth at 1 kHz) and turned into a
frequency per sample from the phase step of the complex signal. A smoothed copy (0.5 ms time constant) finds the VIS
code and the sync pulses; the frequency itself gives the pixels. The filters' delays (3 samples for the pixels, 6 for
the smoothed copy, at 8 kHz) are taken out so pixels and pulse edges land where the sender put them.

## 4. VIS code

A leader of at least 120 ms at 1900 Hz (of the sent 300 ms) followed by at least 20 ms under 1350 Hz is the start
bit (the 10 ms break between the two leaders is too short to count). Each of the next nine bits is the mean frequency
over the middle 60 % of its 30 ms: under 1200 Hz is 1 (1100 Hz), over is 0 (1300 Hz). Bits 0-6 are the code, LSB
first, bit 7 its even parity, bit 8 the stop bit (under 1350 Hz). A code that fails its parity, has a bit far off the
tones, or names a mode not in the table counts in `vis_bad` and starts nothing. The picture starts 300 ms after the
start bit's start.

A VIS code is looked for only while no picture is coming in: a picture runs to its last line.

## 5. Lines and the picture

Each period is laid out from its mode's table (where each scan, sync and porch lies). A sample's place in the period
gives its scan and its column; each column of the kept picture sums the pixels that fall in it, so a 640-pixel mode is
averaged four to one. At the period's end the scans become a line (RGB modes are converted to Y Cb Cr), and the lines
that fall in the same row of the kept picture are averaged.

The periods are timed from the VIS code's end and kept in step by the sync pulses: a pulse 60-200 % of the sync's
length whose end is within the sync's length (or 2 % of the period) of where it belongs moves the period's start by
40 % of the error and its length by 40 % of the error over the period's number plus 4. The length stays within
4000 ppm of the mode's. This also takes out the slant of a sender whose sample clock differs from ours
(`slant_ppm`).

The kept picture is 160 x 120 whatever the mode (`SSTV_W` x `SSTV_H`): luma at every pixel in 5 bits, Cb and Cr on a
40 x 30 grid in 8 bits, read back bilinear. 15 KB in all. A new picture clears it.

## 6. The screen

| State | Shows |
|---|---|
| No picture, FM | "Waiting for a picture", the modes |
| No picture, not FM | "Select an FM channel" |
| A picture coming in | the picture so far, the mode and how much has come in ("Martin M1 59%") |
| A picture kept | the picture and its mode |

The picture fills a landscape screen (stretched: SSTV pictures are 4:3 or 5:4); on other screens it is the largest
4:3 that fits, centered. On a 16-color panel each draw picks the picture's own 14 colors (k-means on every second
pixel each way, started from the mean and then the farthest samples, three rounds) and dithers with Floyd-Steinberg.
The background and the text's white take the other two entries. A full-color panel draws the picture as it is; a
one-bit panel dithers its luma. A draw that would show nothing new (no new rows, no toast or banner) keeps the pixels.
The screen redraws at the fast rate while a picture comes in.

| Key | Does |
|---|---|
| 0 | Clears the picture ("Picture cleared") |
| 5 on a tracked satellite's page | Opens this screen over it, tracking on (2.1) |
| Back | Leaves; the receive path goes back to APRS alone |

## 7. Debug link

The `aprs_set` view section carries `sstv.listening sstv.state` (idle / rx / done) `sstv.mode sstv.rows sstv.serial
sstv.vis_bad sstv.slant_ppm` ([debuglink.md](debuglink.md) 3.7), and what the decoder hears since the screen opened:
`sstv.fed` and `sstv.gap` (samples fed, samples lost to gaps), `sstv.peak` (the largest sample), `sstv.freq_hz` (the
smoothed frequency now) and `sstv.lead_max_ms` (the longest VIS leader heard; 120 ms starts a code).

The SSTV command (`0x72`, `core/debuglink/debuglink_sstv.c`) gives the kept picture to a PC. Little endian:

| Operation | Request | Reply |
|---|---|---|
| 0 INFO | - | state u8 (`sstv_state_t`), mode u8 (`sstv_mode_t`, `SSTV_MODES`: none), rows u16, serial u32, width u16, height u16, listening u8, refused VIS codes u32 |
| 1 READ | first pixel u32 (row by row), count u16 | serial u32, then R G B a pixel, as many as the reply holds (339), never past the last pixel. Status 3 (refused) with no picture |

The pixels are `sstv_rgb`'s: the kept picture at full color, before the screen's palette and dithering. A serial that
changes between READs means a new picture started: the reader starts again. `tools/rfsstv.py` saves the picture as a
PNG (`save`), or waits and saves each picture as it ends (`watch`): with the PC attached, every picture of a pass is
kept, not only the last.

## 8. Limits

- Receive only.
- A picture whose VIS code is lost (a weak start) is not decoded.
- The radio keeps one picture, the last, at the panel's size, in RAM: a new picture or a restart loses it. There is
  no full-resolution copy to save.
