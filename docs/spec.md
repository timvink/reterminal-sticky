# Sticky apps: spec

The Sticky hangs by the front door. Two boys (4, who can't read, and an older one who can) look at it before going outside, to see **what to wear** and **what's on** today and this week. Everything is Dutch. Visual first, a little text.

Runs on **battery** (750 mAh), charged now and then. It must last at least several days per charge; target two weeks.

## Decisions

- **Custom ESP-IDF firmware (C++)**, built on Seeed's open ESP-IDF components (`examples/esp-idf/` in [OSHW-reTerminal-Sticky](https://github.com/Seeed-Projects/OSHW-reTerminal-Sticky): e-paper SSD1677/SSD2677, GT911 touch, PCF8563 RTC, BQ27220 fuel gauge, buttons, PDM mic, deep sleep). It replaces the ESPHome firmware, because the per-minute clock on battery needs full control over sleep and e-paper partial refresh.
- **Partial refresh across sleep.** A partial refresh needs the previous frame. Chosen: deep sleep, and after each wake the previous frame is rebuilt by re-rendering the previous state, kept in RTC memory. It works on the device (0.75 s partial refresh after a deep-sleep wake); light sleep wasn't needed and would float the pins that hold the power latch and rails. Details and measurements: [power.md](power.md).
- **Time** comes from the PCF8563 RTC, set from SNTP at every weather fetch. Never show a time that may be wrong: if the clock can't be updated (night schedule), hide it.
- **Schedule** (asleep, on battery): the clock changes every minute from 07:45 to 09:15 on all days, and on the five-minute marks during the rest of its hours (weekdays 06:30–09:15 and 14:00–20:00, weekends 07:00–20:00); it wakes exactly on the mark, so the time is right when drawn and at most 4 minutes behind after. Outside those hours the date takes its place. The weather is fetched every hour, on the hour, from 06:00 to 20:00. Awake (in use, or on USB) the clock follows every minute. This is Weer's schedule; the Agenda and Tekenen have their own (below), since only the active app is shown while it sleeps.
- **On USB power** (GPIO9 HIGH) the device stays awake, so flashing and logs work and the screen responds at once.
- **Images live in flash**, converted at build time to 2 bits per pixel plus a 1-bit mask; 24 Pokémon images come to under 1 MB. The SD card shares the display's SPI bus and adds a file system for little gain at this size. It's for later, when there are many more Pokémon.
- **Drawings are cached on the device**: the last 10, as raw 2-bpp frames (96,000 bytes each) in a flash partition, so UP/DOWN works without Wi-Fi.
- **The agenda is cached on the device**: the last good one (about 3 KB) in NVS, so it shows when the homelab can't be reached.
- **Logs** go to UART0 (CH343P, `/dev/cu.usbmodem*`, 115200).

## Apps and navigation

- **Weer** (weather, the default), **Agenda** (the family calendar) and **Tekenen** (drawing).
- **The active app stays**: the app last opened from the menu is what the screen shows, also while it sleeps. Weer keeps its clock and weather, the Agenda shows today, and Tekenen keeps the drawing that was on the screen (a message such as "Ik verstond je niet" goes back to the microphone screen).
- **Touching the screen** (when awake) opens the **main menu**: three big tiles, an icon on each and a label below ("Weer", "Agenda", "Tekenen"), the active app's tile selected. Tap a tile to open the app; UP/DOWN + the AI button also work.
- If nothing is chosen within **60 s**, the menu goes back to the active app.
- Asleep on battery after the last input: Weer after 20 s, the Agenda after 60 s (back on today), Tekenen after 5 min.
- Buttons, active low: AI/mic (GPIO4, the grey one on top), UP (GPIO5), DOWN (GPIO6). Any button wakes the device from sleep and opens the menu (touch is off while it sleeps, see [power.md](power.md)); on Weer, a button opens the menu too.

## Weer

Location: Haarlem, 52.39 N, 4.65 E, timezone Europe/Amsterdam. Data: Open-Meteo forecast API over HTTPS, no key, fetched by the device itself (works on any Wi-Fi, needs no homelab).

The screen shows, in order of importance:

1. **What to wear**: one Pokémon dressed in that outfit (big), plus a row of big clothing icons with a one-word Dutch label under each (for the older boy to read aloud).
2. **The time**, big ("07:42"), plus a short date ("ma 28 dec"). The family is always in a hurry.
3. **The outside temperature**, big ("8°").
4. **The forecast, very simply**: an icon for now and one for the next 6 hours of today, the worst weather in them (sun, partly cloudy, cloudy, a little rain, lots of rain, thunder, snow, fog), e.g. "nu" and "straks".

The characters rotate daily (day-of-year mod their number, in sorted folder order under `assets/pokemon/`): the original mascots Bolle the bear (`beer`), Kiki the bunny (`konijn`) and Dirk the dinosaur (`dino`), each drawn in all 8 outfits, and Pikachu, Bulbasaur and Squirtle. OpenAI's image filter refuses to draw the Pokémon, so they appear as their official artwork without outfits (`<name>/default.png`); on their days the clothing icons alone say what to wear. That artwork is for the family's private use and is not in the repo: `uv run tools/generate_art.py official` downloads it for a local build; without it the three mascots rotate. A character folder's `<outfit>.png` is used when it exists, else its `default.png`.

### What to wear (Dutch kids, Haarlem wind)

Use the **feels-like** (apparent) temperature over the period they're outside (now through the next 6 hours, about a school day, taking the coldest). Dutch children are used to cool weather: 15 °C is a light jacket, not a winter coat.

| Feels like | Outfit id | Clothes shown |
|---|---|---|
| ≥ 22 °C | `zomer` | t-shirt, korte broek, sandalen/schoenen |
| 17–22 | `trui` | trui (sweater), schoenen; no jacket |
| 12–17 | `dunne_jas` | dunne jas (light jacket), schoenen |
| 4–12 | `jas` | jas (proper jacket), schoenen |
| −2–4 | `winterjas` | winterjas, muts (see below), schoenen |
| < −2 | `ijskoud` | winterjas, muts, sjaal, wanten |

A **muts** only when the actual temperature (the one on the screen) is ≤ 3 °C or the feels-like temperature ≤ 0 °C: Haarlem's wind easily brings the feels-like temperature below 4 °C at 9 °C, and nobody wears a hat then. **Sjaal and wanten** only below −2 °C feels-like.

Overrides:
- **Rain** expected while outside (≥ 50 % probability or ≥ 0.3 mm/h in the next 6 h): outfit `regen` (regenjas + regenlaarzen) when the feels-like temperature is ≥ 4 °C. Below that, keep the cold outfit with regenlaarzen instead of schoenen (`ijskoud` drops the sjaal to make room) and a rain icon.
- **Heavy rain** (≥ 2 mm/h): regenlaarzen always.
- **Snow**: outfit `sneeuw`: winterjas, muts and wanten by the rules above, snowboots.

These thresholds live in one pure C++ function with host unit tests.

## Tekenen

1. It opens on a big microphone icon and "Houd de knop ingedrukt en vertel wat ik moet tekenen". DOWN shows the latest drawing full screen (800×480), small "3/10" in a corner, and the spoken prompt as one line of text.
2. **Hold the AI button** → record from the PDM mic (16 kHz, 16-bit, mono, as long as it is held, at most 30 s, in PSRAM) and show a big microphone icon with "Ik luister…".
3. **Release** → POST the WAV to the homelab, show "Ik ben aan het tekenen…" with a pencil icon, poll until done (typically 20–60 s), then show the drawing.
4. UP/DOWN step back and forth through the last 10 drawings; UP from the newest goes back to the microphone.
5. Errors get a friendly picture + one line: not understood ("Ik verstond je niet, probeer het nog eens"), refused (`refused`: OpenAI's moderation, content-policy or IP filters, e.g. Pikachu; `rejected`: the service's own check that it suits a 4-year-old; both "Dat mag ik niet tekenen, probeer iets anders"), homelab unreachable, e.g. not at home ("Tekenen werkt alleen thuis").

## Agenda

The family calendar ("Familie" in Nextcloud): what's on today, big, and the week at a glance, so the older boy can look ahead. Events carry an icon the boys recognise (gym, birthday, holiday, ...); the homelab picks it from an emoji at the start of the event's title, or from its words.

1. It opens on **today**: "Vandaag" and the date, then today's events (at most 6): an icon, the time if it has one, and the title. Nothing on: "Niks op de agenda".
2. Below, **the week strip**: Monday to Sunday of this week, each day with its date and its events as small icons (with "+N" when they don't all fit); today is marked black, the day shown above has a frame.
3. **Tap a day** in the strip to see it above ("Morgen", "Donderdag", ...). The arrow at the strip's edge shows next week (and back). UP/DOWN step a day back or forward, within this week and next week; AI opens the menu; a tap above the strip too.
4. After 60 s without input it goes back to today, and on battery it sleeps showing today.
5. **Fetched** every half hour from 06:00 to 20:30 while the Agenda is the active app (an asleep Sticky wakes for it), and when it is opened if the last fetch is over 30 minutes old. At midnight it wakes to move today along. No agenda yet: "Nog geen agenda".

## Homelab drawing service API

Base URL `https://sticky.home.timvink.nl` (Caddy, LAN and NetBird only, valid Let's Encrypt certificate). It's a build-time setting, so the firmware can be pointed at a test instance on the Mac (plain HTTP) while the device isn't at home. Every request carries `Authorization: Bearer <drawings_token>`; the firmware gets the token from the vault at build time ([secrets.md](secrets.md)).

| Method, path | Body / response |
|---|---|
| `POST /api/drawings` | Body: `audio/wav` (16 kHz mono 16-bit PCM). The service takes up to 32 s (1,028,140 bytes with the 44-byte header; longer gets `413 too_large`); the device sends at most 30 s (960,044 bytes). → `202 {"id": "...", "status": "pending"}`, returned right away; the work runs in the background. `429 {"error": "busy"}` while it is working on too many. |
| `GET /api/drawings` | → `200 {"drawings": [{"id", "status", "prompt", "created"}]}`, newest first, at most 10. |
| `GET /api/drawings/{id}` | → `200 {"id", "status": "pending" \| "done" \| "failed", "prompt", "error"}`. `prompt` and `error` are null until set; `error` is a short code: `not_understood`, `refused`, `rejected`, `failed`. |
| `GET /api/drawings/{id}.png` | → the drawing (`409 not_ready` while pending, `422 {"error": "<code>"}` if it failed): **800×480 PNG, 8-bit grayscale, only the levels 0/85/170/255**, dithered. For people. |
| `GET /api/drawings/{id}.raw` | → the same frame for the device (409 and 422 as for `.png`): 96,000 bytes, 2 bits per pixel, rows top to bottom, 4 pixels per byte with the leftmost in the most significant bits, 0 = black … 3 = white. |

The same service serves the agenda:

| Method, path | Body / response |
|---|---|
| `GET /api/agenda` | → `200 {"start": "2026-12-28", "days": [{"date": "2026-12-28", "events": [{"title": "Noam gym", "icon": "gym", "time": null}, {"title": "Tandarts", "icon": "dokter", "time": "08:30"}]}, …]}`: exactly 14 consecutive days from `start`, the Monday of this week (Europe/Amsterdam). Per day at most 6 events (the device keeps no more): all-day ones first, then by start time; `time` is `"HH:MM"` or `null` (all day); an event of several days is on each of them. `title` has at most 24 characters, no emoji, nothing outside Latin-1. `icon` is one of `gym zwemmen verjaardag kerst pasen koningsdag oud_en_nieuw sinterklaas vakantie feest hart voetbal muziek dokter school logeren uitje ster`; the device shows `ster` for one it doesn't know. `502 {"error": "calendar_unavailable"}` when Nextcloud doesn't answer. |

The service transcribes Dutch speech (OpenAI), keeps it fit for children (moderation plus a system prompt; adventure, spooky things and silly toilet humour are fine, blood and gore are not), generates a black-and-white artwork with no text in a bold style the child names or a random one (linocut, ink brush, comic, cut paper, charcoal, folk art, poster) (OpenAI image model, landscape), and converts it to the PNG above. It keeps the last 10 drawings on disk.

## Display constraints

- 800×480, 4 grey levels on a full refresh. **Partial refreshes are black and white only**, and on this panel a partial refresh covers the whole screen, so greys degrade to B/W until the next full refresh. Art must therefore also look good **dithered to pure black and white**.
- A full refresh takes 1.5 s and flashes, too slow for opening the menu. It clears the faint trace partial refreshes leave, so opening an app, a new weather report, a changed agenda, a new day and each drawing get one; the menu, Tekenen's notes, the clock and picking a day in the Agenda change with partial refreshes (0.85 s).

## Assets (in this repo, `assets/`)

All PNG, 8-bit grayscale with alpha (transparent background), clean bold outlines, generated by `tools/generate_art.py` (OpenAI image model) and post-processed to these exact sizes. The firmware build converts them to 2 bpp plus a mask.

- `assets/pokemon/<beer|konijn|dino>/<outfit>.png`, 320×400 (w×h), for the outfits `zomer trui dunne_jas jas winterjas ijskoud regen sneeuw`: 24 images, one consistent style.
- `assets/pokemon/<pikachu|bulbasaur|squirtle>/default.png`, 320×400: the official artwork, dithered (`tools/generate_art.py official`); gitignored.
- `assets/weather/<zon|half_bewolkt|bewolkt|beetje_regen|veel_regen|onweer|sneeuw|mist>.png`, 120×120.
- `assets/clothes/<t_shirt|korte_broek|trui|dunne_jas|jas|winterjas|regenjas|muts|sjaal|wanten|schoenen|regenlaarzen|snowboots|sandalen>.png`, 96×96.
- `assets/ui/<weer|agenda|tekenen|microfoon|potlood|niet_verstaan|geen_verbinding>.png`, 200×200, for the menu tiles and the apps' states.
- `assets/agenda/<icon>.png`, 96×96, and `assets/agenda_klein/<icon>.png`, 48×48 (the same picture, for the week strip), for the agenda icons above.
