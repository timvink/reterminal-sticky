# /// script
# requires-python = ">=3.12"
# dependencies = [
#     "httpx2==2.18.2",
#     "numpy==2.5.5",
#     "pillow==13.0.0",
# ]
#
# [tool.uv]
# exclude-newer = "24 hours"
# ///
"""Generate and post-process the Sticky artwork, and render screen mockups.

Two stages, so post-processing can be re-run for free:

1. ``generate``: call the OpenAI image API for every item whose raw image is not
   cached yet (``--force`` regenerates), then post-process those items.
   Raw images live in the cache dir (``$STICKY_ART_CACHE`` or
   ``~/.cache/reterminal-sticky-art``), outside the repo.
2. ``process``: raw images -> ``assets/`` (remove background, trim, fit to the
   exact canvas, 8-bit grey + hard alpha, snapped to the 4 panel levels).

``preview`` writes per-item check images (on mid-grey, 4-level, B/W) to the
cache, ``mockups`` renders ``docs/mockups/``.

    OPENAI_API_KEY=... uv run tools/generate_art.py generate --only mascot/beer/regen
    uv run tools/generate_art.py process
    uv run tools/generate_art.py mockups
    uv run tools/generate_art.py official   # the Pokémon, gitignored
"""

from __future__ import annotations

import argparse
import base64
import hashlib
from io import BytesIO
import json
import os
import sys
import time
from dataclasses import dataclass
from datetime import UTC, datetime
from pathlib import Path

import httpx2
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

REPO = Path(__file__).resolve().parent.parent
ASSETS = REPO / "assets"
MOCKUPS = REPO / "docs" / "mockups"
BASES = Path(__file__).resolve().parent / "art-base"
CACHE = Path(os.environ.get("STICKY_ART_CACHE", Path.home() / ".cache" / "reterminal-sticky-art"))

MODEL = "gpt-image-2.6-sunburst"
QUALITY = "medium"
API = "https://api.openai.com/v1/images"

FONT_URL = (
    "https://raw.githubusercontent.com/google/fonts/"
    "d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl/nunito/Nunito%5Bwght%5D.ttf"
)
FONT_SHA256 = "bb55a5ca5c2042335b3991af27c4d0705d0ef41cac6164ac737fd8f2a1e85207"

LEVELS = (0, 85, 170, 255)

# --- Prompts ---------------------------------------------------------------

STYLE = (
    "Style: a clean children's picture-book / coloring-book illustration for a 4-year-old. "
    "Very thick, bold, uniform pure black outlines on every shape, simple rounded shapes, "
    "few details. Greyscale only: black outlines, white, and at most two flat greys "
    "(light grey #AAAAAA and dark grey #555555). Flat fills: no gradients, shading, "
    "texture, hatching or shadows. Fully transparent background: no ground, no scenery, "
    "no drop shadow, no frame, no text, no letters, no numbers."
)

MASCOT_STYLE = (
    STYLE + " One character only, standing upright, front view, full body from the top of "
    "the head (and ears) to the feet, centred, the figure filling most of the image height, "
    "arms held a little away from the body so the hands are clearly visible."
)

MASCOTS = {
    "beer": (
        "an original cute chubby bear cub mascot called Bolle: big round head with two small "
        "round ears, light grey (#AAAAAA) fur, a big white oval tummy patch, a white muzzle "
        "with a small black nose, big friendly black eyes with a white shine dot, a happy "
        "smile, short arms with round paws, short stubby legs"
    ),
    "konijn": (
        "an original cute bunny mascot called Kiki: white fur, two very long upright ears "
        "with light grey (#AAAAAA) insides, a round head and round body, big friendly black "
        "eyes with a white shine dot, a small black nose, a happy smile, two small front "
        "teeth, short arms, big flat feet"
    ),
    "dino": (
        "an original cute baby dinosaur mascot called Dirk: light grey (#AAAAAA) skin, a white "
        "belly, a row of rounded dark grey (#555555) spikes along the top of the head and "
        "back, a thick short tail curling out to one side, a big round head, big friendly "
        "black eyes with a white shine dot, a happy smile, short arms, sturdy round legs"
    ),
}

# Pokémon, for the family's private use. OpenAI's image filter refuses to draw them, so they use
# the official artwork (PokeAPI, by number), converted to the panel's greys, without outfits:
# assets/pokemon/<name>/default.png. The clothing icons say what to wear on their days.
POKEMON = {"pikachu": 25, "bulbasaur": 1, "squirtle": 7}
OFFICIAL_ART = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/other/official-artwork/{}.png"

