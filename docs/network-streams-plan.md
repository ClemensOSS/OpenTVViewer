# Network streams plan (Enigma2 receivers and M3U playlists)

Status: implemented 2026-11-19 on `fix/gpu-playback-timeshift-stability`
(7f2ca92 plan, 4f42421 model, e0e5d26 playback, 2007f40 import and UI,
11e07b8 translations).

Measured on the user's VU+ Uno 4K SE (OpenWebif 1.2.8): the scan takes about
2 s per stream; scanned stream channels show a picture 1.2–2.1 s after the
channel change, unscanned ones about 4.4 s (PMT wait plus restart).

## Goals

1. Import channels from an **Enigma2 receiver** (address; its bouquets are
   read through OpenWebif) or from an **M3U/M3U8 playlist file**, in the
   Channel Search window.
2. **Scan each stream during the import**: open it once, read PAT, PMT (and
   SDT where present) and store the PMT PID, PCR PID, video PID and type and
   every audio, subtitle and teletext stream with the channel, like a
   satellite scan does. Playback then starts the decoders with the stored
   PIDs instead of waiting for the stream's tables, which makes switching to
   these channels as fast as the receiver delivers the first packets.
3. **Keep the stored data current on its own**: while a stream channel plays,
   its live PMT updates the stored data (as for satellite channels), and when
   the PIDs it was started with are no longer in the stream, playback starts
   again with the new ones.
4. Play, timeshift and record these channels like satellite channels.

Decided with the user (2026-11-19):

- Imported channels are **separate channels**, not a second source of the
  satellite channel with the same DVB identity.
- Import from a **receiver address** and from an **M3U/M3U8 file**.
- Streams are **scanned during the import**; playback updates and rescans
  automatically when the stream changed.

## Model

- `ChannelEntry` gets `streamUrl` and `sourceId`. A channel with a stream URL
  is a *stream channel*: it does not use a tuner, the tuner pool or OSCam (the
  receiver descrambles).
- The Enigma2 service reference in the URL (`1:0:19:283D:3FB:1:C00000:0:0:0:`)
  gives service type, service ID, TSID, ONID and namespace, so picons and the
  programme guide (keyed by ONID/TSID/SID) work for stream channels as for
  satellite channels. Playlist entries without a reference have zeros there.
- Identity: `<namespace>:<tsid>:<onid>:<sid>@<source>` for a service
  reference, `url-<hash>@<source>` otherwise. The source id (`r1`, `p1`, …)
  is stable, so favourites and bouquets survive a new address or a re-import.
- Sources and stream channels are stored in `stream-channels.json` in the
  data folder; satellite channels stay in the Enigma2 `lamedb`. The catalog
  loads both and saves each kind to its file. A satellite search never
  matches, replaces or clears stream channels.
- A source: id, name, kind (`enigma2` or `playlist`), receiver host, web port
  (80), stream port (8001) and the imported bouquet references, or the
  playlist path.

## Import and scan

- Receiver: OpenWebif `/api/getservices` lists the TV and radio bouquets;
  the user ticks the ones to import; `/api/getservices?sRef=<bouquet>` lists
  their services. Stream URL: `http://<host>:<stream port>/<reference>`.
  Markers and sub-bouquet entries are skipped; alternatives are kept with
  their group reference (the receiver picks the service).
- Playlist: `#EXTINF` name, `#EXTVLCOPT:program=` service ID, URL. An
  Enigma2 reference in the URL fills the DVB fields.
- Scan: one stream at a time (each one makes the receiver tune a tuner),
  reading until the PMT of the service (and its SDT name when the stream has
  one) arrived or a scan timeout passed. Progress, stop and the found
  channels show as in a satellite search. Streams that could not be scanned
  are imported without PIDs and are scanned when they are first played.
- A re-import of a source replaces its channels, keeping identities, and
  each imported bouquet becomes (or updates) a bouquet of the same name, if
  the user wants that.

## Playback

- `NetworkStreamPool` next to `TunerPool`: one HTTP connection per URL,
  shared by windows and recordings of the same channel, with the same
  subscriber callbacks (statistics from a `TsStreamInspector` twice a second,
  status, transport stream). Its leases and tuner leases share one interface,
  so `PlaybackController` and `RecordingManager` handle both alike.
- `PlaybackController` starts a stream channel like a satellite channel
  (stored PIDs, timeshift, backend), but acquires the stream from the network
  pool. The live PMT updates the stored channel; if the stored video or audio
  PIDs are missing from it, playback restarts with the live ones.
- Recordings of a stream channel open (or share) the stream through the
  network pool.

## Later

- Picons of stream channels: the user's receiver has a satellites.xml edited
  to match the tuner settings here (high and low band), so its service
  references carry other namespaces and the picons, named by reference, do
  not match. Needs a better matching (for example without the namespace's
  frequency part, or through the satellite channel of the same service).
  User feedback 2026-11-19, to come back to.

- OpenWebif EPG for channels the local tuners never see.
- Receiver logins (OpenWebif and stream authentication).
- Updating a source automatically on start.
