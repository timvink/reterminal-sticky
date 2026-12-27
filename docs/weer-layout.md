# Screen layouts (Weer, menu, Tekenen)

The contract between the art (`tools/generate_art.py`, `assets/`) and the firmware. All coordinates are in pixels on the 800×480 landscape frame, origin top left, rectangles as `x, y, w, h`. Mockups rendered from the real assets: `docs/mockups/`.

## Characters: original mascots, not Pokémon

The art uses three **original** mascots instead of Pikachu, Bulbasaur and Squirtle. That was a deliberate choice, not a refusal by the image model: the Pokémon are someone else's copyrighted characters, so we don't draw them (nor trace the official artwork). The directory ids therefore **differ from `docs/spec.md`**:

| Id (rotation index) | Name | Look |
|---|---|---|
| `beer` (0) | Bolle | round bear cub, small round ears, light grey fur, white tummy |
| `konijn` (1) | Kiki | bunny, very long upright ears, white fur |
| `dino` (2) | Dirk | little dinosaur, round back spikes, thick tail, light grey |

Rotation: `["beer", "konijn", "dino"][day_of_year % 3]`. Files: `assets/pokemon/<id>/<outfit>.png`, 320×400, same 8 outfit ids as the spec. Everything else under `assets/` follows the spec names exactly.

## Fonts

One family: **Nunito** (SIL Open Font License 1.1), variable font `ofl/nunito/Nunito[wght].ttf` from [google/fonts](https://github.com/google/fonts) at commit `d50d12f162efc7bde4ce60f64b03949c56c9f317`, SHA-256 `bb55a5ca5c2042335b3991af27c4d0705d0ef41cac6164ac737fd8f2a1e85207`. Rasterise the named weight instance (wght axis value). Glyphs needed: `0-9 : ° - / …` plus Dutch lowercase/uppercase letters and `,`.

| Use | Weight | Size (px) |
|---|---|---|
| Clock | Black (900) | 128 |
| Temperature | Black (900) | 96 |
| Date | ExtraBold (800) | 36 |
| "nu" / "straks" | ExtraBold (800) | 26 |
| Clothing labels | ExtraBold (800) | 22 |
| Menu tile labels | Black (900) | 64 |
| Tekenen messages | ExtraBold (800) | 40 |
| Tekenen counter "3/10", prompt line | Bold (700) | 28 |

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
| Weather later icon | `672, 180, 120, 120` | for the worst weather in the coming ~6 h of today |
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

Opened by a touch. Two tiles, side by side.

| Element | Rect | Notes |
|---|---|---|
| Tile "Weer" | `40, 40, 340, 400` | rounded rectangle, radius 32, 6 px black border, white fill |
| Tile "Tekenen" | `420, 40, 340, 400` | same |
| Icon | tile `x + 70, y + 60`, 200×200 | `assets/ui/weer.png`, `assets/ui/tekenen.png` |
| Label | centred in tile, baseline tile `y + 340` | Nunito Black 64: "Weer", "Tekenen" |
| Selected tile (UP/DOWN) | same rect | border 14 px instead of 6 px |

Touch targets are the whole tile rects.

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
