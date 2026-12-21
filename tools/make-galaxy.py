#!/usr/bin/env python3
"""Draws SecretBlox's galaxy background (a still picture, in the style of the banner): dark purple space, a band of
purple and lavender nebula across it with darker dust, and stars, some with a four-point sparkle.

    python3 tools/make-galaxy.py    writes linux/icone/galaxy.jpg (wide: Windows, Mac and Linux use it, like the banner)
                                    and android/res/drawable-nodpi/galaxy_tall.jpg (tall, for the phone)

Always the same picture for the same size (fixed seeds)."""
import os, sys
import cv2
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def noise(h, w, rng, octaves=5, base=6):
    """smooth random field in 0..1 (several sizes of noise added up)"""
    out = np.zeros((h, w), np.float32)
    amp, total = 1.0, 0.0
    for o in range(octaves):
        n = base * 2 ** o
        small = rng.random((max(2, n * h // max(h, w)), max(2, n * w // max(h, w)))).astype(np.float32)
        out += amp * cv2.resize(small, (w, h), interpolation=cv2.INTER_CUBIC)
        total += amp
        amp *= 0.5
    out /= total
    return np.clip((out - out.min()) / (out.max() - out.min() + 1e-6), 0, 1)


def galaxy(w, h, seed, angle):
    rng = np.random.default_rng(seed)
    # work at half size for the soft parts (cheap), full size for the stars
    sw, sh = w // 2, h // 2
    yy, xx = np.mgrid[0:sh, 0:sw].astype(np.float32)
    # space: very dark purple, a little lighter towards the band
    img = np.zeros((sh, sw, 3), np.float32)
    img[:] = (22, 4, 12)   # BGR
    vert = (yy / sh)[..., None]
    img += vert * np.array((18, 2, 10), np.float32)
    # the band: a slanted stripe whose width and brightness wander
    t = np.tan(np.radians(angle))
    cx, cy = sw * 0.5, sh * 0.47
    d = ((yy - cy) - t * (xx - cx)) / np.sqrt(1 + t * t)   # distance from the band's middle line
    wander = noise(sh, sw, rng, 4, 3)
    width = sh * (0.16 + 0.12 * wander)
    d = d + (noise(sh, sw, rng, 4, 4) - 0.5) * sh * 0.18
    band = np.exp(-(d / width) ** 2)
    cloud = noise(sh, sw, rng, 6, 5)
    fine = noise(sh, sw, rng, 6, 14)
    dust = np.clip((noise(sh, sw, rng, 6, 8) - 0.45) * 2.4, 0, 1)
    glow = band * (0.45 + 0.75 * cloud) * (0.75 + 0.35 * fine)
    glow *= 1 - 0.65 * dust * band            # darker dust lanes inside the band
    mix = noise(sh, sw, rng, 4, 3)[..., None]          # where the band leans to magenta or to blue-violet
    violet = np.array((190, 40, 120), np.float32)      # BGR
    magenta = np.array((140, 35, 170), np.float32)
    lavender = np.array((235, 175, 205), np.float32)   # the pale, a little grey core (as in the banner)
    core = np.clip(band ** 3 * cloud * 1.5 - 0.15, 0, 1)
    img += glow[..., None] * (violet * mix + magenta * (1 - mix)) * 0.55 + core[..., None] * lavender * 0.32
    # a second, fainter haze above and below
    haze = noise(sh, sw, rng, 5, 4) * np.exp(-(d / (width * 2.6)) ** 2)
    img += haze[..., None] * np.array((90, 18, 60), np.float32) * 0.45
    # a few far galaxies: small soft ellipses
    for _ in range(5):
        gx, gy = rng.random() * sw, rng.random() * sh
        a, b = sw * rng.uniform(0.008, 0.016), sw * rng.uniform(0.003, 0.006)
        th = rng.uniform(0, np.pi)
        u = (xx - gx) * np.cos(th) + (yy - gy) * np.sin(th)
        v = -(xx - gx) * np.sin(th) + (yy - gy) * np.cos(th)
        img += np.exp(-(u / a) ** 2 - (v / b) ** 2)[..., None] * np.array((150, 120, 140), np.float32) * 0.3
    img = cv2.resize(img, (w, h), interpolation=cv2.INTER_CUBIC)

    # stars: many faint ones, fewer bright ones (more of them inside the band)
    stars = np.zeros((h, w), np.float32)
    n = int(w * h / 450)
    sx = rng.integers(0, w, n)
    sy = rng.integers(0, h, n)
    bright = rng.pareto(2.6, n).astype(np.float32) * 70 + 25
    stars[sy, sx] = np.minimum(bright, 255)
    stars = cv2.GaussianBlur(stars, (0, 0), 0.8) * 2.2
    big = np.zeros((h, w), np.float32)
    sparkle = np.zeros((h, w), np.float32)
    for _ in range(int(w * h / 70000)):
        x, y = int(rng.integers(0, w)), int(rng.integers(0, h))
        r = float(rng.uniform(1.2, 2.6))
        cv2.circle(big, (x, y), int(round(r)), 255, -1, cv2.LINE_AA)
        if rng.random() < 0.45:   # a four-point sparkle, like the banner's
            L = int(rng.uniform(12, 34) * max(w, h) / 2000)
            cv2.line(sparkle, (x - L, y), (x + L, y), 170, 1, cv2.LINE_AA)
            cv2.line(sparkle, (x, y - L), (x, y + L), 170, 1, cv2.LINE_AA)
    halo = cv2.GaussianBlur(big, (0, 0), 6) * 0.5
    big = cv2.GaussianBlur(big, (0, 0), 1.0)
    sparkle = cv2.GaussianBlur(sparkle, (0, 0), 0.7)
    white = stars + big + sparkle
    tint = np.array((255, 225, 235), np.float32) / 255
    img += white[..., None] * tint + halo[..., None] * np.array((255, 170, 210), np.float32) / 255 * 0.6
    return np.clip(img, 0, 255).astype(np.uint8)


def main():
    wide = galaxy(2000, 1536, 7, -12)
    tall = galaxy(1200, 2400, 11, -38)
    for rel, im in (('linux/icone/galaxy.jpg', wide), ('android/res/drawable-nodpi/galaxy_tall.jpg', tall)):
        cv2.imwrite(os.path.join(ROOT, rel), im, [cv2.IMWRITE_JPEG_QUALITY, 88])
        print(rel)


if __name__ == '__main__':
    main()