FUR = {"beer": "light grey", "konijn": "white", "dino": "light grey"}

CLOTHES_RULE = (
    "The clothes must be big, simple and unmistakable even when the picture is shown tiny "
    "(about 300 pixels tall) on a black-and-white e-paper screen: exaggerate them like in a "
    "toddler's picture book. Keep the face, eyes and ears fully visible."
)

OUTFITS = {
    "zomer": "a white t-shirt with a big dark grey star on the chest, dark grey short trousers "
    "(shorts) that show bare legs, and open sandals with straps. Summer: no jacket, no hat.",
    "trui": "a thick knitted sweater (jumper) in dark grey with a white zigzag band across the "
    "chest, long light grey trousers and simple shoes. No jacket, no hat.",
    "dunne_jas": "a thin light zip-up spring jacket (windbreaker) in white with a dark grey zip, "
    "collar and cuffs, worn closed, long light grey trousers and simple shoes. No hat.",
    "jas": "a sturdy autumn jacket in dark grey, closed with big round white buttons, two "
    "pockets and a hood hanging down at the back, long light grey trousers and sturdy shoes. "
    "No hat, no scarf.",
    "winterjas": "a thick puffy padded winter coat in dark grey with horizontal quilted bands, "
    "reaching the knees, and a white knitted winter hat (beanie) with dark grey stripes and a "
    "big round pompom on top. No scarf, no mittens.",
    "ijskoud": "a thick puffy padded winter coat in dark grey with horizontal quilted bands, a "
    "white knitted winter hat (beanie) with a big pompom, a long thick striped white-and-black "
    "scarf wrapped around the neck with both ends hanging down, and big white mittens on both "
    "hands. Freezing cold.",
    "regen": "a shiny dark grey raincoat with the hood UP over the head, white highlights, big "
    "round white buttons, and tall black rubber rain boots reaching the knees. A few big raindrops "
    "fall around the character.",
    "sneeuw": "a puffy one-piece dark grey snowsuit, a white knitted winter hat (beanie) with a "
    "big pompom, big white mittens, and chunky snow boots with a fluffy white rim. A few big "
    "snowflakes fall around the character.",
}

ICON_STYLE = (
    STYLE + " A single bold icon, centred, filling most of the square with a little padding, "
    "drawn as one simple clear silhouette that a 4-year-old recognises instantly."
)

WEATHER = {
    "zon": "a big round sun with thick triangular rays all around, white sun with black outline",
    "half_bewolkt": "a round white sun with thick rays peeking out from behind a big fluffy white "
    "cloud; no face on the sun or the cloud",
    "bewolkt": "two big overlapping fluffy clouds, the back one light grey, the front one white",
    "beetje_regen": "one fluffy white cloud with three small raindrops falling below it",
    "veel_regen": "one big dark grey cloud with many big black raindrops pouring down below it",
    "onweer": "one big dark grey cloud with a large white zigzag lightning bolt and two raindrops "
    "below it",
    "sneeuw": "one fluffy white cloud with three big WHITE six-armed snowflakes with thick black "
    "outlines below it, clearly different from raindrops",
    "mist": "a classic fog weather symbol: a fluffy white cloud with three long, thick, straight "
    "horizontal bars across and below its lower half",
}

CLOTHES = {
    "t_shirt": "a short-sleeved white t-shirt with a dark grey star on the chest, flat front view",
    "korte_broek": "a pair of short trousers (shorts) in dark grey, flat front view",
    "trui": "a thick knitted long-sleeved sweater (jumper) in dark grey with a white zigzag band, "
    "flat front view",
    "dunne_jas": "a thin light zip-up spring jacket in white with a dark grey zip and collar, "
    "flat front view",
    "jas": "a sturdy dark grey autumn jacket with big round white buttons and a hood, flat front "
    "view",
    "winterjas": "a thick puffy padded knee-length winter coat in dark grey with horizontal "
    "quilted bands and a fur-trimmed hood, flat front view",
    "regenjas": "a shiny dark grey raincoat with white highlights, a pointed hood and big round buttons, flat front "
    "view",
    "muts": "a white knitted winter hat (beanie) with dark grey stripes and a big round pompom",
    "sjaal": "a long thick knitted scarf with black and white stripes and fringes, loosely "
    "folded",
    "wanten": "a pair of big puffy white mittens (thumb only, no fingers) with dark grey cuffs",
    "schoenen": "a pair of children's sneakers with laces, side view",
    "regenlaarzen": "a pair of tall shiny black rubber rain boots, side view",
    "snowboots": "a pair of chunky dark grey snow boots with a fluffy white fur rim, side view",
    "sandalen": "a pair of open children's sandals with straps, side view",
}

