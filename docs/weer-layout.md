# Screen layouts (Weer, menu, Agenda, Tekenen)

The contract between the art (`tools/generate_art.py`, `assets/`) and the firmware. All coordinates are in pixels as the viewer sees the screen, origin top left, rectangles as `x, y, w, h`: 800×480 held landscape, 480×800 held portrait ([Portrait](#portrait)). Mockups rendered from the real assets: `docs/mockups/`.

## Characters: original mascots, not Pokémon

The generated art uses three **original** mascots: the Pokémon are someone else's copyrighted characters, so we don't draw them (nor trace the official artwork). Their official artwork joins the rotation only in a local build ([spec.md](spec.md)).

| Id | Name | Look |
|---|---|---|
| `beer` | Bolle | round bear cub, small round ears, light grey fur, white tummy |
| `konijn` | Kiki | bunny, very long upright ears, white fur |
| `dino` | Dirk | little dinosaur, round back spikes, thick tail, light grey |

Rotation: the sorted folders under `assets/pokemon/`, `day_of_year % count`. Files: `assets/pokemon/<id>/<outfit>.png`, 320×400, same 8 outfit ids as the spec. Everything else under `assets/` follows the spec names exactly.

## Fonts

One family: **Nunito** (SIL Open Font License 1.1), variable font `ofl/nunito/Nunito[wght].ttf` from [google/fonts](https://github.com/google/fonts) at commit `d50d12f162efc7bde4ce60f64b03949c56c9f317`, SHA-256 `bb55a5ca5c2042335b3991af27c4d0705d0ef41cac6164ac737fd8f2a1e85207`. Rasterise the named weight instance (wght axis value). Glyphs needed: `0-9 : ° - / …` plus Dutch lowercase/uppercase letters and `,`.

| Use | Weight | Size (px) |
|---|---|---|
| Clock | Black (900) | 128 |
| Temperature | Black (900) | 96 |
| Date | ExtraBold (800) | 36 |
| "nu" / "straks" | ExtraBold (800) | 26 |
| Clothing labels | ExtraBold (800) | 22 |
| Menu tile labels | Black (900) | 48 |
| Agenda day; the date in place of a hidden clock | Black (900) | 64 |
| Tekenen messages; Agenda titles (1–2 events) | ExtraBold (800) | 40 |
| Tekenen counter "3/10", prompt line; Agenda titles (3–4 events) | Bold (700) | 28 |

Text is always black (0) on white and rasterised **1 bit per pixel** (a pixel is black when the glyph covers ≥ 50 % of it, e.g. FreeType mono rendering), so it looks the same on a full and a partial refresh. The mockups render text this way.

## Grey levels and partial refresh

Assets are 8-bit grey + alpha, already snapped to the levels 0/85/170/255, with a hard (0 or 255) alpha. Convert pixel value `v` to 2 bpp as `v // 85` (0 = black … 3 = white), alpha < 128 = transparent.

On a **partial (B/W) refresh** turn the 2-bpp frame into 1 bpp with a **4×4 ordered (Bayer) dither in absolute screen coordinates**, so that greys keep the same pattern from frame to frame and do not shimmer:

```
B = [[ 0,  8,  2, 10],
     [12,  4, 14,  6],
     [ 3, 11,  1,  9],
     [15,  7, 13,  5]]
white = v * 16 > B[y % 4][x % 4] * 255 + 127   # v in 0..255
```

Level 0 stays black, 255 white, 85 becomes ~1/3 white, 170 ~2/3 white. The `*-bw.png` mockups use exactly this rule.

## Weer

```
x: 0        336                                        792 800
   +--------+---------------------------------------------+
   |        | 07:42                          (clock)      |  y 4
   | mascot | ma 28 dec                      (date)       |  y 134
   | 320x400|  8°        [nu icon] [straks icon]          |  y 180
   |        |             nu        straks                |
   |        | [icon] [icon] [icon] [icon]    (clothes)    |  y 344
   |        | label  label  label  label                  |
   +--------+---------------------------------------------+  y 480
```

| Element | Rect | Notes |
|---|---|---|
| Mascot | `8, 72, 320, 400` | the 320×400 image, which is already bottom-aligned inside its canvas |
| Clock "07:42" | `336, 4, 456, 124` | Nunito Black 128, left-aligned at x 336, baseline y 118. Always `HH:MM`, 24 h. |
| Date "ma 28 dec" | `336, 134, 456, 40` | Nunito ExtraBold 36, left-aligned, baseline y 166. Weekday `ma di wo do vr za zo`, month `jan feb mrt apr mei jun jul aug sep okt nov dec`. |
| Temperature "8°" | `336, 180, 208, 150` | Nunito Black 96, left-aligned, vertically centred on the icon row (baseline y 290). The actual (not feels-like) temperature, rounded, with an ASCII `-` for negatives. "-12°" is 196 px wide and still fits. |
| Weather now icon | `548, 180, 120, 120` | `assets/weather/<id>.png` |
| "nu" label | `548, 302, 120, 30` | Nunito ExtraBold 26, centred under the icon |
| Weather later icon | `672, 180, 120, 120` | for the worst weather in the next 6 h of today |
| "straks" label | `672, 302, 120, 30` | Nunito ExtraBold 26, centred |
| Clothing row | `336, 344, 456, 136` | 96×96 icons at y 344, label baseline y 464 |

**Clothing row**: `n` icons (1 to **4**, never more), spread evenly: slot width `456 / n`, icon centred in its slot, label (Nunito ExtraBold 22) centred under its icon. The widest label at `n = 4` is "winterjas" (97 px) < 114 px slot.

**Clock hidden** (time not trusted): leave the clock rect blank and draw the date in its place at Nunito Black 64 (baseline y 90); the date rect stays empty.

**Updates**: the clock and date change every minute (partial refresh). Mascot, temperature, weather and clothes change only on a weather fetch; draw those with a full refresh.

### Clothes per outfit (icons left to right)

The outfit and the clothes follow `docs/spec.md` ("What to wear"); this is the icon order.

| Outfit | Icons |
|---|---|
| `zomer` | `t_shirt`, `korte_broek`, `sandalen` |
| `trui` | `trui`, `schoenen` |
| `dunne_jas` | `dunne_jas`, `schoenen` |
| `jas` | `jas`, `schoenen` |
| `winterjas` | `winterjas`, [`muts`], `schoenen` |
| `ijskoud` | `winterjas`, `muts`, `sjaal`, `wanten` |
| `regen` | `regenjas`, `regenlaarzen` |
| `sneeuw` | `winterjas`, [`muts`], [`wanten`], `snowboots` |

[`muts`] only when the actual temperature is ≤ 3 °C or the feels-like ≤ 0 °C; [`wanten`] only below −2 °C feels-like.

Rain below 4 °C feels-like, or heavy rain: `regenlaarzen` instead of `schoenen`. `ijskoud` + rain: `winterjas`, `muts`, `wanten`, `regenlaarzen` (the sjaal is dropped to stay at 4 icons; the mascot still wears it).

The mascot art always shows the full outfit: the `winterjas` and `sneeuw` mascots wear a hat (and `sneeuw` mittens) even when the row leaves `muts`/`wanten` out.

### Labels (one per clothing icon)

| Icon | Label | Icon | Label |
|---|---|---|---|
| `t_shirt` | t-shirt | `muts` | muts |
| `korte_broek` | korte broek | `sjaal` | sjaal |
| `trui` | trui | `wanten` | wanten |
| `dunne_jas` | dunne jas | `schoenen` | schoenen |
| `jas` | jas | `regenlaarzen` | laarzen |
| `winterjas` | winterjas | `snowboots` | laarzen |
| `regenjas` | regenjas | `sandalen` | sandalen |

"korte broek" and "dunne jas" only occur with 2 or 3 icons, where the slot is wide enough.

### Weather icon from the Open-Meteo `weather_code` (WMO)

| Codes | Icon |
|---|---|
| 0, 1 | `zon` |
| 2 | `half_bewolkt` |
| 3 | `bewolkt` |
| 45, 48 | `mist` |
| 51–57, 61, 80 | `beetje_regen` |
| 63, 65, 66, 67, 81, 82 | `veel_regen` |
| 71–77, 85, 86 | `sneeuw` |
| 95–99 | `onweer` |

## Menu

Opened by a touch or a button. Three tiles, side by side; it opens with the active app's tile selected.

| Element | Rect | Notes |
|---|---|---|
| Tile "Weer" | `16, 40, 246, 400` | rounded rectangle, radius 32, 6 px black border, white fill |
| Tile "Agenda" | `277, 40, 246, 400` | same |
| Tile "Tekenen" | `538, 40, 246, 400` | same |
| Icon | tile `x + 23, y + 60`, 200×200 | `assets/ui/weer.png`, `assets/ui/agenda.png`, `assets/ui/tekenen.png` |
| Label | centred in tile, baseline tile `y + 340` | Nunito Black 48: "Weer", "Agenda", "Tekenen" ("Tekenen" is 193 px; at 64 px it would not fit) |
| Selected tile (UP/DOWN) | same rect | border 14 px instead of 6 px |

Touch targets are the whole tile rects.

## Agenda

The day shown above (today unless a day was picked), the week strip below. Without an agenda covering today: the message layout of Tekenen with `assets/ui/agenda.png` and "Nog geen agenda".

| Element | Rect | Notes |
|---|---|---|
| Day | baseline `24, 72` | Nunito Black 64: "Vandaag", "Morgen", "Gisteren", else the day's name ("Donderdag") |
| Date | right-aligned at x 776, baseline 68 | Nunito ExtraBold 36: "do 31 dec" |
| 5–6 events | two columns of three rows: cells at x 24 / 412, y 94 / 160 / 226, 372 × 66 | small icon 48×48 at `x, y + 9`; from `x + 60`, baseline `y + 42`/`44`: the time (ExtraBold 22) then the title (Bold 28), cut with "…" |
| 1–2 events | rows at y 96 and 196, 96 high | icon 96×96 at x 24 (`assets/agenda/<icon>.png`); from x 136, baseline row `y + 62`: the time ("14:15", ExtraBold 36) then the title (ExtraBold 40), cut with "…" at x 776 |
| 3–4 events | a 2×2 grid: cells at x 24 / 412, y 96 / 196 | icon 96×96; from cell `x + 108`: the time (ExtraBold 22, baseline `y + 26`), then the title (Bold 28, at most two lines in 256 px, line height 32, first baseline `y + 56`, or `y + 42` without a time) |
| No events | centred, baseline 214 | ExtraBold 40: "Niks op de agenda" |
| Rule | `0, 298, 800, 3` | black |
| Week strip | 7 columns of 103 px from x 40, from y 306 | the week (Monday–Sunday) of the day shown |
| Column label | centred, baseline 337 | ExtraBold 22: "ma 28". Today: white on a black box (`x + 10, 314, 83, 30`); days before today in dark grey |
| Column icons | 48×48, 2×2 at column centre `−50 / +2`, y 352 / 402; the last of an odd count centred (`−24`) | `assets/agenda_klein/<icon>.png`, the day's events in order; with more than 4, three and "+N" (Bold 28) in the fourth place |
| Day shown | `x + 2, 306, 99, 170` | rounded frame, radius 12, 4 px black |
| Arrow | right: tip at `792, 392`; left: tip at `8, 392` | a black triangle 24 wide, 48 high: to next week (on this week) or back (on next week) |

Touch targets: a tap at y ≥ 298 picks the column's day, or the other week left of x 40 or right of x 761; a tap above the strip opens the menu.

## Portrait

Held upright (either way round), the screen is 480×800 and every view has its own layout; held upside down in landscape, the landscape one turned over. The firmware draws in these coordinates and `sticky::Canvas` turns them onto the panel (`rotation` in `gfx.h`); touch points are turned back with `sticky::from_panel`. A turn gets a full refresh. Mockups: `docs/mockups/*-staand-*.png`.

**Weer**

| Element | Rect | Notes |
|---|---|---|
| Clock "07:42" | centred at x 240, baseline 124 | Black 128. Hidden: the date in Black 64, centred, baseline 120 |
| Date | centred at x 240, baseline 172 | ExtraBold 36 |
| Temperature | `16`, baseline 266 | Black 96, left-aligned; "-12°" fits above the mascot |
| "nu" icon, label | icon `16, 284, 120, 120`; label centred at x 76, baseline 430 | as in landscape |
| "straks" icon, label | icon `16, 448, 120, 120`; label baseline 594 | |
| Mascot | `156, 264, 320, 400` | |
| Clothing row | `0, 672, 480, 128` | `n` icons in slots of `480 / n`, label baseline 790 |

**Menu**: the three tiles stacked, `20, 20 / 280 / 540, 440, 240`; icon at tile `x + 20, y + 20`, label centred at tile `x + 330`, baseline `y + 138`. Touch targets are the tiles.

**Agenda**

| Element | Rect | Notes |
|---|---|---|
| Day | `16`, baseline 70 | Black 64 |
| Date | `16`, baseline 118 | ExtraBold 36, under the day |
| 1–4 events | rows of 108 from y 140 | icon 96×96 at x 16; from x 128 the time (ExtraBold 22, baseline `y + 26`) and the title: ExtraBold 40 on one line (baseline `y + 60`, `y + 66` under a time) if it fits 336 px, else Bold 28 in up to two lines |
| 5–6 events | rows of 72 from y 140 | as the landscape small cells, 448 wide |
| No events | centred, baseline 340 | "Niks op de agenda" |
| Rule | `0, 576, 480, 3` | |
| Week strip | 7 columns of 61 px from x 24, from y 584 | day ("di", ExtraBold 22, baseline 612) over its number (Bold 28, baseline 640); today white on black (`x + 6, 590, 49, 56`); one 48 px icon a row at y 650 / 700 / 750, with more than 3 two and "+N" |
| Day shown | `x + 2, 584, 57, 212` | rounded frame |
| Arrow | right: tip at `476, 692`; left: tip at `2, 692` | |

Touch: as landscape, the strip from y 576; left of x 24 or right of x 451 is the other week.

**Tekenen**: the message screens put the icon at `140, 150` and the message in up to three centred lines of 440 px (ExtraBold 40, first baseline 420, line height 52). A drawing (always made landscape) is scaled to the width, `0, 196, 480, 288`: each pixel the mean of its 5:3 source area, Floyd–Steinberg dithered to the 4 greys. The counter is at `376, 16, 88, 40`; the prompt under the drawing in up to three centred lines of 440 px (ExtraBold 36, first baseline 560, line height 46).

## Tekenen

All message screens share one layout: an icon in the middle and one or two lines of text under it.

| Element | Rect | Notes |
|---|---|---|
| State icon | `300, 50, 200, 200` | from `assets/ui/` |
| Message | `30, 280, 740, 120` | Nunito ExtraBold 40, centred, first baseline y 320; if it does not fit 740 px, split into the two most balanced lines (line height 52) |

| State | Icon | Message |
|---|---|---|
| Start (Tekenen opens here) | `microfoon` | Houd de knop ingedrukt en vertel wat ik moet tekenen |
| Recording | `microfoon` | Ik luister… |
| Working | `potlood` | Ik ben aan het tekenen… |
| `not_understood` | `niet_verstaan` | Ik verstond je niet, probeer het nog eens |
| `refused`, `rejected` | `mag_niet` | Dat mag ik niet tekenen, probeer iets anders |
| `failed` | `niet_verstaan` | Het lukte niet, probeer het nog eens |
| Homelab unreachable | `geen_verbinding` | Tekenen werkt alleen thuis |

**Drawing view**: the drawing fills the screen (`0, 0, 800, 480`). On top of it:

| Element | Rect | Notes |
|---|---|---|
| Counter "3/10" | `704, 8, 88, 40` | white rounded box (radius 10, 3 px black border), Nunito Bold 28 centred; 1 = newest |
| Prompt | `0, 436, 800, 44` | white band with a 3 px black line on top, Nunito Bold 28 centred, cut with "…" to fit 780 px |
