"""Renders the A / B / X / Y face-button images in ui/assets.

Each one is a black glass dome with its letter in colour, a bright specular
highlight at the top left and a soft rim light below, as on the pad itself.
Drawn at 4x and scaled down so the edges stay smooth.

    python tools/make_pad_buttons.py
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

OUT = 256                      # saved size, px
SS = 4                         # supersampling
S = OUT * SS                   # working size
ASSETS = Path(__file__).resolve().parent.parent / "ui" / "assets"

LETTERS = {
    "a": ("A", (52, 184, 60)),
    "b": ("B", (230, 40, 44)),
    "x": ("X", (24, 150, 228)),
    "y": ("Y", (246, 214, 16)),
}

FONT_CANDIDATES = [
    "C:/Windows/Fonts/seguibl.ttf",    # Segoe UI Black, upright
    "C:/Windows/Fonts/ariblk.ttf",
]


def font(px):
    for path in FONT_CANDIDATES:
        if Path(path).exists():
            return ImageFont.truetype(path, px)
    return ImageFont.load_default()


# Coordinates in units of the disc radius, centred on the disc.
yy, xx = np.mgrid[0:S, 0:S].astype(np.float32)
C = (S - 1) / 2
R = S * 0.47                    # disc radius, a little margin for the shadow
nx, ny = (xx - C) / R, (yy - C) / R
rr = np.sqrt(nx * nx + ny * ny)


def to_layer(rgb, alpha):
    """rgb: (3,) or (S,S,3) in 0..255, alpha: (S,S) in 0..1 -> RGBA image."""
    rgb = np.broadcast_to(np.asarray(rgb, np.float32), (S, S, 3))
    a = np.clip(alpha, 0, 1)[..., None] * 255
    return Image.fromarray(np.concatenate([rgb, a], -1).clip(0, 255).astype(np.uint8), "RGBA")


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def disc_mask(radius):
    # Antialiasing comes from the supersampling; a one-pixel ramp is plenty.
    return 1 - smoothstep(radius - 1.5 / R, radius + 1.5 / R, rr)


def render(letter, colour):
    img = Image.new("RGBA", (S, S), (0, 0, 0, 0))

    # Soft drop shadow under the button.
    sh = np.clip(1 - smoothstep(0.86, 1.04, np.sqrt(nx ** 2 + (ny - 0.05) ** 2)), 0, 1) * 0.55
    img.alpha_composite(to_layer((0, 0, 0), sh).filter(ImageFilter.GaussianBlur(S * 0.012)))

    # Rim: a thin bezel, lit from above.
    rim_shade = 52 - 34 * np.clip(ny, -1, 1)
    img.alpha_composite(to_layer(np.stack([rim_shade] * 3, -1), disc_mask(1.0)))

    # The dome: near-black, a touch lighter low down where light gathers in
    # the glass, darkest at the edge.
    dome_r = 0.95
    inside = disc_mask(dome_r)
    base = 8 + 18 * np.clip(1 - rr / dome_r, 0, 1) ** 0.6
    glow = 34 * np.exp(-((nx / 0.55) ** 2 + ((ny - 0.62) / 0.28) ** 2))
    dome = np.stack([base + glow, base + glow * 1.03, base + glow * 1.1], -1)
    img.alpha_composite(to_layer(dome, inside))

    # Letter: coloured, lighter at the top, with a dark keyline and shadow.
    f = font(int(S * 0.84))
    lm = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(lm)
    bbox = d.textbbox((0, 0), letter, font=f)
    w, h = bbox[2] - bbox[0], bbox[3] - bbox[1]
    d.text(((S - w) / 2 - bbox[0], (S - h) / 2 - bbox[1] + S * 0.01), letter, font=f, fill=255)

    shadow = ImageChops.offset(lm, int(S * 0.012), int(S * 0.02)).filter(ImageFilter.GaussianBlur(S * 0.012))
    img.alpha_composite(to_layer((0, 0, 0), np.asarray(shadow, np.float32) / 255 * 0.85 * inside))

    keyline = lm.filter(ImageFilter.MaxFilter(int(S * 0.012) | 1))
    dark = tuple(int(c * 0.35) for c in colour)
    img.alpha_composite(to_layer(dark, np.asarray(keyline, np.float32) / 255))

    col = np.asarray(colour, np.float32)
    lift = np.clip(0.5 - ny * 0.5, 0, 1)[..., None]              # 1 at top, 0 at bottom
    letter_rgb = col * (0.78 + 0.32 * lift) + 255 * 0.12 * lift ** 2
    img.alpha_composite(to_layer(letter_rgb, np.asarray(lm, np.float32) / 255))

    # Glass over everything, letter included. The light comes from the top
    # left; `toward` is 1 facing it and falls to 0 round the far side.
    lx, ly = -0.62, -0.78
    rn = np.maximum(rr, 1e-6)
    toward = np.clip((nx * lx + ny * ly) / rn, 0, 1)

    # A broad, faint wash over the lit half of the dome...
    wash = np.exp(-(((nx + 0.38) / 0.75) ** 2 + ((ny + 0.45) / 0.68) ** 2)) * 0.13
    img.alpha_composite(to_layer((255, 255, 255), wash * inside))

    # ...the reflection proper: a wide crescent, the dome minus a circle
    # pushed down and right, brightest against the rim and fading inwards,
    # with a soft but visible inner edge, like a window caught in the glass...
    cut = np.sqrt((nx - 0.24) ** 2 + (ny - 0.26) ** 2)
    band = smoothstep(0.76, 0.85, cut)                       # inside the crescent
    depth = np.clip((cut - 0.76) / 0.42, 0, 1)                # 0 inner edge .. 1 rim
    crescent = band * (0.22 + 0.40 * depth ** 1.4) * toward ** 0.55
    refl = to_layer((235, 240, 248), crescent * inside).filter(ImageFilter.GaussianBlur(S * 0.004))
    img.alpha_composite(refl)

    # ...a soft white streak along the rim where it faces the light...
    streak_edge = smoothstep(dome_r - 0.30, dome_r - 0.05, rr) * (1 - smoothstep(dome_r - 0.04, dome_r, rr))
    streak = streak_edge * toward ** 6 * 0.75
    img.alpha_composite(to_layer((255, 255, 255), streak * inside).filter(ImageFilter.GaussianBlur(S * 0.008)))

    # ...and a small hot spot at its heart.
    spot = np.exp(-(((nx + 0.47) / 0.11) ** 2 + ((ny + 0.56) / 0.07) ** 2)) * 0.5
    img.alpha_composite(to_layer((255, 255, 255), spot * inside).filter(ImageFilter.GaussianBlur(S * 0.01)))

    # ...and a thin rim light round the bottom right edge.
    edge = smoothstep(dome_r - 0.09, dome_r - 0.01, rr) * inside
    facing = np.clip((nx * 0.45 + ny * 0.89), 0, 1) ** 2
    img.alpha_composite(to_layer((200, 215, 235), edge * facing * 0.45))

    return img.resize((OUT, OUT), Image.LANCZOS)


if __name__ == "__main__":
    for key, (letter, colour) in LETTERS.items():
        path = ASSETS / f"pad_{key}.png"
        render(letter, colour).save(path, optimize=True)
        print("wrote", path)
