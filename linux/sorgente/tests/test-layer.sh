#!/bin/sh
# Test of the Vulkan layer without a GPU or a screen: weston (headless) + vkcube on lavapipe. The layer is loaded the
# way Sober loads it (implicit layer in XDG_DATA_HOME); frame 40 is saved before and after the blur and compared.
# Needs: weston, vulkan-tools (vkcube-wayland), mesa-vulkan-drivers (lavapipe), python3.
set -e
SRC=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
export XDG_RUNTIME_DIR="$T/run" XDG_DATA_HOME="$T/data"
mkdir -p "$XDG_RUNTIME_DIR" "$XDG_DATA_HOME/vulkan/implicit_layer.d" "$XDG_DATA_HOME/secretblox"
chmod 700 "$XDG_RUNTIME_DIR"
cp "$SRC/libsecretblox_vk.so" "$XDG_DATA_HOME/secretblox/"
cat > "$XDG_DATA_HOME/vulkan/implicit_layer.d/secretblox.json" <<J
{"file_format_version": "1.1.2", "layer": {"name": "VK_LAYER_SECRETBLOX_motion_blur", "type": "GLOBAL",
 "library_path": "$XDG_DATA_HOME/secretblox/libsecretblox_vk.so", "api_version": "1.3.0", "implementation_version": "2",
 "description": "test", "functions": {"vkNegotiateLoaderLayerInterfaceVersion": "vkNegotiateLoaderLayerInterfaceVersion"},
 "disable_environment": {"SECRETBLOX_DISABLE": "1"}}}
J
printf 'enabled=1\nblur_amount=200\nmax_blur_px=120\n' > "$XDG_DATA_HOME/secretblox/settings.ini"
weston --backend=headless-backend.so --socket=wl-test --width=800 --height=600 --idle-time=0 > "$T/weston.log" 2>&1 &
W=$!
sleep 3
ICD=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -1)
WAYLAND_DISPLAY=wl-test VK_ICD_FILENAMES="$ICD" SECRETBLOX_DUMP=40 SECRETBLOX_TEST_DT=0.008333 timeout 120 vkcube-wayland --c 80 > "$T/vkcube.log" 2>&1 || true
kill $W 2>/dev/null || true
echo "--- layer log"; cat "$XDG_DATA_HOME/secretblox/layer.log" || true
python3 - "$XDG_DATA_HOME/secretblox" <<'PY'
import sys
d = sys.argv[1]
def ppm(p):
    b = open(p, 'rb').read()
    parts = b.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    return w, h, parts[3]
w, h, a = ppm(d + '/dump-before.ppm')
_, _, b = ppm(d + '/dump-after.ppm')
changed = sum(1 for i in range(0, len(a), 3) if max(abs(a[i] - b[i]), abs(a[i+1] - b[i+1]), abs(a[i+2] - b[i+2])) > 8)
corner = max(abs(a[i] - b[i]) for i in range(0, 3 * 40))   # top-left corner: still background, must not change
print(f"frame {w}x{h}: {changed} pixels blurred, still corner difference {corner}")
assert changed > 1000, "the moving cube was not blurred"
assert corner == 0, "still pixels changed"
print("LAYER TEST PASSED")
PY
rm -rf "$T"