UI = {
    "weer": "a weather symbol: a sun peeking from behind a white cloud with two raindrops",
    "tekenen": "a big pencil drawing a wavy line and a little house on a sheet of paper",
    "microfoon": "a big friendly old-fashioned microphone on a short stand",
    "potlood": "a big pencil, tilted, drawing a curly scribble line",
    "niet_verstaan": "a big cartoon ear next to a big bold question mark",
    "mag_niet": "a cute friendly pencil character with a big kind smile and big eyes, gently "
    "wagging one raised finger side to side in a soft 'no, not that one' gesture, with two small "
    "motion lines beside the finger; warm and reassuring, not angry, not scary, no cross, no "
    "stop sign",
    "geen_verbinding": "a simple house with a big wifi signal symbol (three thick arcs and a "
    "dot) above its roof; the wifi symbol is crossed out by one very thick black X; all shapes "
    "large and bold",
    "agenda": "a big wall calendar page with two rings on top, a grid of squares and one square "
    "marked with a big star",
}

# Agenda event icons (the homelab's /api/agenda "icon" ids), in two sizes: the day's events and the week strip.
AGENDA = {
    "gym": "a happy child doing a big star jump, arms and legs spread wide, in gym clothes; one simple bold figure",
    "zwemmen": "a child's head and arms swimming in big wavy water, with swimming goggles",
    "verjaardag": "a birthday cake with three lit candles",
    "kerst": "a Christmas tree with a big star on top and round baubles",
    "pasen": "a big decorated Easter egg with zigzag and dot bands",
    "koningsdag": "a big royal crown with round jewels",
    "oud_en_nieuw": "a burst of fireworks: one big star-shaped explosion with sparkling rays",
    "sinterklaas": "a tall bishop's mitre with a big cross on the front",
    "vakantie": "a suitcase next to a beach umbrella",
    "feest": "three big party balloons tied together with curly strings",
    "hart": "a big heart",
    "voetbal": "a classic football (soccer ball) with black pentagons",
    "muziek": "two eighth notes joined by a beam",
    "dokter": "a doctor's stethoscope",
    "school": "a child's school backpack with two straps and a front pocket",
    "logeren": "a pillow and a teddy bear in a small bed",
    "uitje": "a small car with a round wheel at each end, side view",
    "ster": "a big five-pointed star",
}


# --- Items -------------------------------------------------------------------


@dataclass(frozen=True)
class Item:
    key: str  # e.g. "mascot/beer/regen", also the raw-cache name
    out: Path | None  # asset path, None for intermediate items
    size: tuple[int, int]  # final canvas (w, h)
    gen_size: str  # API size
    prompt: str
    ref: str | None = None  # key of the item whose raw image is the reference
    bottom: bool = False  # bottom-align instead of centre
    raw_key: str | None = None  # another item's raw image, processed to this size instead of generated


    @property
    def raw(self) -> Path:
        # Base images are the references every outfit is drawn from: kept in the repo, since a
        # regenerated base would no longer match the outfits made from the old one.
        if self.key.startswith("base/"):
            return BASES / f"{self.key.removeprefix('base/')}.png"
        return CACHE / "raw" / f"{self.raw_key or self.key}.png"


