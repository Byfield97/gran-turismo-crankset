# Gran Turismo Crankset — Watchface Spec

Status: design approved by Clay, 2026-12-30; all open questions resolved
same evening. Phase 1 built 2026-12-30 (C, basalt+emery), dial approved by Clay same
evening (12-hour format always). Phase 2 built 2026-12-30: PKJS subscribes
to the built-in weather plugin (`weather/location`: temperature,
condition, condition_code, sunrise, sunset) and saved weather location
(`preferences/weather_location`), weather icon + temperature bottom-right,
auto theme by sunrise/sunset (offline NOAA calculation from saved weather
coordinates or geolocation fallback when the plugin omits sunrise/sunset;
fixed 6:00-19:00 last-resort fallback), Clay settings page with
auto/light/dark manual override, last known values persisted on watch.
Verified 2026-12-30 on both basalt and emery emulators (fixed
`condition_code.longText` extraction so live emulator weather now shows both
`18°` and the partly-cloudy icon, added NOAA Palo Alto sunrise/sunset
calculation `442/1019`, polished spider hole draw order, `SR`/`SW` Emery
aspect scaling, chainring bolt alignment, pedal/sun contrast, `UNIVEGA`
clearance, rain/snow gap, and AppMessage/persistence guards).
Name: **Gran Turismo Crankset** (footer on dial: "Gran Turismo - '79").
Inspired by Clay's 1979 Univega Gran Turismo: metallic teal-blue frame, tan bar
tape, cream frame bag/sidewalls, silver hammered fenders, black saddle,
SR Apex triple crankset, Wald basket / Jack front rack, Velo Orange fenders.

## Concept

Its own watchface (not a Pebblescope theme), built from bicycle mechanical
parts. The dial is a crankset: you read the hour in the hub, the minutes
analog-style from the crank arm, and the exact minutes in a derailleur
jockey-wheel porthole at the bottom.

## Platforms

