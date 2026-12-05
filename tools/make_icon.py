"""Generates res/app.ico: a green battery with a white heart ("battery HP").

Each size is drawn separately from the same vector shapes (8x supersampled,
then downscaled) so small sizes stay sharp. Requires Pillow:

    python -m pip install pillow
    python tools/make_icon.py
"""

import math
from pathlib import Path

from PIL import Image, ImageDraw

SIZES = [16, 20, 24, 32, 40, 48, 64, 96, 128, 256]
SS = 8  # supersampling factor

BODY = (31, 138, 76, 255)      # battery fill
BORDER = (18, 92, 50, 255)     # darker edge so it reads on light backgrounds
HEART = (255, 255, 255, 255)


def heart_points(cx, cy, scale, steps=120):
    """Classic parametric heart, centred on (cx, cy)."""
    pts = []
    for i in range(steps):
        t = 2 * math.pi * i / steps
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((cx + x * scale, cy - (y + 2.5) * scale))
    return pts


def render(size):
    s = size * SS
    u = s / 32.0  # design grid: 32 x 32 units
    img = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    border = max(1.0, 1.5 * u) if size >= 24 else 1.0 * u
    # Body and terminal nub (battery lying on its side, terminal on the right).
    body = (1 * u, 7 * u, 28 * u, 25 * u)
    nub = (27 * u, 12.5 * u, 31 * u, 19.5 * u)
    d.rounded_rectangle(nub, radius=1.5 * u, fill=BORDER)
    d.rounded_rectangle(body, radius=4 * u, fill=BORDER)
    inset = border
    d.rounded_rectangle(
        (body[0] + inset, body[1] + inset, body[2] - inset, body[3] - inset),
        radius=max(1, 4 * u - inset),
        fill=BODY,
    )

    # Heart centred in the body.
    cx = (body[0] + body[2]) / 2
    cy = (body[1] + body[3]) / 2
    d.polygon(heart_points(cx, cy, 0.42 * u), fill=HEART)

    return img.resize((size, size), Image.LANCZOS)


def main():
    root = Path(__file__).resolve().parent.parent
    images = [render(n) for n in SIZES]
    out = root / "res" / "app.ico"
    largest = images[-1]
    largest.save(out, format="ICO", sizes=[(n, n) for n in SIZES], append_images=images[:-1])
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
