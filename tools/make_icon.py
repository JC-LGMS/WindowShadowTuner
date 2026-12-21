# SPDX-FileCopyrightText: 2026 Jean-Cyril Poiraud <jclgms@gmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""Génère assets/appicon.png et src/WindowShadowTuner.ico (Pillow uniquement)."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SIZES = [16, 20, 24, 32, 40, 48, 64, 128, 256]


def gradient(size):
    grad = Image.new("RGB", (size, size))
    px = grad.load()
    for y in range(size):
        for x in range(size):
            t = (x + y) / (2 * size - 2)
            px[x, y] = (
                round(30 + (37 - 30) * t),
                round(58 + (99 - 58) * t),
                round(138 + (235 - 138) * t),
            )
    return grad


def render(size, preview=False):
    """Dessine l'icône à 'size' px (coordonnées normalisées sur 1024)."""
    work = size * 4
    k = work / 1024
    grad = gradient(work)
    mask = Image.new("L", (work, work), 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (0, 0, work - 1, work - 1), radius=round(220 * k), fill=255
    )
    img = Image.new("RGBA", (work, work), (0, 0, 0, 0))
    img.paste(grad, (0, 0), mask)

    def rr(box, radius, fill, target=img):
        ImageDraw.Draw(target).rounded_rectangle(
            tuple(round(v * k) for v in box),
            radius=round(radius * k),
            fill=fill,
        )

    small = size <= 24

    # Ombre portée douce de la fenêtre (décalée vers le bas / la droite).
    shadow = Image.new("RGBA", (work, work), (0, 0, 0, 0))
    rr((250, 268, 790, 760), 70, (5, 12, 40, 190), shadow)
    shadow = shadow.filter(ImageFilter.GaussianBlur(round(42 * k)))
    img.alpha_composite(shadow)

    # Fenêtre blanche.
    win = (206, 214, 742, 700)
    rr(win, 64, (255, 255, 255, 255))
    # Barre de titre bleu clair et trois pastilles.
    bar_h = 118 if not small else 150
    rr(
        (win[0], win[1], win[2], win[1] + bar_h),
        64,
        (219, 234, 254, 255),
    )
    # Masque les coins bas de la barre de titre pour laisser le corps blanc.
    ImageDraw.Draw(img).rectangle(
        (
            round(win[0] * k),
            round((win[1] + bar_h - 40) * k),
            round(win[2] * k),
            round((win[1] + bar_h) * k),
        ),
        fill=(219, 234, 254, 255),
    )
    if not small:
        dots = [(38, 70, 102, 255), (110, 160, 205, 255), (160, 200, 235, 255)]
        d = ImageDraw.Draw(img)
        for i, color in enumerate(dots):
            cx = win[0] + 92 + i * 62
            cy = win[1] + bar_h // 2
            r = 24
            d.ellipse(
                (
                    round((cx - r) * k),
                    round((cy - r) * k),
                    round((cx + r) * k),
                    round((cy + r) * k),
                ),
                fill=color,
            )

    # Lignes de contenu (curseurs de réglage) dans la fenêtre.
    if not small:
        d = ImageDraw.Draw(img)
        rows = [
            (win[1] + 240, 0.72),
            (win[1] + 350, 0.45),
            (win[1] + 460, 0.82),
        ]
        for cy, frac in rows:
            x0, x1 = win[0] + 96, win[2] - 96
            th = 26
            d.rounded_rectangle(
                (round(x0 * k), round((cy - th / 2) * k),
                 round(x1 * k), round((cy + th / 2) * k)),
                radius=round(th / 2 * k),
                fill=(203, 213, 225, 255),
            )
            kx = x0 + (x1 - x0) * frac
            kr = 42
            d.ellipse(
                (round((kx - kr) * k), round((cy - kr) * k),
                 round((kx + kr) * k), round((cy + kr) * k)),
                fill=(37, 99, 235, 255),
            )

    if preview:
        return img
    return img.resize((size, size), Image.Resampling.LANCZOS)


big = render(1024)
(ROOT / "assets").mkdir(exist_ok=True)
big.save(ROOT / "assets" / "appicon.png")

rendered = [render(s) for s in SIZES]
rendered[-1].save(
    ROOT / "src" / "WindowShadowTuner.ico",
    format="ICO",
    sizes=[(s, s) for s in SIZES],
    append_images=rendered[:-1],
)
print("OK", ROOT / "assets" / "appicon.png", ROOT / "src" / "WindowShadowTuner.ico")