- **Primary: OG Pebble Time, 144×168** — all geometry below is in OG pixels.
- Pebble Time 2 (200×228): scale geometry by ~1.36, keep proportions.
- Pebble Round 2 (180×180): **skipped for v1** (Clay's choice, 2026-12-30).
  Adapt after the rectangular version is real; bottom row + footer will
  need rework for the round lower arc.

## Layout (OG Time, 144×168)

- Crankset center: (72, 64)
- Chainring teeth: radius 48, 60 teeth (one per minute)
- Outer ring: radius 41; inner triple ring: radius 33, dashed
- Five-arm spider behind the rings, arms at 72° spacing, lightening holes
- Hour hub: cream circle radius 23 at center, five chainring bolts (r 2.6,
  bolt circle radius 17), hour numeral centered (~30px bold)
- Crank arm: tapered polygon from center, length ~48, angle = minutes × 6°
  (0 min = straight up, clockwise)
- Pedal: 26×10 orange rounded rect at crank tip, **stays level** as the
  crank rotates (counter-rotated, like a real pedal on its spindle),
  with three cage bars
- Opposite crank: short stub at crank angle + 180°, ~40% opacity
- Chain: two dashed lines from lower chainring tangents down to the
  jockey wheel
- Minute porthole: center (72, 136), toothed outer ring radius 17,
  cream inner circle radius 14, minute numeral (~16px bold, zero-padded),
  derailleur cage arms either side
- Date: bottom-left, centered x=24 — month abbrev over day number
  (e.g. DEC / 30)
- Weather: bottom-right, centered x=120 — small condition icon over
  temperature (e.g. sun + 58°)
- Curved script: "UNIVEGA" letterspaced along an arc of radius 56 centered
  on the crankset, following the top of the chainring
- Footer: italic "Gran Turismo - '79", centered, y≈164

## Palette (Pebble-safe, 64-color: 00/55/AA/FF steps only)

### Light — A2 Bright Teal
| Role | Color |
|---|---|
| Dial background | `#00AAAA` |
| Spider / rings / cage | `#005555` |
| Teeth / chain / crank / text | `#000000` |
| Hour hub + minute porthole | `#FFFFAA` (cream) |
| Pedal | `#FF5500` (orange, black outline + cage bars) |
| Weather icon | `#FFAA55` |

Contrast: black on `#00AAAA` 7.3:1; black on cream 20.1:1.
Orange on teal alone is ~1.1:1 — it only works as the outlined pedal,
never as text or a thin line in light mode.

### Dark — C Night
| Role | Color |
|---|---|
| Dial background | `#000000` |
| Spider / rings / cage | `#00AAAA` |
| Teeth / chain | `#AAAAAA` (silver) |
| Crank arm | `#FFFFAA` (cream) |
| Hour hub + minute porthole | `#FFFFAA`, black numerals |
| Pedal + footer script | `#FF5500` |
| Date month / weather icon | `#00AAAA` / `#FFAA55` |
| Curved UNIVEGA | `#AAAAAA` |

Contrast: cream on black 20.1:1; `#00AAAA` on black 7.3:1;
orange on black 6.6:1; silver on black 9.0:1.

## Behavior

- Update once per minute (battery-friendly); no second hand.
- **Static tick, no wrist-flick animation** (Clay's choice, 2026-12-30,
  after seeing animated mockups of pedal-stroke and chain/jockey-spin
  options): crank steps 6° each minute and otherwise sits still.
- Pedal remains horizontal at every crank angle.
- Hour always 12-hour format (Clay's choice, 2026-12-30, overriding the
  earlier respect-the-setting plan); minute porthole always zero-padded.
- Light/dark: **auto by sunrise/sunset** (Clay's choice, 2026-12-30) —
  Bright Teal between sunrise and sunset, Night outside; manual override
  in settings. Sunrise/sunset source: weather plugin if it exposes them,
  else computed in PKJS from location/date; fall back to last known or
  fixed 6 AM/7 PM if unavailable.
- Weather via the Pebble app's **built-in weather plugin** (Clay's choice,
  2026-12-30): PebbleKit JS subscribes to the plugin source, receives
  temperature + condition, forwards via AppMessage. No own weather API,
  API key, or location lookup; follows the provider/locations/units Clay
  already chose in the Pebble app. Requires `Location` permission in
  `usesPermissions` (manifestVersion 2, SDK 4.44+). Show last known value
  when stale/offline; hide gracefully if never received.

## Implementation notes (Pebble C)

- No text-on-path in Pebble C: draw "UNIVEGA" as individual glyphs rotated
  along the arc, or pre-render the curved script as a bitmap per theme.
- Chainring teeth: precompute 60 tooth points; draw as short radial lines
  or a dashed circle approximation — check readability at 144px wide.
- Crank arm: GPath polygon rotated by minute angle; pedal drawn unrotated
  at the computed tip position.
- Spider, rings, chain, cage: circles + lines; all static except crank,
  pedal, numerals, weather — cache static layer if redraw cost matters.
- Fonts: Pebble system bold for numerals; footer italic needs a bundled
  font or pre-rendered bitmap (system fonts have no true italic).

## Open questions

1. ~~Weather source~~ — resolved 2026-12-30: Pebble built-in weather plugin.
2. ~~Auto light/dark~~ — resolved 2026-12-30: auto by sunrise/sunset, manual override.
3. ~~Round 2 layout~~ — resolved 2026-12-30: skip Round for v1.
4. ~~Wrist-flick animation~~ — resolved 2026-12-30: static tick, no animation.
5. ~~Name~~ — resolved 2026-12-30: **Gran Turismo Crankset**.

## Build plan (agreed to plan, 2026-12-30; no code started)

0. **Recon first:** inspect Clay's existing Pebblescope project on his Mac
   (read-only, with his go-ahead) to learn his toolchain — Pebble C vs
   Alloy/JS, SDK version, project layout, settings/config patterns, how
   themes and the wrist-flick peek were done. Reuse his conventions instead
   of inventing new ones. Quit any app opened on his Mac; keep usage low.
1. **Scaffold:** new project "Gran Turismo Crankset", basalt (OG Time) +
   emery (Time 2) targets, `usesPermissions: [Location]`, message keys for
   temperature/conditions/settings.
2. **Static dial:** rings, 60 teeth, spider + lightening holes, chain,
   cage, curved UNIVEGA (glyph-by-glyph or bitmap), footer. Emulator
   screenshot vs. the approved mock; Clay eyeballs evenness before moving on.
3. **Time logic:** crank angle = minutes × 6°, level pedal, opposite stub,
   hour hub, minute porthole, date; minute-tick updates; 12/24h.
   Edge-check pedal overlap at :00 (script), :15/:45 (ring sides),
   :30 (minute porthole).
4. **Themes:** A2 Bright Teal light / C Night dark, auto by sunrise/sunset
   with manual override in settings; fallback times if sun data unavailable.
5. **Weather:** PKJS subscribes to built-in weather plugin, forwards
   temperature + condition via AppMessage; icon mapping (sun/cloud/rain/
   snow/etc.); stale/offline keeps last value.
6. **Time 2 pass:** scaled geometry, emulator screenshots both themes.
7. **On-watch test:** real OG Time, readability in daylight, battery over
   a few days, weather freshness, sunrise/sunset flip.
8. **Release prep:** icon, screenshots, store listing copy, versioned .pbw.

### Risks / unknowns
- Curved script + italic footer may need pre-rendered bitmaps per theme.
- 60 individual teeth may mush at 144px; fallback is dashed-ring teeth.
- Weather plugin requires recent Pebble mobile app (plugins in 2.0.0+);
  confirm Clay's app version during recon.
- Sunrise/sunset may not be exposed by the weather plugin; PKJS may need
  to compute them from location/date.