def items() -> dict[str, Item]:
    out: dict[str, Item] = {}

    def add(item: Item) -> None:
        out[item.key] = item

    for m, look in MASCOTS.items():
        add(
            Item(
                f"base/{m}",
                None,
                (320, 400),
                "1024x1280",
                f"{MASCOT_STYLE}\n\nCharacter: {look}. No clothes, nothing in the hands.",
                bottom=True,
            )
        )
        for o, clothes in OUTFITS.items():
            add(
                Item(
                    f"mascot/{m}/{o}",
                    ASSETS / "pokemon" / m / f"{o}.png",
                    (320, 400),
                    "1024x1280",
                    f"The reference image shows {look}. Draw exactly this character again: the "
                    "same face, head shape, ears, proportions, fur colours and line weight, in "
                    f"the same front-facing standing pose, now wearing {clothes}\n\n"
                    f"{CLOTHES_RULE} The character's fur is {FUR[m]}: every garment must stand "
                    "out clearly from it, so never give a garment the same grey as the fur; if a "
                    "colour above equals the fur colour, use the other grey for that garment."
                    f"\n\n{MASCOT_STYLE}",
                    ref=f"base/{m}",
                    bottom=True,
                )
            )
    for group, table, size in (
        ("weather", WEATHER, (120, 120)),
        ("clothes", CLOTHES, (96, 96)),
        ("ui", UI, (200, 200)),
    ):
        for name, what in table.items():
            add(
                Item(
                    f"{group}/{name}",
                    ASSETS / group / f"{name}.png",
                    size,
                    "1024x1024",
                    f"{ICON_STYLE}\n\nIcon: {what}.",
                )
            )
    for name, what in AGENDA.items():
        add(Item(f"agenda/{name}", ASSETS / "agenda" / f"{name}.png", (96, 96), "1024x1024", f"{ICON_STYLE}\n\nIcon: {what}."))
    for name in AGENDA:  # the week strip: the same picture, smaller
        add(Item(f"agenda_klein/{name}", ASSETS / "agenda_klein" / f"{name}.png", (48, 48), "", "", raw_key=f"agenda/{name}"))
    return out


def select(all_items: dict[str, Item], only: list[str] | None) -> list[Item]:
    if not only:
        return list(all_items.values())
    chosen = [i for i in all_items.values() if any(i.key == o or i.key.startswith(o.rstrip("/") + "/") for o in only)]
    if not chosen:
        sys.exit(f"no item matches {only}; keys look like mascot/beer/regen, weather/zon, base/dino")
    return chosen


# --- Generation --------------------------------------------------------------


def call_api(item: Item, all_items: dict[str, Item], client: httpx2.Client) -> bytes:
    body: dict = {
        "model": MODEL,
        "prompt": item.prompt,
        "size": item.gen_size,
        "quality": QUALITY,
        "background": "transparent",
        "output_format": "png",
        "n": 1,
    }
    if item.ref:
        ref = all_items[item.ref].raw
        if not ref.exists():
            sys.exit(f"{item.key} needs {item.ref}: generate it first")
        body["images"] = [{"image_url": "data:image/png;base64," + base64.b64encode(ref.read_bytes()).decode()}]
        endpoint = f"{API}/edits"
    else:
        endpoint = f"{API}/generations"
    started = time.monotonic()
    r = client.post(endpoint, json=body)
    log = {
        "at": datetime.now(UTC).isoformat(timespec="seconds"),
        "key": item.key,
        "model": MODEL,
        "quality": QUALITY,
        "status": r.status_code,
        "seconds": round(time.monotonic() - started, 1),
    }
    if r.status_code != 200:
        log["error"] = r.text[:500]
    with (CACHE / "log.jsonl").open("a") as f:
        f.write(json.dumps(log) + "\n")
    if r.status_code != 200:
        raise RuntimeError(f"{item.key}: HTTP {r.status_code}: {r.text[:500]}")
    return base64.b64decode(r.json()["data"][0]["b64_json"])


def generate(chosen: list[Item], all_items: dict[str, Item], only: list[str] | None, force: bool) -> None:
    """Generate the selected assets that don't exist yet (all of them with --force).

    A base image is made only when it is selected explicitly or an outfit to be made
    needs it and it is not cached; a new base won't match the outfits made earlier."""
    todo = [i for i in chosen if i.out and not i.raw_key and (force or not i.out.exists())]
    explicit = [i for i in chosen if not i.out and only and i.key in only]
    needed = {all_items[i.ref] for i in todo if i.ref and not all_items[i.ref].raw.exists()}
    bases = [b for b in all_items.values() if b in needed or (b in explicit and (force or not b.raw.exists()))]
    todo = bases + todo
    key = os.environ.get("OPENAI_API_KEY")
    if todo and not key:
        sys.exit("OPENAI_API_KEY is not set")
    CACHE.mkdir(parents=True, exist_ok=True)
    made = []
    with httpx2.Client(headers={"Authorization": f"Bearer {key}"}, timeout=600) as client:
        for item in todo:
            print(f"generate {item.key}", flush=True)
            try:
                png = call_api(item, all_items, client)
            except RuntimeError as e:
                print(f"  FAILED {e}", file=sys.stderr)
                continue
            item.raw.parent.mkdir(parents=True, exist_ok=True)
            item.raw.write_bytes(png)
            made.append(item)
    made += [i for i in chosen if i.raw_key and i.raw.exists() and (force or not i.out.exists() or all_items[i.raw_key] in made)]
    process(made)


