# ESPN NFL 2K5 PC 0.8.3

A Windows hotfix for Direct3D 12. Everything else is as it was in 0.8.2.

## Direct3D 12 on newer graphics cards (Radeon RX 9000, GeForce RTX 50)

The Direct3D 12 runtime a PC has is the one that came with its Windows build,
not the one its graphics card was tested against. On a card newer than the
runtime, work the driver would happily take gets refused before it reaches the
driver at all — on Radeon RX 9070 class cards that shows up as refused root
signatures, and in the game as Direct3D 12 misbehaving while Direct3D 11 is
fine.

The game now carries its own Direct3D 12 runtime (Microsoft's DirectX Agility
SDK 1.620.2, November 2026) in a `D3D12` folder next to `NFL2K5.exe`, and uses
it instead of the one in Windows. Nothing is installed on your PC and nothing
outside the game folder is touched — delete the folder and the game goes back
to the Windows runtime, it just starts normally either way.

Your log now says which runtime the game is actually on, so this stops being
guesswork:

```
  [GX] asking for the game's own Direct3D 12 runtime (Agility SDK 620)
  [GX] D3D12Core: C:\Games\NFL2K5-PC\D3D12\D3D12Core.dll
```

**If Direct3D 12 still misbehaves on your card**, send
`%LOCALAPPDATA%\NFL2K5-PC\logs\session.log`. The two lines above, the `[GPU]`
line with your card and driver version, and anything marked `[SDL]` are what
is needed. `F1 > Video > Renderer: Direct3D 11` remains the safe setting and
costs nothing in frame rate.

### Honest about what was tested

The fix was verified here on an RTX 2060 SUPER: the game loads its own runtime,
passes the Direct3D 12 start-up self-test, plays a full game at 60 FPS, and
with the folder removed goes back to the Windows runtime. **It has not been
tested on a Radeon RX 9070** — there is no such card here. It is the fix
Microsoft provides for exactly this problem, but if your RX 9070 is still
unhappy on Direct3D 12, the log will now say a great deal more about why.

## Android

Unchanged. The Android build has no Direct3D 12 in it, so there is no new APK:
use **`NFL2K5-android-0.8.2.apk`** from the
[0.8.2 release](https://github.com/MatthewJeff2002/2K5Remade/releases/tag/v0.8.2).
It is the same game, and it installs over an older one without uninstalling.

## Installing

Replace the files in your existing folder, or extract fresh — both work. Your
saves, music and mods live outside the game folder and are not touched.

Keep the new `D3D12` folder together with `NFL2K5.exe`, `dxcompiler.dll` and
`dxil.dll`. Extracting only `NFL2K5.exe` on top of an older install leaves the
folder missing, which is harmless but loses this fix.

## Which version am I running?

`F1 > System` says, and the first line of the log is
`[BOOT] ESPN NFL 2K5 PC 0.8.3`. Releases numbered **0.7.x** are from an older
line of this project and are **older** than any 0.8.x, whatever date is on
them.

## Third-party

`D3D12/D3D12Core.dll` is Microsoft's, redistributed under the terms in
`docs/third-party/LICENSE-Agility-SDK.txt`.
