# Synthetic game footage for the motion blur tests: a scrolling world with a still HUD, and the same with screen-space
# rain on top and the game's own motion blur (the case that used to look glitchy). Writes PPM frames + rain masks.
#   python3 scenes.py OUT_DIR
import cv2, numpy as np, os, sys
out = sys.argv[1]
W, H, N = 640, 360, 14
rng = np.random.default_rng(3)
world = np.zeros((H, 2400, 3), np.uint8)
for y in range(H):
    world[y, :] = (235 - y // 4, 200 - y // 5, 150) if y < 180 else (60, 110 + (y % 7), 70)
world[180:] = cv2.add(world[180:], np.repeat(rng.integers(0, 40, (H - 180, 2400, 1), dtype=np.uint8), 3, axis=2))
for i in range(110):
    x = int(rng.integers(0, 2300)); w = int(rng.integers(15, 90)); h = int(rng.integers(30, 150))
    cv2.rectangle(world, (x, 200 - h), (x + w, 200), tuple(int(v) for v in rng.integers(40, 230, 3)), -1)
    for k in range(int(rng.integers(0, 5))):
        wx = x + 4 + k * 12
        if wx + 6 < x + w: cv2.rectangle(world, (wx, 200 - h + 8), (wx + 6, 200 - h + 17), (250, 250, 210), -1)
for i in range(80):
    cv2.circle(world, (int(rng.integers(0, 2350)), int(rng.integers(215, 345))), int(rng.integers(6, 22)),
               tuple(int(v) for v in rng.integers(30, 200, 3)), -1, cv2.LINE_AA)
world = cv2.GaussianBlur(world, (3, 3), 0)

def scene(name, rain, gameblur, speed=10):
    d = f"{out}/{name}"; os.makedirs(d + "/in", exist_ok=True); os.makedirs(d + "/out", exist_ok=True)
    drops = np.stack([rng.uniform(0, W, 320), rng.uniform(0, H, 320)], 1)
    for f in range(N):
        x = 50 + f * speed
        img = world[:, x:x + W].copy()
        if gameblur: img = cv2.blur(img, (speed, 1))
        a = np.zeros((H, W), np.float32)
        if rain:
            drops[:, 1] += 30; drops[:, 0] += 4
            o = drops[:, 1] > H
            drops[o, 1] -= H + 30; drops[o, 0] = rng.uniform(-30, W, o.sum())
            for (dx, dy) in drops:
                cv2.line(a, (int(dx), int(dy)), (int(dx - 3), int(dy - 20)), 0.45, 1, cv2.LINE_AA)
            img = (img.astype(np.float32) * (1 - a[..., None]) + 235 * a[..., None]).astype(np.uint8)
        cv2.rectangle(img, (0, 0), (W, 34), (30, 30, 40), -1)
        cv2.putText(img, "HP 100   COINS 2531", (14, 24), cv2.FONT_HERSHEY_SIMPLEX, 0.7, (255, 255, 255), 2, cv2.LINE_AA)
        cv2.imwrite(f"{d}/in/f{f:03d}.ppm", img)
        cv2.imwrite(f"{d}/rain{f:03d}.png", (np.clip(a, 0, 1) * 255).astype(np.uint8))

def fence(name, speed=26):
    # a fast camera turn in front of a fence (bars every 14 px) with the town behind it: look-alike shifts one bar
    # apart used to make the motion guesses jump from block to block, tearing the blur. Writes the true motion too.
    d = f"{out}/{name}"; os.makedirs(d + "/in", exist_ok=True); os.makedirs(d + "/out", exist_ok=True)
    fw = world.copy()
    for x in range(0, fw.shape[1], 14): cv2.rectangle(fw, (x, 130), (x + 4, 240), (40, 40, 45), -1)
    cv2.rectangle(fw, (0, 140), (fw.shape[1], 146), (40, 40, 45), -1)
    cv2.rectangle(fw, (0, 220), (fw.shape[1], 226), (40, 40, 45), -1)
    x, true = 60.0, []
    for f in range(N):
        sp = speed * (0.3 + 0.7 * abs(np.sin(f / 5.0)))
        x += sp
        true.append(sp)
        xi = int(x); fr = x - xi
        img = cv2.addWeighted(fw[:, xi:xi + W], 1 - fr, fw[:, xi + 1:xi + 1 + W], fr, 0)
        cv2.rectangle(img, (0, 0), (W, 34), (30, 30, 40), -1)
        cv2.imwrite(f"{d}/in/f{f:03d}.ppm", img)
        cv2.imwrite(f"{d}/rain{f:03d}.png", np.zeros((H, W), np.uint8))
    np.savetxt(f"{d}/true.txt", -np.array(true))

def spin(name):
    # a field of flowers seen from above while the camera turns around the player: every point turns around one spot
    # of the screen, so the motion differs everywhere (one overall shift is wrong), and the flowers all look alike
    d = f"{out}/{name}"; os.makedirs(d + "/in", exist_ok=True); os.makedirs(d + "/out", exist_ok=True)
    r2 = np.random.default_rng(3)
    S = 1600
    tex = np.zeros((S, S, 3), np.uint8); tex[:] = (40, 150, 40)
    for y in range(0, S, 22):
        pts = np.array([[x, y + (6 if (x // 22) % 2 else 0)] for x in range(0, S + 22, 22)], np.int32)
        cv2.polylines(tex, [pts], False, (34, 128, 34), 3, cv2.LINE_AA)
    for gy in range(0, S, 60):
        for gx in range(0, S, 60):
            x, y = gx + r2.integers(-10, 10), gy + r2.integers(-10, 10)
            col = [(250, 250, 250)] * 6 + [(40, 40, 220), (220, 90, 40)]
            col = col[r2.integers(0, len(col))]
            for a in range(5):
                ang = a * 2 * np.pi / 5 + r2.uniform(0, 1)
                cv2.circle(tex, (int(x + 9 * np.cos(ang)), int(y + 9 * np.sin(ang))), 7, col, -1, cv2.LINE_AA)
            cv2.circle(tex, (x, y), 4, (40, 220, 250), -1, cv2.LINE_AA)
    c = np.array([W / 2, H * 0.55])
    th, dths = 0.0, []
    for f in range(N):
        dth = np.radians(1.0 + 3.0 * abs(np.sin(f / 4.0)))
        th += dth
        R = np.array([[np.cos(th), -np.sin(th)], [np.sin(th), np.cos(th)]])
        A = np.hstack([R, (np.array([S / 2, S / 2]) - R @ c)[:, None]])
        img = cv2.warpAffine(tex, A, (W, H), flags=cv2.INTER_LINEAR | cv2.WARP_INVERSE_MAP)
        cv2.rectangle(img, (0, 0), (W, 34), (30, 30, 40), -1)
        cv2.imwrite(f"{d}/in/f{f:03d}.ppm", img)
        cv2.imwrite(f"{d}/rain{f:03d}.png", np.zeros((H, W), np.uint8))
        dths.append(dth)
    np.savetxt(f"{d}/turn.txt", [c[0], c[1]] + dths)

scene("pan", False, False)
scene("rain", True, True)
fence("fence")
spin("spin")