# --- Post-processing ---------------------------------------------------------


def remove_background(im: Image.Image) -> Image.Image:
    """Keep the model's alpha; if it returned an opaque image, flood-fill the white
    background from the borders (interior whites stay opaque)."""
    im = im.convert("RGBA")
    alpha = np.asarray(im)[:, :, 3]
    if (alpha < 128).mean() > 0.05:
        return im
    grey = im.convert("L").point(lambda v: 255 if v > 235 else 0)
    w, h = grey.size
    for xy in ((0, 0), (w - 1, 0), (0, h - 1), (w - 1, h - 1)):
        if grey.getpixel(xy) == 255:
            ImageDraw.floodfill(grey, xy, 128)
    a = np.where(np.asarray(grey) == 128, 0, 255).astype(np.uint8)
    im.putalpha(Image.fromarray(a))
    return im


def snap(v: np.ndarray) -> np.ndarray:
    """Nearest panel level, nudged a little towards dark so outlines stay bold."""
    return np.select([v < 48, v < 125, v < 210], [0, 85, 170], 255).astype(np.uint8)


def postprocess(raw: Image.Image, size: tuple[int, int], bottom: bool) -> Image.Image:
    im = remove_background(raw).convert("LA")
    a = np.asarray(im)[:, :, 1]
    ys, xs = np.nonzero(a >= 128)
    im = im.crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))
    margin = 4
    w, h = size
    scale = min((w - 2 * margin) / im.width, (h - 2 * margin) / im.height)
    nw, nh = max(1, round(im.width * scale)), max(1, round(im.height * scale))
    # Thicken the black outlines so they stay at least ~3 px wide on small canvases.
    grow = int(1.2 / scale) | 1
    if grow > 3:
        arr = np.asarray(im).copy()
        ink = Image.fromarray(((arr[:, :, 0] < 60) & (arr[:, :, 1] >= 128)).astype(np.uint8) * 255)
        ink = np.asarray(ink.filter(ImageFilter.MaxFilter(grow))) > 0
        arr[ink] = (0, 255)
        im = Image.fromarray(arr, "LA")
    im = im.convert("La").resize((nw, nh), Image.Resampling.LANCZOS).convert("LA")
    canvas = Image.new("LA", size, (255, 0))
    x = (w - nw) // 2
    y = h - margin - nh if bottom else (h - nh) // 2
    canvas.paste(im, (x, y))
    arr = np.asarray(canvas).copy()
    opaque = arr[:, :, 1] >= 128
    arr[:, :, 0] = np.where(opaque, snap(arr[:, :, 0]), 255)
    arr[:, :, 1] = np.where(opaque, 255, 0)
    return Image.fromarray(arr, "LA")


def official() -> None:
    """Download each Pokémon's official artwork and convert it to assets/pokemon/<name>/default.png."""
    for name, number in POKEMON.items():
        raw = CACHE / "raw" / "official" / f"{name}.png"
        if not raw.exists():
            r = httpx2.get(OFFICIAL_ART.format(number), timeout=60, follow_redirects=True)
            r.raise_for_status()
            Image.open(BytesIO(r.content)).verify()  # it must be an image, nothing else
            raw.parent.mkdir(parents=True, exist_ok=True)
            raw.write_bytes(r.content)
        out = ASSETS / "pokemon" / name / "default.png"
        out.parent.mkdir(parents=True, exist_ok=True)
        dithered(Image.open(raw), (320, 400)).save(out, optimize=True)
        print(f"wrote {out}")


