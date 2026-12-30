# Valet

**Add-on cars made easy: build your car once, and it loads under the old layers and the native ports alike.** No patching for each port, no second plugin, no replacing game files. A car is one folder and one small `.dll` in your mods folder.

Valet is a version of [s21's CarLoader 1.3](https://github.com/Parricidium/s21carloader) for GTA VI on PC, shared with s21's OK. **All of the car loading is s21's work**; Valet makes it work with the native ports too.

## For modders

- **One release for your car.** Cars made for CarLoader work unchanged: the same folder, the same `s21car.json`.
- **No port to chase.** The game is found by what is in it, not by the name of a program or layer.
- **Nothing to swap out.** Cars are added in memory, beside the game's own; your game files stay as they are.

It adds cars for offline play only.

## Install

1. Close the game.
2. If you have s21's CarLoader: delete s21carloader.dll from your mods folder (and s21carloader_ds.dll, if you
   have one). Two loaders must never be there together.
3. Get `Valet-1.0.zip` from [Releases](../../releases) and copy the contents of its `mods` folder into your mods folder:

       mods\valet.dll
       mods\s21carloader\s21build.exe

   The folder keeps the name s21carloader, so your settings (s21carloader.ini) stay as they are.
4. Cars install as before: the car's folder and its .dll in the same mods folder. They need no change.
5. Start the game. The first start takes longer while the cars are built.

## Needs

- Your own copy of the game, with the original game_scarlett_master.exe.
- A layer that loads DLL mods.

## What it does that 1.3 doesn't

- Finds the game by what is in it, not by the name of a program or layer.
- Watches the file reads of every module, also ones loaded later.
- Serves reads made with DirectStorage too.
- Works when the signature check is already off.

## Tried with

- LarpMoreBetter 0.9.1: cars loaded and in the game's lists.
- Tequila 0.8.2 (native renderer), Darner v2026.12.28.01, VODKA Continued 1.1.4: the log shows all patches in use.
- LarpMoreBetter 0.8.1: only tried on a stand-in without the game. 1.3 works there.

Parts of a car that need a script hook (ViceHook), such as names and parked cars, still need one.

## If something is wrong

Look in mods\s21carloader\s21carloader.log. A working start has "signature check off in memory" (or "already off")
and "ready (streamed reads: yes, table reads: yes)". If the cars could not be built, the reason is in
mods\s21carloader\s21build_sortie.txt.

To go back: delete valet.dll and put s21carloader.dll back.

## Build

With MinGW-w64 gcc, from the repository's folder (`s21carloader.c` takes in `dstorage.c`):

```
gcc -O2 -Wall -Wextra -shared -static -s -o valet.dll src/loader/s21carloader.c -luser32 -lpsapi
```

`s21build.exe` is s21's, unchanged; its source is in `src/builder`. Licences of what it is built from: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
