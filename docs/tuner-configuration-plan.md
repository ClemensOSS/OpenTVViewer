# Tuner configuration plan

Status: started 2026-11-17 on `fix/gpu-playback-timeshift-stability`.

## Goals

1. **Shared (split) cables.** Several tuners fed from one LNB cable through a
   splitter can play at the same time if they all need the same LNB state:
   same switch input, polarisation and band. Each tuner may still tune a
   different transponder within that state.
2. **Unicable (EN 50494) and JESS / Unicable II (EN 50607).** Each tuner gets
   a user band (index and frequency, optional PIN) and sends single-cable
   channel-change commands instead of voltage, tone and DiSEqC switch commands.
3. **A clearer Tuners settings page.** Use a master–detail layout, with one
   compact row per tuner that also summarises its setup.
4. **Room for later sources.** DVB-C tuners, and Enigma2 receivers as network
   channel sources, should fit without redesigning tuner settings.

## Reference implementations

- tvheadend `src/input/mpegts/linuxdvb/linuxdvb_en50494.c`: command layout,
  13 V/18 V sequence, delays and collision retries with random back-off.
- Enigma2 (OpenATV) `lib/dvb/sec.cpp` and `data/unicable.xml`: rounding of
  the tuning word to the nearest step, linked ("loop-through") tuners, and
  user-band frequency presets.

## Design

### Pure command planning (`opentv/dvb/SatelliteCable.hpp`)

`SatelliteRouting` describes how a tuner reaches one satellite:

- distribution: `Diseqc` (universal LNB, optional DiSEqC 1.0 switch),
  `Unicable` or `Jess`
- input: switch input (-1 for direct, 0–3 for A–D), Unicable position (0–1)
  or JESS position (0–63)
- user band index, user band frequency and optional PIN
- the universal LNB oscillators (9750/10600 MHz, 11700 MHz switch)

`planSatelliteTuning(frequency, polarisation, routing, mode)` returns the
voltage, tone, command bytes and frontend frequency, and has no side
effects. The formulas are:

- **EN 50494:** `T = round((IF + UB) / 4 MHz) − 350`, 10 bits. The frontend
  tunes to `(T + 350)·4 MHz − IF`. The command is `E0 10 5A d1 d2`, or
  `E0 10 5C d1 d2 PIN` with a PIN. `d1 = UB<<5 | pos<<4 | H<<3 | high<<2 | T>>8`.
- **EN 50607:** `T = round(IF / 1 MHz) − 100`, 11 bits. The frontend tunes to
  `UB + (T + 100)·1 MHz − IF`. The command is `70 d1 d2 d3`, or
  `71 d1 d2 d3 PIN` with a PIN. `d1 = UB<<3 | T>>8`, `d2 = T`,
  `d3 = pos<<2 | H<<1 | high`.
- **Single-cable sequence:** tone off, 13 V, 18 V, wait 15 ms, command, wait
  50 ms, 13 V. Commands from this process are serialised. If there is no lock
  after about 0.7 s, the command is repeated with a 68–117 ms random back-off
  (bus collisions with other receivers).
- **Passive tuner on a shared cable:** LNB power off, tone off, no DiSEqC. The
  tuner only tunes its intermediate frequency, because another tuner powers
  the cable and holds the switch input.

### Settings (per tuner, keyed by the frontend's settings id)

| key | values |
|---|---|
| `connection` | `own` (default), `shared` (same cable as another tuner, through a splitter), `same` (own cable with the same satellites as another tuner, for example a quad LNB) |
| `connectionTuner` | the settings id of the tuner it follows |
| `distribution` | `diseqc` (default), `unicable`, `jess` |
| `userBand`, `userBandFrequency`, `pin` | Unicable and JESS: the user band index (1-based), its frequency in MHz, and the PIN or none |

Existing per-satellite `port` and `scanInputs` keys are kept. The port's
meaning depends on the distribution (`Direct`/`A`–`D`, Unicable `A`/`B`, JESS
`1`–`64`), and values are read leniently, so changing the distribution keeps
the satellites usable. `shared` and `same` tuners use the satellites,
distribution and scan inputs of the tuner they follow, and keep their own user
band. Only `own` tuners can be followed, so there are no chains. Apply rejects
two tuners on one single cable with the same user band.

`TunerSettings` (src/app) owns reading, resolving and validating these keys,
which takes tuner logic out of AppController. Its routing resolution is the one
source for playback, channel search, the inspector and channel availability.

### Tuner pool

`TunerCandidate` carries a cable group (the id of the tuner owning the cable,
for shared cables) and the LNB state its transponder needs (input,
polarisation, band; none for single-cable distributions). The pool:

- treats a tuner as busy when another tuner of its group is tuning or active
  in a different LNB state, in `acquire` and in `available`
- makes the first tuner of a group the cable controller, and tunes later ones
  passively
- hands control to a remaining tuner (power and tone on) before stopping a
  controller, so the LNB never loses power while the cable is in use

Channel search and the inspector tune directly, outside the pool, and always
act as controllers. This is unchanged from today.

### Frontend capabilities

Discovery reports each frontend's delivery systems. Only satellite-capable
frontends are offered for satellite channels and get satellite settings. Other
frontends are listed with a note that their delivery system is not supported
yet. This is the hook for DVB-C.

### Settings page

- A tuner list with an enable box, the name and a one-line summary ("Own
  cable · DiSEqC A, B", "Shares the cable of …", "Unicable · user band 3,
  1680 MHz", "Disabled"), plus Detect again.
- Details of the selected tuner: device line; Connection (cable choice and
  followed tuner); Signal distribution (type, user band, frequency with
  common presets, PIN); Satellites table (input and scan bands), shown
  read-only with a note for tuners that follow another.
- Staged through `SettingsDraft` like before (Apply / Restore / close guard).

## Later steps (not part of this change)

1. **Enigma2 receivers as a channel source.** Import the M3U playlist from
   OpenWebif (`/web/services.m3u?bRef=…`, or bouquets via `/api/getallservices`).
   Probe each stream once in the background to cache its PAT/PMT, PIDs and
   codecs, so zapping can start the decoder before the stream's own tables
   arrive. Show these channels in the normal channel list as a separate source,
   with favourites and EPG (OpenWebif EPG API). They do not use the tuner pool;
   the receiver limits concurrent streams.
2. **DVB-C.** Add a delivery system to channels and transponders, a cable
   scan (frequency list or NIT), and DVB-C tuning parameters. Tuner settings
   then show a cable network section instead of satellites.
3. LNB types other than universal (single oscillator, C-band, custom), a
   configurable lock timeout, DiSEqC 1.1 uncommitted inputs, and Unicable
   product presets from `unicable.xml`-style data.
4. Dynamic user-band allocation (a pool of user bands per cable instead of
   one per tuner), if it turns out to be useful.

## Verification

- Unit tests for command bytes and frontend frequencies (hand-computed
  vectors), the SEC ioctl sequence (wrapped ioctls), settings resolution and
  validation, and pool rules for cable groups, passive tuning and handover.
- On the real hardware, check that existing DiSEqC playback and scans behave
  exactly as before. Unicable, JESS and real splitter behaviour cannot be
  tested here without the hardware.