def dithered(raw: Image.Image, size: tuple[int, int]) -> Image.Image:
    """Fit a shaded colour picture into size (bottom-aligned) and Floyd-Steinberg dither it to the
    panel levels: smoother than snapping, which leaves blotches on soft shading."""
    im = raw.convert("RGBA")
    im = im.crop(im.getchannel("A").point(lambda a: 255 if a >= 128 else 0).getbbox())
    w, h = size
    scale = min((w - 8) / im.width, (h - 8) / im.height)
    im = im.resize((round(im.width * scale), round(im.height * scale)), Image.Resampling.LANCZOS)
    alpha = im.getchannel("A").point(lambda a: 255 if a >= 128 else 0)
    grey = Image.new("L", im.size, 255)
    grey.paste(im.convert("L"), mask=alpha)
    grey = grey.point(lambda v: max(0, min(255, int((v - 128) * 1.25 + 128))))  # a bit more contrast
    pal = Image.new("P", (1, 1))
    pal.putpalette([c for lv in (0, 85, 170, 255) for c in (lv, lv, lv)] + [0] * 756)
    grey = grey.convert("RGB").quantize(palette=pal, dither=Image.Dither.FLOYDSTEINBERG).convert("L")
    canvas = Image.new("LA", size, (255, 0))
    canvas.paste(Image.merge("LA", (grey, alpha)), ((w - im.width) // 2, h - 4 - im.height))
    return canvas


def process(chosen: list[Item]) -> None:
    for item in chosen:
        if not item.out:
            continue
        if not item.raw.exists():
            print(f"skip {item.key}: no raw image")
            continue
        item.out.parent.mkdir(parents=True, exist_ok=True)
        postprocess(Image.open(item.raw), item.size, item.bottom).save(item.out, optimize=True)
        print(f"wrote {item.out.relative_to(REPO)}")


def check(all_items: dict[str, Item]) -> None:
    bad = []
    for item in all_items.values():
        if not item.out:
            continue
        if not item.out.exists():
            bad.append(f"missing {item.out.relative_to(REPO)}")
            continue
        im = Image.open(item.out)
        if im.mode != "LA" or im.size != item.size:
            bad.append(f"{item.out.relative_to(REPO)}: {im.mode} {im.size}")
            continue
        arr = np.asarray(im)
        if not set(np.unique(arr[:, :, 0])) <= set(LEVELS) or not set(np.unique(arr[:, :, 1])) <= {0, 255}:
            bad.append(f"{item.out.relative_to(REPO)}: levels outside 0/85/170/255 or soft alpha")
    print("\n".join(bad) or "all assets present, LA, exact size, 4 levels, hard alpha")
    if bad:
        sys.exit(1)


# --- Panel simulation --------------------------------------------------------

BAYER = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]])


def four_level(im: Image.Image) -> Image.Image:
    """Floyd-Steinberg to the 4 panel levels (what a full refresh shows)."""
    pal = Image.new("P", (1, 1))
    pal.putpalette([v for lv in LEVELS for v in (lv, lv, lv)] + [0] * 3 * 252)
    return im.convert("RGB").quantize(palette=pal, dither=Image.Dither.FLOYDSTEINBERG).convert("L")


def bw(im: Image.Image) -> Image.Image:
    """4-level frame -> 1 bit with the 4x4 Bayer rule from docs/weer-layout.md."""
    v = np.asarray(four_level(im)).astype(np.int32)
    h, w = v.shape
    t = BAYER[np.arange(h)[:, None] % 4, np.arange(w)[None, :] % 4]
    return Image.fromarray(np.where(v * 16 > t * 255 + 127, 255, 0).astype(np.uint8))


def on(bg: int, im: Image.Image) -> Image.Image:
    base = Image.new("L", im.size, bg)
    base.paste(im.convert("L"), mask=im.getchannel("A"))
    return base


def preview(chosen: list[Item]) -> None:
    for item in chosen:
        if not (item.out and item.out.exists()):
            continue
        im = Image.open(item.out)
        tiles = [on(128, im), four_level(on(255, im)), bw(on(255, im))]
        z = 2 if im.width < 200 else 1
        w, h = im.width * z, im.height * z
        sheet = Image.new("L", (3 * w + 40, h + 20), 255)
        for n, t in enumerate(tiles):
            sheet.paste(t.resize((w, h), Image.Resampling.NEAREST), (10 + n * (w + 10), 10))
        path = CACHE / "previews" / f"{item.key.replace('/', '_')}.png"
        path.parent.mkdir(parents=True, exist_ok=True)
        sheet.save(path)
        print(path)


# --- Mockups -----------------------------------------------------------------


def font_path() -> Path:
    path = CACHE / "Nunito.ttf"
    if not path.exists():
        data = httpx2.get(FONT_URL, follow_redirects=True, timeout=60).content
        if hashlib.sha256(data).hexdigest() != FONT_SHA256:
            sys.exit("Nunito font checksum mismatch")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    return path


def font(size: int, weight: int) -> ImageFont.FreeTypeFont:
    f = ImageFont.truetype(font_path(), size)
    f.set_variation_by_axes([weight])
    return f


