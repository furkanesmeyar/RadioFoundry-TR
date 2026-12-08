<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright (c) 2026 The RadioFoundry Authors -->
<!-- Copyright (c) 2026 Furkan Esmeyar TA1XF -->

# Clock

The clock keeps UTC for the features that need the time of day when no GPS fix gives it: satellite passes and the
age of their TLEs ([satellite.md](satellite.md)), and anything else that asks `position_utc_fields`.

- Switch: `CONFIG_CLOCK` ([build-config.md](../build-config.md)), off by default.
- Firmware: `core/clock/clock.c` (the time, set and read), `core/clock/calendar.c` (calendar arithmetic, no state),
  `core/ui/ui_clock.c` (Settings > Location > Clock), `core/debuglink/debuglink_clock.c` (the CLOCK command), a
  platform's `hal_system_t.rtc_get` / `rtc_set`.
- Tools: `tools/rfclock.py`.
- Tests: `tests/host/clockTest.c`, the clock flows of `tests/host/uiFlowTest.c` (`K ...`).

## 1. The time

| Item | Value |
|---|---|
| Unit | Unix seconds, UTC, `uint32_t`; no 64-bit division (calendar.c) |
| Range | 2026-01-01 to 2099-12-31 (`CLOCK_MIN_S`, `CLOCK_MAX_S`): a set outside is refused, a real-time clock reading before 2026 is no time |
| Unset | `clock_now` false; users see "Not set" |
| Resolution | 1 s |

## 2. Where it is kept

| Board | Behavior |
|---|---|
| A platform with `hal_system_t.rtc_get` / `rtc_set` | Every read asks the real-time clock. A set writes it, starting it when it is off. It survives a restart, and a power-off where the board backs it (`board.toml` `clock.rtc`; [feature-matrix.md](../feature-matrix.md)) |
| None | The time is a base: Unix seconds at a `hal_millis()` instant, rebased as it is read so the millisecond count never runs past a day. Lost at every restart |

`rtc_get` is false until `rtc_set` has set the calendar: a calendar some other firmware started, or one that lost its
supply, is not a time. On the STM32F4 the platform marks its own set in a backup register (`platform/stm32f4/rtc.c`).

## 3. Sources

| Source | When | `clock_source` |
|---|---|---|
| Real-time clock | Kept from before this start | `CLOCK_SRC_RTC` ("Kept") |
| Computer | The debug link's CLOCK set (section 4) | `CLOCK_SRC_PC` |
| GPS or computer NMEA | Every RMC sentence with a valid date and time, from the GPS or the host position feed ([position.md](position.md)). It sets the clock only when the clock is unset or 2 s or more away, so a fix a second doesn't write the real-time clock every second | `CLOCK_SRC_GPS` |
| By hand | Settings > Location > Clock (section 5) | `CLOCK_SRC_MANUAL` |

`position_utc_fields` prefers a fresh fix's time (GPS, then the host feed) and falls back to the clock.

## 4. The CLOCK command

Debug link command `0x2A` ([debuglink.md](debuglink.md)). Little endian.

| Op | Name | Request after the op | Reply after the status |
|---|---|---|---|
| 0 | GET | none | set u8 (0/1), Unix seconds u32 (0 unset), source u8 (`CLOCK_SRC_*`), real-time clock u8 (0/1) |
| 1 | SET | Unix seconds u32 | none; refused (7) outside the range or when the real-time clock refuses |

`tools/rfclock.py` shows the radio's time and its difference from the computer's; `tools/rfclock.py set` sends the
computer's UTC at the turn of a second, `tools/rfclock.py set 2026-12-09T14:30:00` a given UTC time.

## 5. Settings > Location > Clock

The last row of Settings > Location.

| Row | Shows | OK |
|---|---|---|
| 1 Date (UTC) | `YYYY-MM-DD` | Type the digits from the left; those not typed keep the clock's (2026-01-01 when unset). OK saves, BACK takes a digit back or leaves |
| 2 Time (UTC) | `HH:MM:SS` | The same; the digits not typed are zeros, so `1 4 3 0` OK is 14:30:00. Refused while the date is unset |
| 3 Time zone | `UTC`, `UTC+3`, `UTC-5:30` | Up / Down or the knob step 15 minutes, -12:00 to +14:00; OK saves |
| Local time | `HH:MM:SS`, UTC plus the time zone | Shown only |
| Set by | Not set, Kept, Computer, GPS, By hand | Shown only |

A date that doesn't exist, or one outside the range, is refused with a toast. The time zone is
`settings_t.utc_offset_q` (15-minute steps, [settings-store.md](settings-store.md)); it changes only what Local time
shows, never the clock.
