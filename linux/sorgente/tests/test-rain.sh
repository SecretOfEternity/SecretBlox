#!/bin/sh
# Runs the layer's motion blur on synthetic footage (a scrolling world; the same with rain and the game's own motion
# blur; a fast turn in front of a fence) and checks that the scene gets blurred evenly while rain and HUD stay as they
# were. Needs: g++, libvulkan-dev,
# a Vulkan driver (lavapipe works: mesa-vulkan-drivers) and python3 with OpenCV (python3-opencv).
set -e
T=$(cd "$(dirname "$0")" && pwd)
W=$(mktemp -d)
c++ -std=c++17 -O2 -w "$T/vkharness.cpp" -o "$W/vkharness" -lvulkan
python3 "$T/scenes.py" "$W"
export XDG_DATA_HOME="$W/data" SECRETBLOX_TEST_DT=0.008333   # a fixed 120 FPS, so the trail length does not depend on this machine
mkdir -p "$XDG_DATA_HOME/secretblox"
ICD=$(ls /usr/share/vulkan/icd.d/lvp_icd*.json 2>/dev/null | head -1)
[ -n "$ICD" ] && export VK_ICD_FILENAMES="$ICD"
for s in pan rain; do "$W/vkharness" "$W/$s/in" "$W/$s/out" 14 200; done
SBH_MV=-4 "$W/vkharness" "$W/fence/in" "$W/fence/out" 14 200
SBH_MV=-5 "$W/vkharness" "$W/spin/in" "$W/spin/out" 14 200
python3 "$T/measure.py" "$W"
rm -rf "$W"
