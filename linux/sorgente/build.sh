#!/bin/sh
# Builds SecretBlox for Linux: the program (secretblox) and the Vulkan layer that blurs inside Sober
# (libsecretblox_vk.so). Development packages needed:
#   Fedora:        sudo dnf install gcc-c++ pipewire-devel wayland-devel mesa-libEGL-devel libglvnd-devel glib2-devel vulkan-headers
#   Arch/CachyOS:  sudo pacman -S --needed base-devel pipewire wayland libglvnd glib2 vulkan-headers
#   Ubuntu/Kubuntu/Debian: sudo apt install g++ libpipewire-0.3-dev libspa-0.2-dev libwayland-dev libegl-dev libopengl-dev libgl-dev libglib2.0-dev libvulkan-dev
#   openSUSE:      sudo zypper install gcc-c++ pipewire-devel wayland-devel libglvnd-devel glib2-devel vulkan-devel
set -e
cd "$(dirname "$0")"
mkdir -p build/proto
for x in proto/*.xml; do
  n=$(basename "$x" .xml)
  wayland-scanner client-header "$x" "build/proto/$n-client.h"
  wayland-scanner private-code "$x" "build/proto/$n-protocol.c"
  cc -O2 -c "build/proto/$n-protocol.c" -o "build/proto/$n-protocol.o"
done
cc -O2 -c pwcap.c $(pkg-config --cflags libpipewire-0.3) $(pkg-config --cflags libspa-0.2 2>/dev/null) -o build/pwcap.o
c++ -std=c++17 -O2 -Ibuild -c secretblox.cpp $(pkg-config --cflags gio-2.0 gio-unix-2.0 wayland-client) -o build/secretblox.o
c++ -o secretblox build/secretblox.o build/pwcap.o build/proto/*-protocol.o \
  $(pkg-config --libs libpipewire-0.3 wayland-egl wayland-client egl opengl gio-2.0 gio-unix-2.0) -lm
c++ -std=c++17 -O2 -fPIC -shared -fvisibility=hidden -Wl,--version-script=vklayer.map vklayer.cpp -o libsecretblox_vk.so
# the settings window needs Qt 6 (Arch: qt6-base, Fedora: qt6-qtbase-devel, Ubuntu/Debian: qt6-base-dev)
if pkg-config --exists Qt6Widgets Qt6Network 2>/dev/null; then
  c++ -std=c++17 -O2 -fPIC gui.cpp $(pkg-config --cflags --libs Qt6Widgets Qt6Network) -o secretblox-gui
  echo "Done / Fatto: $(pwd)/secretblox-gui"
else
  echo "Qt 6 not found: the settings window (secretblox-gui) is not built / Qt 6 non trovato: niente finestra"
fi
echo "Done / Fatto: $(pwd)/secretblox $(pwd)/libsecretblox_vk.so"
