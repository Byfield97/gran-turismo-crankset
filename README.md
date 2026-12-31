# Gran Turismo Crankset

A mechanical bicycle crankset watchface for **Pebble Time** (`basalt`, 144×168) and **Pebble Time 2** (`emery`, 200×228), inspired by a 1979 Univega Gran Turismo.

Install from the Pebble App Store: https://apps.rePebble.com/73c9d92620b94ba1b612de5c

## Screenshots

| Pebble Time Dark (`basalt`) | Pebble Time Light (`basalt`) | Pebble Time 2 (`emery`) |
| :---: | :---: | :---: |
| ![Gran Turismo Crankset Dark on Pebble Time](screenshot_basalt_dark.png) | ![Gran Turismo Crankset Light on Pebble Time](screenshot_basalt_light.png) | ![Gran Turismo Crankset on Pebble Time 2](screenshot_emery.png) |

## Features

- **5-Bolt Hub Hour Display:** Crisp 12-hour numeral centered inside a cream chainring hub with five bolts aligned to the spider arms.
- **Analog Crank Arm & Level Pedal:** Tapered crank arm rotates 6° per minute around a 60-tooth chainring, carrying an always-horizontal orange cage pedal (plus a recessed opposite crank stub).
- **Wrapped Roller Chain & Minute Porthole Cog:** A continuous roller chain runs tangentially off both sides of the crankset and wraps around the lower arc of the toothed 15-tooth minute cog framing bold zero-padded exact minutes (`00`–`59`).
- **Date & Built-In Pebble Weather Plugin:** Toggleable bottom-left date (`DEC / 30`) and bottom-right weather temperature and Pebblescope-style condition icons (`sun`, `partly_cloudy`, `cloudy`, `rain`, `snow`, `rain_and_snow`, and `storm`) powered by the Pebble app's built-in weather plugin (no API key required).
- **Wrist-Flick Minute Porthole Peek:** Flick your wrist to cycle the minute porthole through **Battery %** (with mini gauge, charging yellow, and low-battery red at `≤ 20%`) and **daily step count** (with mini footprints; auto-reverts after 3.5s, configurable in settings to Battery & Steps, Battery only, Steps only, or Off).
- **Automatic Sunrise / Sunset Themes:** Switches automatically between **A2 Bright Teal** (daytime) and **C Night** (nighttime) using plugin sun times or an offline NOAA solar calculation from your saved Pebble weather location (with geolocation and 6:00–19:00 fallbacks).
- **Clay Settings Override:** Choose **Auto (sunrise / sunset)**, **Always light (Bright Teal)**, or **Always dark (Night)**, toggle date and weather visibility, and configure the wrist-flick porthole mode in the Pebble app settings.
- **Battery Efficient & Persistent:** Updates on `MINUTE_UNIT` with no second hand, dynamically subscribes to accel tap only when flick peek is enabled, and persists settings and last known weather/sun values on-watch.

## Build & Install

Requires the Pebble SDK (4.44+ recommended for built-in weather plugin support) and `pebble` CLI tool.

```bash
npm install
pebble build
pebble install --emulator basalt
pebble install --emulator emery
```

To inspect or test the settings page in the emulator:

```bash
pebble emu-app-config --emulator basalt
```

## License

Built by Clay (Byfield97).