def asset(*parts: str) -> Image.Image:
    return Image.open(ASSETS.joinpath(*parts))


def paste(frame: Image.Image, im: Image.Image, xy: tuple[int, int]) -> None:
    frame.paste(im.convert("L"), xy, mask=im.getchannel("A"))


def text_centred(d: ImageDraw.ImageDraw, cx: int, baseline: int, s: str, f: ImageFont.FreeTypeFont) -> None:
    d.text((cx, baseline), s, font=f, fill=0, anchor="ms")


LABELS = {
    "t_shirt": "t-shirt",
    "korte_broek": "korte broek",
    "trui": "trui",
    "dunne_jas": "dunne jas",
    "jas": "jas",
    "winterjas": "winterjas",
    "regenjas": "regenjas",
    "muts": "muts",
    "sjaal": "sjaal",
    "wanten": "wanten",
    "schoenen": "schoenen",
    "regenlaarzen": "laarzen",
    "snowboots": "laarzen",
    "sandalen": "sandalen",
}

OUTFIT_CLOTHES = {
    "zomer": ["t_shirt", "korte_broek", "sandalen"],
    "trui": ["trui", "schoenen"],
    "dunne_jas": ["dunne_jas", "schoenen"],
    "jas": ["jas", "schoenen"],
    "winterjas": ["winterjas", "muts"],
    "ijskoud": ["winterjas", "muts", "sjaal", "wanten"],
    "regen": ["regenjas", "regenlaarzen"],
    "sneeuw": ["winterjas", "muts", "wanten", "snowboots"],
}


def draw(frame: Image.Image) -> ImageDraw.ImageDraw:
    """Text is rasterised 1 bit per pixel (coverage >= 50 %), as on the device."""
    d = ImageDraw.Draw(frame)
    d.fontmode = "1"
    return d


def weer_screen(
    mascot: str,
    outfit: str,
    clock: str | None,
    date: str,
    temp: int,
    now: str,
    later: str,
    clothes: list[str] | None = None,
) -> Image.Image:
    frame = Image.new("L", (800, 480), 255)
    d = draw(frame)
    paste(frame, asset("pokemon", mascot, f"{outfit}.png"), (8, 72))
    if clock:
        d.text((336, 118), clock, font=font(128, 900), fill=0, anchor="ls")
        d.text((336, 166), date, font=font(36, 800), fill=0, anchor="ls")
    else:
        d.text((336, 90), date, font=font(64, 900), fill=0, anchor="ls")
    d.text((336, 290), f"{temp}°", font=font(96, 900), fill=0, anchor="ls")
    for x, icon, label in ((548, now, "nu"), (672, later, "straks")):
        paste(frame, asset("weather", f"{icon}.png"), (x, 180))
        text_centred(d, x + 60, 326, label, font(26, 800))
    clothes = clothes or OUTFIT_CLOTHES[outfit]
    slot = 456 / len(clothes)
    for n, c in enumerate(clothes):
        cx = round(336 + slot * (n + 0.5))
        paste(frame, asset("clothes", f"{c}.png"), (cx - 48, 344))
        text_centred(d, cx, 464, LABELS[c], font(22, 800))
    return frame


def menu_screen(selected: int) -> Image.Image:
    frame = Image.new("L", (800, 480), 255)
    d = draw(frame)
    for n, (x, icon, label) in enumerate(((16, "weer", "Weer"), (277, "agenda", "Agenda"), (538, "tekenen", "Tekenen"))):
        d.rounded_rectangle((x, 40, x + 245, 439), radius=32, outline=0, width=14 if n == selected else 6)
        paste(frame, asset("ui", f"{icon}.png"), (x + 23, 100))
        text_centred(d, x + 123, 380, label, font(48, 900))
    return frame


def wrap(s: str, f: ImageFont.FreeTypeFont, width: int) -> list[str]:
    """One line if it fits, else the most balanced split into two lines."""
    if f.getlength(s) <= width:
        return [s]
    words = s.split()
    splits = [(" ".join(words[:i]), " ".join(words[i:])) for i in range(1, len(words))]
    return list(min(splits, key=lambda ab: max(f.getlength(ab[0]), f.getlength(ab[1]))))


