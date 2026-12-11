# Notes for continuing work

See README.md for setup, build and OTA. This file records decisions, the
current state and what to tune once the device is mounted.

## Status (2026-12-04, firmware v24)

Working on hardware, updated only over OTA (USB no longer connected):

- Camera preview, Wi-Fi setup hotspot, GitHub OTA, mDNS (`carcounter.local`).
- Free-space count with − / + and configurable total, saved in NVS.
- 10-LED WS2811 strip on GPIO 14, colored by count. Colors confirmed correct
  after switching to `NEO_BRG` byte order (v5); the user tunes colors with
  pickers on the settings page (saved in NVS, v6).
- Home page `/` shows only the count; everything else is on `/settings`.
- Simple motion detection (v4, `detect.cpp`) for hand testing. It has no
  car-versus-person filter yet. v9 limits it to the wall area (see below).
- Free count resets to the total at midnight UTC (v9, `COUNTER_process()`).
  Time comes from the NTP sync already started on Wi-Fi connect for OTA. The
  last reset day is saved in NVS, so a reset missed while off or offline
  happens once time is available again. NVS wear is not a concern (estimated
  centuries even at 100 passes a day). The Wi-Fi section of `/settings` shows
  the device UTC clock ("not set" before NTP) from `/api/info` (v14; it was
  in the page title from v10, easy to miss).
