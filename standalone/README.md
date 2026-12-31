# Standalone camera distance mod

The same idea as the cheat table, as a small DLL, so Cheat Engine isn't needed.

It leaves the game's code alone and scales two sets of numbers the game already reads:

- the camera offset table, one pair per camera mode, for true distance
- the field of view of each camera mode

The table's second patch turns off a smoothing routine that is called from 62 places, which is
probably why ship steering breaks. This version doesn't touch it.

## Install

1. Put `dinput8.dll` and `LegoCamera.ini` next to `LEGOSTARWARSSKYWALKERSAGA_DX11.exe`.
2. On Linux (Proton), set the launch options to `WINEDLLOVERRIDES="dinput8=n,b" %command%`.

## Controls

| Action | Keyboard | Controller |
|---|---|---|
| Farther / closer | Page Up / Page Down | Hold R3 + D-pad down / up |
| Wider / narrower view | Insert / Delete | |
| Mod on / off | Home | |

Settings are saved in `LegoCamera.ini`.

## Build

    x86_64-w64-mingw32-gcc -O2 -static -shared -o dinput8.dll legocam.c dinput8.def

## Tested

Steam build 11152800 (product version 1.0.0.21999217) under Proton: walking, aiming, walls and
cutscenes. Not tested yet: flying, vehicles, co-op and Windows. On any other game version it does nothing.