def message_screen(icon: str, message: str) -> Image.Image:
    frame = Image.new("L", (800, 480), 255)
    d = draw(frame)
    paste(frame, asset("ui", f"{icon}.png"), (300, 50))
    f = font(40, 800)
    for n, line in enumerate(wrap(message, f, 740)[:2]):
        text_centred(d, 400, 320 + 52 * n, line, f)
    return frame


def mockups() -> None:
    MOCKUPS.mkdir(parents=True, exist_ok=True)
    screens = {
        "menu": menu_screen(0),
        "weer-zomer": weer_screen("beer", "zomer", "07:42", "ma 28 dec", 24, "zon", "half_bewolkt"),
        "weer-dunne-jas": weer_screen("konijn", "dunne_jas", "08:05", "di 29 dec", 14, "zon", "bewolkt"),
        "weer-regen": weer_screen("dino", "regen", "07:51", "wo 30 dec", 9, "veel_regen", "beetje_regen"),
        # Rain below 4 degrees feels-like: the cold outfit, rain boots instead of shoes.
        "weer-koud-regen": weer_screen(
            "konijn", "winterjas", "08:12", "wo 30 dec", 2, "beetje_regen", "veel_regen",
            clothes=["winterjas", "muts", "regenlaarzen"],
        ),
        "weer-sneeuw": weer_screen("beer", "sneeuw", "07:38", "do 31 dec", -3, "sneeuw", "bewolkt"),
        "weer-ijskoud-geen-klok": weer_screen("konijn", "ijskoud", None, "vr 1 jan", -12, "mist", "zon"),
        "tekenen-leeg": message_screen("microfoon", "Houd de knop ingedrukt en vertel wat ik moet tekenen"),
        "tekenen-luisteren": message_screen("microfoon", "Ik luister…"),
        "tekenen-bezig": message_screen("potlood", "Ik ben aan het tekenen…"),
        "tekenen-niet-verstaan": message_screen("niet_verstaan", "Ik verstond je niet, probeer het nog eens"),
        "tekenen-mag-niet": message_screen("mag_niet", "Dat mag ik niet tekenen, probeer iets anders"),
        "tekenen-geen-verbinding": message_screen("geen_verbinding", "Tekenen werkt alleen thuis"),
    }
    # The Agenda's screens come from the firmware itself (make preview), not from a second copy of its layout.
    preview = REPO / "build" / "preview"
    for name in ("agenda-vol", "agenda-volgende-week"):
        if (preview / f"{name}.bmp").exists():
            screens[name] = Image.open(preview / f"{name}.bmp").convert("L")
        else:
            print(f"skip {name}: run make preview first")
    for name, frame in screens.items():
        four_level(frame).save(MOCKUPS / f"{name}-4grey.png", optimize=True)
        bw(frame).convert("1").save(MOCKUPS / f"{name}-bw.png", optimize=True)
        print(f"wrote docs/mockups/{name}-{{4grey,bw}}.png")
    contact_sheet()


def contact_sheet() -> None:
    mascots, outfits = list(MASCOTS), list(OUTFITS)
    f = font(28, 800)
    sheet = Image.new("L", (len(outfits) * 330 + 10, len(mascots) * 410 + 50), 255)
    d = ImageDraw.Draw(sheet)
    for c, o in enumerate(outfits):
        text_centred(d, 10 + c * 330 + 160, 36, o, f)
        for r, m in enumerate(mascots):
            path = ASSETS / "pokemon" / m / f"{o}.png"
            if path.exists():
                paste(sheet, Image.open(path), (10 + c * 330, 50 + r * 410))
    four_level(sheet).save(MOCKUPS / "mascots-contact-sheet.png", optimize=True)
    print("wrote docs/mockups/mascots-contact-sheet.png")


# --- CLI ---------------------------------------------------------------------


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("command", choices=["generate", "process", "official", "preview", "check", "mockups", "list"])
    p.add_argument("--only", action="append", help="item key or prefix, e.g. mascot/beer/regen or weather (repeatable)")
    p.add_argument("--force", action="store_true", help="generate again even if the asset exists")
    args = p.parse_args()
    all_items = items()
    chosen = select(all_items, args.only)
    match args.command:
        case "generate":
            generate(chosen, all_items, args.only, args.force)
        case "process":
            process(chosen)
        case "official":
            official()
        case "preview":
            preview(chosen)
        case "check":
            check(all_items)
        case "mockups":
            mockups()
        case "list":
            print("\n".join(f"{i.key}{'' if i.raw.exists() else '  (not generated)'}" for i in chosen))


if __name__ == "__main__":
    main()