- Wi-Fi at the mounting spot is slow (2026-12-01: ping avg ~100 ms, peaks
  ~550 ms) and sometimes cuts TLS (OTA "SSL - The connection indicated an
  EOF"; the retry works). `/settings` shows station RSSI (v14). The page
  waits 5 s for `/api/info` and shows "Device offline" only after 3 failures
  in a row (v14); before, one reply over 2 s showed it. **Scan networks** on
  `/settings` (v15, `GET /api/wifi/scan`) lists nearby networks sorted by
  signal; the scan blocks the web server and station traffic ~2–3 s.
- A failed GitHub request logs the TLS error, largest free internal heap
  block and Unix time (v11), to diagnose OTA "status -1" failures.
- Wi-Fi mode "Station only" (v10): setup AP off while the station is
  connected; it starts after `WIFI_AP_FALLBACK_MS` (5 min) without a
  connection, also at boot, and stops again on reconnect.

- `web_service/` (2026-11-30): Flask app from the user's public-service-info
  template (Google sign-in, admin approval emails, `/manage_users`). Approved
  users see the free count and last update time. The device should POST
  `{"free": n}` to `/api/count` with `Authorization: Bearer <DEVICE_TOKEN>`
  on each change.
  Secrets (`appsettings.py`, `client_secret.json`, `*.db`) are git-ignored.
- Remote settings (v15, `remote.cpp`, website `/device`, admin only): the
  count upload carries the settings revision the device applied, its
  settings when they changed, and log + status when the admin asked. The
  reply carries changed settings (count, capacity, LED colors, camera,
  detection tunables, Wi-Fi, upload URL/token). Detection tunables moved to
  NVS (`detect` namespace; `config.h` values are defaults). Wi-Fi/upload
  changes from the website are trial-only: the previous values are saved in
  NVS (`remote`/`fallback`) and restored if no upload works with the new ones
  within `REMOTE_TRIAL_MS` (10 min); a Wi-Fi change needs a reconnect before
  an upload counts. Added because the local page became unreachable after
  moving the device to the `Stan334_Plus` router (2026-12-01; cause unknown,
  even via the setup AP), while uploads still worked.
- OTA check also runs every `OTA_CHECK_INTERVAL_MS` (10 min) while
  connected (v13). Those periodic checks are quiet: they log only failures
  and a newer version, because the device log holds only 4 KB.
- Website upload (v12, `uploader.cpp`): POSTs the free count when it changes
  and every `UPLOAD_INTERVAL_MS` (3 min) regardless, retry every 30 s after a
  failure; only working/failing transitions are logged. URL (default in
  `config.h`) and token are set on `/settings` and saved in NVS; the token is
  never in source. The website shows a pulsing green dot when the last update
  is at most 7 min old, red otherwise.
- Deployed at https://parking.radinaradionica.com on Loopia CGI hosting
  (`ssh loopia`, FreeBSD: BSD sed). The repo is cloned into
  `~/parking.radinaradionica.com/public_html/cgi-bin`; `.htaccess` points at
  `cgi-bin/web_service/cgi_serve.py`, blocks everything else in `cgi-bin`,
  and has `CGIPassAuth On` for the device token. `appsettings.py` there takes
  admin email and Loopia SMTP from the 3D printer server (`ssh radionica`,
  `~/Applications/3d-printer-server/settings.py`) with its own random secret
  key and device token; `client_secret.json` is that server's Google OAuth
  client (project `printer-server-507519`).

- Log collection (2026-12-01, server only): the website asks the device for
  its log whenever the last one is over 5 min old and stores new lines in
  table `log_lines` (`at` = UTC estimated from uptime, 30 days kept). Read:
  `ssh loopia`, then sqlite on
  `~/parking.radinaradionica.com/public_html/cgi-bin/web_service/database.db`.
  Camera set to 640x480 (detection 80x60) the same day. Traffic is around
  08–10 and 16–18 local time; other passers-by are rare.
- Tuning snapshots (v17): the detection task keeps the start, peak (largest
  changed area) and end JPEG of a pass, at most one pass per
  `SNAPSHOT_GAP_MS` (2 min), plus an empty-lane frame every hour. v18 also sends a pass that ends by
  timeout ("motion too long"; end frame = frame at the timeout). The
  uploader POSTs them to `/api/snapshot` (upload URL with `/snapshot`;
  headers `X-Sizes`, `X-Label`). Stored 3 days in `web_service/snapshots/`
  (2026-12-03; was 14 days; ~4 MB per day is fine)
  as `<UTC>_<n>.jpg` + `<UTC>.txt` (label = result and stats); copy with
  `scp loopia:...` to view.
- v20 logs `Car counter starting, boot <n>, reset reason <r>` at start
  (`esp_reset_reason()`: 1 power-on, 3 software, 4 panic, 5/6/7 watchdogs,
  9 brownout). The boot number keeps the line unique: the server stores each
  log line once (`log_lines.line` UNIQUE). Nights of 2026-12-02 and -03 the
  device restarted every 5–25 min ~02:00–05:00 UTC, always reason 1
  (power-on): the power supply drops, not a crash. Cause unknown.
- v21: log lines start with UTC `[03 Dec 11:12:13]` once the NTP clock is
  set, `[<uptime s>]` before. The server `add_log_lines` accepts both (year
  taken from the server clock).

Next step (2026-12-03): the user moved the device ~09:00 UTC. New view: a
low wall/curb on the left (parked car's nose above it), the new asphalt
road down into the dark garage area on the right. Entering cars appear
near the camera on the left, move right and away down into the dark area
(still left → right = −1; Mirror stays off), slowing a lot or stopping a
few seconds there for a sharp left turn into the garage. First pass (09:05)
ended "scene settled" 11% → 33% after 4.1 s: the slow, small, dark car far
down changed too little frame to frame. Settings rev 4 queued:
settle_frames 60 (~5.5 s), timeout_ms 20000. Before the move, rev 3
(settle_frames 20, travel 20) counted 3 of ~5 morning entries.
10:54 UTC: likely a car leaving (snapshot: starts low right in the garage
area, passes close on the left) ended "scene settled" 35% -> 48%, not
counted. Simulated on the snapshots, the mean column only moves ~45% -> 37%:
the near car covers the left half and auto exposure brightens the wall on
the right (gray 32 -> 50), so mean-column travel cannot see this leave.
10:56: counted entering 10% -> 76% (no snapshot; gap rule). v22: counted
passes always send snapshots, ignoring `SNAPSHOT_GAP_MS`. v22 also locks
exposure: auto exposure and gain run for `EXPOSURE_ADJUST_MS` (15 s) at boot
and every `EXPOSURE_INTERVAL_MS` (1 h) while no pass is active, then are
turned off (keeping the values); detection is paused and the background
follows the picture meanwhile; log `Detect: exposure locked; gray each 1 s: 28 41 45 ...` (mean gray of the checked rows each second, to measure how long exposure takes to settle). This overrides
the `aec`/`agc` camera settings. Not yet verified on hardware that the
sensor holds the auto values when AEC is turned off. Risk: a lock taken at
night with the lamp off may overexpose the lamp-lit wall.
v22 checked 11:36–14:00 UTC: the lock holds (gray settles in ~1 s, 46–48
each hour). With exposure fixed, daylight on the left wall drifts (gray 46
at 11:36, 30 by 12:36) and a fast change triggered one harmless "scene
settled" (13:40). Passes in that time: 11:53 and 12:32 cars entering ended
"scene settled" 8% -> 19% / 15% (missed); 12:24 a person walking right ->
left was counted as "car leaving" (area max 27%; cars 41–66%); 13:56 a car
leaving ended "scene settled" 35% -> 33% (missed). Causes found: (1) while
idle the background blended 1/4 per frame toward everything under
`min_area`, so the first frames of an entering car were absorbed; when the
car left, that patch stayed "changed" and the pass ended as "scene settled"
(the end frames match the empty lane, but the device saw 29–40% changed);
(2) only the light wall (left ~55%) shows change; a dark car in the dark
garage area on the right is invisible, so the last mean column understates
the travel. v23: idle background follows changed pixels (over `pixel_diff`)
only 1 gray level per frame; direction by the farthest mean column reached
(`maxX − start` vs `start − minX`, larger one ≥ `travel`) instead of the
last; new tunable `min_peak` (default 35%): a crossing whose peak area stays
under it is logged "too small (person?)" and not counted. The empty-lane
snapshot is now taken right after each exposure lock (hourly), not on its
own timer (it came just before the relock, at the old exposure).
v24 (2026-12-04): `EXPOSURE_ADJUST_MS` 15 s -> 5 s. Exposure logs of
12-03/04: hourly relocks settle by the 2nd-3rd second (e.g. 107 70 44 44),
boots by the 4th (19 28 40 54 63 63); detection was blind 15 s each time.
Night locks 15:17-03:17 UTC all read gray 5 (lamp off, frame black). The
user repositioned the camera ~08:48 UTC 12-04 to show only the road, no
sky; the exposure locked at 08:38 (old view) stays until the next hourly
relock or a restart. New view (final, user's choice): tilted down, bottom of
the wall in the top ~40% (wall/road line slopes ~7°, 39% left -> 54% right),
road below; right third dark (garage). Camera rotated so entering cars move
left -> right (Mirror stays off). A passing car should fill the whole frame
and cross in a couple of seconds; weather, daylight and the tree no longer
reach the picture. The user keeps this framing: tilting up would bring
daylight back into auto exposure. Next: after v24 is installed, review real
passes before changing tunables (rev 4 still on the device; settle_frames 60
and timeout 20000 were for the old far-and-slow view).
v25 (2026-12-04): dusk cars 15:11 and 15:16 UTC were missed: exposure
locked dark at 14:59 (gray 15), the lamp switched on mid-pass, the lit frame
stayed changed and the pass ended "scene settled" (87% -> 45%), which never
counted. Now "scene settled" and "motion too long" also judge direction by
the farthest columns reached (same rule as a normal end, incl. `min_peak`);
the log line adds `x <min>-<max>%, area max`, and the result. Risk: a car
maneuvering in view (e.g. 14:17 "5% -> 44%" over 14 s) may now count. If
the lamp still causes misses: detect its brightness step and rebase, or
track frame-to-frame change instead of change against the background.
v25 checked 15:30-16:45 UTC: not enough. Night lock reads gray 4 (lamp
off); the lamp on makes the whole frame differ from that dark background,
so every pass showed x ~35-49% (mean column stuck mid-frame), area 89-100%,
"not a crossing"; only 15:52 counted. Each car = two events ~17 s apart
(lamp on with the car, then lamp off). v26: a frame where at least
`DETECT_LIGHT_STEP` (80, config.h) % of checked pixels changed since the
previous frame is a lamp switch: it becomes the background at once and is
logged `Detect: light changed (<n>% of pixels); background reset`; a pass
in progress keeps its start/min/max. Risk: a close fast car changing that
much in one frame would rebase mid-pass; a lamp that ramps over several
frames (each under 80%) would still leave a changed frame. Check the logged
percentages and tune the constant.
v26 also (user's idea): no hourly exposure relock; auto exposure runs at
boot and after every pass end (counted or not, incl. "scene settled" /
"motion too long"), so at night it locks with the lamp still on (lamp-lit
wall read gray 60-70 at the dark lock; on ~25 s). `EXPOSURE_INTERVAL_MS`
removed; the empty-lane snapshot is sent at most every `EMPTY_LANE_GAP_MS`
(1 h). Lamp switches (light step) do not trigger a relock. Risks: detection
is blind 5 s after each pass (a car right behind is missed); with no pass
for hours, exposure stays as last set (e.g. lamp-lit night exposure into
the morning daylight); daylight drift usually ends in "scene settled",
which relocks.
2026-12-07 morning: 9 counted, all "car entering"; 8 were cars (peak area
73-97%), 08:50 UTC was a bicycle (peak 45%, 1.5 s). Real cars since the
12-04 view change peaked at 69-98%. The user set `min_peak` 60 on `/device`
the same day. The user suspected the last pass (08:52) too, but its
snapshots show a car side and fresh wet tire marks on the floor, so a car
did cross; if it is not in the garage it stopped outside the view.
End of 12-07: device 14 cars (free 0), real 7. Errors: 12:59 bicycle close
to the lens counted (peak 72%, 0.9 s); 15:08 and 15:28 cars leaving at dusk
counted entering (lamp; "scene settled", x stuck 33-56%; 15:28 had no
"light changed" line, the lamp came on without an 80% one-frame step);
plus 08:52 or 09:10 (09:10: 13.5 s, reached 44% and came back to 9%). That
explains 8, one error unexplained. Daylight leaves (14:00, 14:02, 14:41)
were right, 85% -> 4-13%.
v27: tunable `min_ms` (default 2000): a crossing shorter than that is
logged "too short (bike/person?)" and not counted (cars since 12-04:
2.6-10.5 s, 33+ frames; bikes 0.9-1.5 s, 13-20 frames). A pass ending
"scene settled" or "motion too long" is never counted (user's choice: a
miss costs 1, a wrong direction 2); its log says "car entering? not
counted (lamp)". This undoes v25's counting of those passes, so most
lamp-lit (dawn/dusk/night) cars go uncounted; 12-07 that dropped 05:40,
05:59, 07:03, 07:41 (likely real). Next if too many are missed: track
frame-to-frame change after a light change.
Exposure check (12-04..07; the first gray of each lock = picture at the
previous lock in the current light; auto exposure always settles at gray
42-49): a lamp-lit lock used next morning read 137 (07:03); a lock taken
in the dark with the lamp off (max exposure) read only 59 when the lamp
came on (15:34); a 14:02 daylight lock already read 14 by 14:41 dusk.
So the lamp-lit wall needs about 3x the daylight exposure or more: a
midday lock would show it at gray ~15 or less and a dark car under
`pixel_diff` 12 against it. Keep relocking after each pass (or use two
stored exposures, day and lamp). Lamp-off frames read 4-5 at any
exposure. Night boots (power returns) always lock at gray ~42 and log
"light changed" ~16 s later: the lamp is on at every power-up, so the
lamp and the device likely share the supply that drops at night.
v27 installed 12-07 15:45. Counted nothing: settings rev 7 (15:43, before
v27 showed `min_ms` on `/device`) set `timeout_ms` 2000, so every pass
ended "motion too long" after 2 s, which v27 never counts. Rev 8 (queued
on the server 12-08 08:37 UTC) sets it back to 20000. The device was
silent from 12-08 06:35 UTC (last report: RSSI -75, uptime 82 min).
12-09: counted 4 of 6. Missed 07:41 and 08:33 (daylight, no light
change): the car came in from the left (start 7%), stopped in view ~5 s
before the turn, the pass ended "scene settled", v27 did not count it; the
stopped car became background and drove off during the 5 s relock.
v28: "scene settled"/"motion too long" passes count again; instead every
pass must start at the edge it enters from: entering start <= `edge`
(tunable, default 25%), leaving start >= 100 - `edge`, else logged
"car entering? started mid-frame (lamp?)". Settled/timed-out passes so far:
cars entering started 5-8%, dusk leaves 75-92%, lamp-only and the wrong
12-07 15:08/15:28 passes 32-43%. Risk: dusk entering cars that start at
23-30% (lamp lights with the car) and cars first seen mid-frame (12-07
14:54, 36%) are missed.
12-09 ~10:00: the camera view tilted (wall/road line ~40% -> ~55-60%, dark
diagonal band top left) after a car stopped right at the lens at 09:45;
no motion was logged 10:00-13:58, so the user's exit ~12:40 was missed.
12-10: 5 counted, 4 real: 07:16 was no car (all three snapshots empty and
washed out). Exposure was locked at 06:32 in the dark with the lamp on
(gray 51); by 07:16 daylight made it 175, the brightening drifted
17% -> 46% and ended "scene settled", which v28 counts.
v29: while idle and without motion, if the mean gray of the checked rows
reaches 1.5x the value at the lock and at least +10, exposure relocks
(log `Detect: picture brightened <a> -> <b>; relock`). A lamp switch
(light step) resets that reference instead. Risks: a lamp that ramps on
over several frames could trigger a relock (5 s blind) as a car arrives;
a brightening fast enough to raise motion first still makes a pass.
v29 installed 12-10 08:47. Evening 12-10: ~6 exits missed because the lamp
came on over a few frames (no light step) from a lamp-off lock (gray 4-8),
which v29 took as daylight: `picture brightened 5 -> 15; relock`, then 5 s
blind while the car passed (15:23, 16:15, 16:17, 16:42, 16:58, 18:26;
relock grays like 129/168 = headlights). Also: the device reported `edge`
45, an NVS value left from the old pre-v19 `edge` tunable with the same
name, so 15:19 (a car leaving, tail light on the right) counted entering
from 28%. 09:37 a car leaving had peak 52% (< `min_peak` 60) and 14:35 a
car entering stopped at the edge (14% -> 31%, under `travel` 20).
Settings rev 9 (queued 12-11 ~09:30 UTC): `edge` 25, `min_peak` 50 (bikes
since 12-07 peaked 19-45%, one at 72% that `min_ms` rejects).
v30: a rise of the mean gray by 5 or more within about a second (compared
with the value sampled each second) is the lamp: it only moves the relock
reference, no relock. Daylight rises slowly (12-11 dawn: about 10 levels per
6 min) and still relocks.
12-11 (v29/v30): 16 counted entering, 3 leaving, count 0 by evening.
Exits by day worked (12:23, 14:11); exits with the lamp failed: 14:37 and
16:02 (car front on the right in snapshots) "not a crossing", x stuck
37-51% (the lamp ramps on over several frames as the car comes out of the
garage, no light step, the whole frame differs from the background);
15:29 an exit counted entering 11% -> 42%; 09:55 a false entry (all
snapshots empty, light change). v30's rule missed the lamp ramp from gray 5
(`picture brightened 5 -> 15; relock` at 15:18, 15:19, 15:29).
v31: night mode = an idle frame with mean gray <= `DETECT_NIGHT_GRAY` (20)
in the last `DETECT_NIGHT_HOLD_MS` (30 min); logged `Detect: night mode
(gray n)` / `day mode`, and `motion starts at <x>% (night)`. At night the
position is the mean column of pixels changed since the previous frame
(moving edges), only on frames where those reach `min_area`; start -1 =
no moving edge yet (never counted). Day tracking is unchanged. The
brightened relock now needs the brighter idle picture to last
`DETECT_BRIGHT_HOLD_MS` (90 s; the lamp is on ~25-40 s); v30's rise rule
removed. Risks: at night `min_peak` is weak (lamp makes area ~100%);
dawn relock is 90 s later; first dusk pass with the lamp before any dark
idle frame (e.g. 14:37) is still in day mode. Day/night presets for
tunables (user's idea) not built: no evidence yet that tunables need to
differ; first see night passes with frame-to-frame tracking.

## Decisions

- **Board:** ESP32-S3 N16R8 camera board (CH343 + native USB, DVP socket).
  Rejected: ESP32-S3 Super Mini (S3FH4R2, 2 MB PSRAM; camera would need ~16
  hand-wired pins) and AI-Thinker ESP32-CAM (classic ESP32, no USB, weak
  antenna, no headroom for ML).
- **Camera:** OV5640, Freenove / ESP32-S3-EYE pin map (confirmed working).
  On 2026-12-01 the user swapped in an OV2640 (keeping the OV5640 for
  another project); esp32-camera detects either. The OV2640 has less
  dynamic range: with bright sky in the top half the wall comes out dark,
  so raise AE level in camera settings (still `ae_level` 0 on 2026-12-01;
  daytime wall gray ~28). Tilting the camera down to cut out sky would also
  let the wall set exposure. `/api/info` and the settings header
  show the sensor model (v14).
  GPIO 13 is the camera pixel clock: never use it for anything else (the user
  first wired the LEDs there).
- **Framework:** Arduino (arduino-cli), not ESP-IDF. Ported from the user's
  MiniBot ESP32_CAM sketch; S3 UART link, console, sleep and voice gateway
  were removed.
- **Updates:** OTA from this public repo; USB is only for the first flash.
- **No secrets in source:** repo and binaries are public. Default station
  Wi-Fi is empty; it is set on the web page.
- **LED strip:** whole strip one color (green > 2 free, orange 2–1, red 0);
  the 7-segment digit was dropped. `config.h` colors are defaults only; colors
  saved on the page take priority.

## Installation geometry

- Mounted 2026-11-30 (final position for now). Camera looks horizontally
  across the lane. The bottom half of the frame is a plain wall behind the
  lane; passing cars cover it. Above the wall line (~51% of the height): a car
  parked outside the garage entrance (never counted), two black pillars,
  trees and sky. Detection only checks rows below `DETECT_TOP` (55%) so those
  are ignored (v9).
- Entering cars move left → right in the picture (free spaces −1); leaving
  cars move right → left (+1). If reversed after mounting, toggle **Mirror**
  in camera settings and save (no code change). Count is clamped to 0..total.
- LED strip on a side wall, at least 1 m away, likely above the camera.
- Some fixed lighting; headlights add light but are not aimed at the camera.
- A motion-sensor lamp right under the device lights an approaching car
  (told 2026-12-01). Risk: a lamp switching on or off changes the whole wall
  while the background is frozen, so a pass may last until
  `DETECT_TIMEOUT_MS` and end in "background reset" without a count, or
  start/end positions get skewed. Check night logs and snapshots for it.
  It also switches on in daylight (likely little effect) and stays on "a
  couple of minutes" (unmeasured; the user can measure if needed). Expect
  the switch-off as a "motion too long" event a fixed time after a pass;
  that gap gives the on-time.
  Confirmed 2026-12-01: lamp on turns the wall from ~28 to bright yellow,
  lamp off turns the frame black; both end in "motion too long". Log gaps
  between on and off events suggest ~25–40 s on-time. It fired ~8 times
  between 15:52 and 15:58 UTC, some without a car in view (street
  headlights sweep the wall). With the lamp off at night the frame is black,
  so night detection depends on the lamp.
- The lane is a corridor, not a gate: cars do not stop, they only slow down
  for a sharp turn there.

## Current detection (v4, `car_counter/detect.cpp`)

- Task grabs each camera JPEG (VGA by default), copies it, releases the frame,
  decodes at 1/8 scale with `esp_jpeg` (80×60 at VGA) to grayscale.
- Background: blended toward the current frame (1/4 per frame) only while
  idle; frozen during motion; reset if motion lasts over `DETECT_TIMEOUT_MS`.
- Motion = more than `DETECT_MIN_AREA` % of pixels differ by over
  `DETECT_PIXEL_DIFF`. Tracks the mean column (0–100 %) of changed pixels.
- Event ends after `DETECT_END_FRAMES` quiet frames. Moved right by at least
  `DETECT_TRAVEL` % → entering (−1); left → leaving (+1); otherwise logged
  as "not a crossing" (v19; before, start/end edge zones).
- Every event is in the device log (`/settings` page or `/api/logs`), e.g.
  `Detect: 12% -> 85%, car entering`. Since v14 each end is preceded by
  `Detect: <ms> ms, <n> frames, x <min>-<max>%, area max <a>%, end <e>%`
  (area = % of checked pixels changed; end = largest area in the closing
  quiet frames).
- Snapshot review (2026-12-01, first 13 passes, 14:35–15:58 UTC):
  - With the OV2640 the sky sets exposure: daytime wall gray is ~28 (not
    113), a dark car body ~7. At `pixel_diff` 30 the body is invisible (car
    roof covering the wall = 1–3% changed); only hood/windshield
    reflections register. At 12: car 48–80%, frame noise 0%, so 12 is safe.
  - Effects at 30: one car split into two events 2 s apart; motion started
    at 50–64% and ended at 5–10%, so the edge rule never fired.
  - Cars cross in ~1–3 s, ~11 frames/s (13–34 frames per pass).
  - Direction confirmed by the user: right → left = leaving (+1), so
    Mirror stays off. All daytime passes reviewed were leaving.
  - Evening: every lamp switch gave "motion too long" (see Installation
    geometry); one car (15:33 UTC) was lost inside such a timeout.
- v19: a change that stays still for `settle_frames` (6, ~0.5 s; frame to
  frame changed area under `min_area`) becomes the background at once, logged
  as "scene settled" (lamp = one step, a moving car keeps changing; cars do
  not stop here, they only slow for a turn). Risk: a long uniform car body
  could look still; raise `settle_frames` if passes end in "scene settled".
  Direction is now by distance: end − start ≥ `travel` (40% of the width)
  → entering, the reverse → leaving; `travel` replaces `edge`.
- Tunables: defaults in `car_counter/config.h`; since v15 set on the
  website `/device` page and saved in NVS (no release needed):
  `DETECT_PIXEL_DIFF` 30, `DETECT_TOP` 55, `DETECT_MIN_AREA` 3 (% of the
  checked rows), `DETECT_TRAVEL` 40 (v19; was `DETECT_EDGE` 35),
  `DETECT_END_FRAMES` 3, `DETECT_TIMEOUT_MS` 10000, `DETECT_SETTLE_FRAMES` 6
  (v19), `DETECT_MIN_PEAK` 35 (v23) (config.h defaults). The website shows only the tunables the device
  reports.
  On the device since 2026-12-02 (settings rev 3): pixel_diff 12, top 55,
  min_area 8, travel 20, end_frames 8, timeout 10000, settle_frames 20.
- 2026-12-02 morning (rev 2): no car counted. A dark car body filling the
  wall barely changes frame to frame, so settle_frames 6 adopted it as
  background mid-pass; other passes moved only 8–31%, under travel 40.
  Rev 3 fixed most of it on 2026-12-03 (07:13, 08:24, 08:45 counted). Still
  missed: one pass 10% → 10% (x 10–36%), and one car at 08:41 broke into
  ~10 "scene settled"/"motion too long" events over 90 s (car stopped or
  maneuvering in view).
- A car filling the frame should still work: its front enters on one side and
  its tail leaves on the other. A person walking across is counted too: this
  is the main thing to fix.

## Tuning after mounting

1. Ask the user for `/capture` snapshots: empty lane (day and night), a car
   part-way through, a person walking past. Also log lines from real passes.
2. Check direction (Mirror) and that real cars produce clean
   start/end positions in the log.
3. Add the agreed person filter: estimate object length = leading-edge speed
   across the frame × time the frame stays covered (car ~4–5 m, person
   < 1 m). Needs the field of view at 60 cm (frame width in metres); measure
   from a snapshot with a known object, or ask the lens angle.
4. Consider moving detection tunables to the settings page (saved in NVS)
   so tuning does not need a release each time, plus a debug outline on the
   preview. Agreed earlier in principle, not built.
5. Short exposure against motion blur: set via camera settings (AEC off,
   manual exposure) and save; check headlights do not trigger false motion.
6. Only if simple filters fail: small on-device model (esp-dl).
7. Lighting: the user wants to be told if one set of detection parameters
   does not work for morning, evening and different weather, so dynamic
   adjustment (on the device or assisted by the website) can be planned.
   Check with hourly empty-lane snapshots and pass results by time of day
   (misses, false triggers). Not built.

## Release procedure

Bump `FIRMWARE_VERSION` in `car_counter/config.h`, run `tools/build.sh`, commit
source plus `car_counter/build/car_counter.ino.bin`. Pushing is blocked for
Claude by the auto-mode classifier: ask the user to push
(`! git push origin main`), then press **Check firmware** on `/settings`.
