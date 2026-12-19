# Checks the processed frames: the moving scene must be blurred, rain must stay as it was, the HUD must not change.
#   python3 measure.py DIR
import cv2, numpy as np, sys
d = sys.argv[1]
ok = True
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
print("RAIN TEST PASSED" if ok else "RAIN TEST FAILED")
sys.exit(0 if ok else 1)
