# Checks the processed frames: the moving scene must be blurred, rain must stay as it was, the HUD must not change.
#   python3 measure.py DIR
import cv2, numpy as np, sys
d = sys.argv[1]
ok = True
FENCE_RIGHT, FENCE_JUMPS, SPIN_RIGHT = 0.9, 0.03, 0.88
for name, min_blur, max_rain in (("pan", 0.08, None), ("rain", 0.05, 0.15)):
    blurred, smeared, hud = [], [], []
    for f in range(4, 14):
        a = cv2.imread(f"{d}/{name}/in/f{f:03d}.ppm").astype(int)
        o = cv2.imread(f"{d}/{name}/out/f{f:03d}.ppm").astype(int)
        rain = cv2.imread(f"{d}/{name}/rain{f:03d}.png", 0) > 60
        diff = np.abs(a - o).max(2)
        hud.append(diff[:34].max())
        diff, rain = diff[34:], rain[34:]
        blurred.append((diff[~rain] > 10).mean())
        if rain.any(): smeared.append((diff[rain] > 30).mean())
    b, h = float(np.mean(blurred)), int(max(hud))
    line = f"{name}: scene blurred {b:.3f}, HUD change {h}"
    if smeared: line += f", rain smeared {float(np.mean(smeared)):.2f}"
    print(line)
    ok &= b >= min_blur and h <= 2 and (max_rain is None or float(np.mean(smeared)) <= max_rain)
# fence: the guessed motion along the fence must be the camera's (look-alike shifts one bar away make the blur tear
# into blocks). The harness dumps the motion field (quarter size, full-size pixels / 4) of every frame from 4 on.
true = np.loadtxt(f"{d}/fence/true.txt")
right, jumps = [], []
for f in range(4, 14):
    b = open(f"{d}/fence/out/mv-dilated-{f:03d}.bin", "rb").read()
    w, h = np.frombuffer(b[:8], np.int32)
    vx = np.frombuffer(b[8:], np.float16).reshape(h, w, 4)[33:60, 4:w - 4, 0].astype(np.float32) * 4
    right.append((np.abs(vx - true[f]) < 3).mean())
    jumps.append((np.abs(np.diff(vx, axis=1)) > 4).mean())
r, j = float(np.mean(right)), float(np.mean(jumps))
print(f"fence: motion right {r:.2f} (worst frame {min(right):.2f}), block jumps {j:.3f}")
ok &= r >= FENCE_RIGHT and j <= FENCE_JUMPS
# spin: the camera turning around the player over look-alike flowers; the motion must follow the turn everywhere
t = np.loadtxt(f"{d}/spin/turn.txt")
cx, cy, turns = t[0], t[1], t[2:]
right = []
for f in range(5, 14):
    b = open(f"{d}/spin/out/mv-dilated-{f:03d}.bin", "rb").read()
    w, h = np.frombuffer(b[:8], np.int32)
    a = np.frombuffer(b[8:], np.float16).reshape(h, w, 4)[..., :2].astype(np.float32) * 4
    yy, xx = np.mgrid[0:h, 0:w]
    qx, qy = xx * 4 + 2.0 - cx, yy * 4 + 2.0 - cy
    ct, st = np.cos(turns[f]), np.sin(turns[f])
    tx, ty = qx - (ct * qx - st * qy), qy - (st * qx + ct * qy)
    err = np.hypot(a[..., 0] - tx, a[..., 1] - ty)
    right.append((err < np.maximum(3, 0.25 * np.hypot(tx, ty)))[yy > 9].mean())
r = float(np.mean(right))
print(f"spin: motion right {r:.2f} (worst frame {min(right):.2f})")
ok &= r >= SPIN_RIGHT
print("RAIN TEST PASSED" if ok else "RAIN TEST FAILED")
sys.exit(0 if ok else 1)
