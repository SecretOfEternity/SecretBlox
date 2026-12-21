#!/bin/sh
set -e
cd "$(dirname "$0")"
x86_64-w64-mingw32-windres SecretBlox.rc -O coff -o SecretBlox.res
x86_64-w64-mingw32-g++ -std=c++20 -O2 -Wall -municode -mwindows -static SecretBlox.cpp SecretBlox.res -o SecretBlox.exe \
  -ld3d11 -ldxgi -ldcomp -luuid -lole32 -lshell32 -luser32 -lgdi32 -ladvapi32 -lcomctl32 -lmsimg32 -lwinhttp -lbcrypt -lwindowscodecs -luxtheme
