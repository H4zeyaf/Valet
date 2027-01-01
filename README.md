# Valet

**Add-on cars made easy: build your car once, and it loads under the old layers and the native ports alike.** No patching for each port, no second plugin, no replacing game files. A car is one folder and one small `.dll` in your mods folder.

Valet is a version of [s21's CarLoader 1.3](https://github.com/Parricidium/s21carloader) for GTA VI on PC. **All of the car loading is s21's work**; Valet makes it work with the native ports too.

## For modders

- **One release for your car.** Cars made for CarLoader work unchanged: the same folder, the same `s21car.json`.
- **No port to chase.** The game is found by what is in it, not by the name of a program or layer.
- **Nothing to swap out.** Cars are added in memory, beside the game's own; your game files stay as they are.

It adds cars for offline play only.

## New in 1.5

- **More ways to find the game's folder.** If the running game doesn't say, Valet takes your `game=` line, what ViceHook was told, the folder you picked in your launcher (VODKA, Tequila, Darner), or a folder near the mods folder.
- Fixed: a wrong `game=` line no longer stops the search. A place without `game_scarlett_master.exe` is passed over, and the log says so.

The new places are tried on made-up folders, not in the game yet.

## New in 1.4

- **A parked car**, `[parked]` in `valet.ini`: your car stands at a place of your choice on the map, so players need no menu to get one. Needs a script hook. Tried on a made-up world, not in the game yet; the R8's and GT63's own plugins do it the same way.
- **Shop parts come back after a repair**: a car's own bumper or hood that fell off is fitted again, about a fifth of a second after the repair. Needs ViceHook 0.9.0 or newer.
- **More from a car's own shop parts**: up to 48 of them, colours too, and a part that copies an item no shop sells can take its price from another (`prices=`).
- **Lights that cast shadows**, `how` in `valet_lights.txt`.
- Fixed: with `[dents]`, a later bump made older dents shrink.

Tried in Tequila with one car, not on other ports. See [docs/valet-ini.md](docs/valet-ini.md).

## New in 1.3

- **Firmer bodywork**, `[dents]` in `valet.ini`: a car shows only a share of its dents.
- **Parts that stay on**, `[keep]`: hood, boot lid or bumpers no longer come off in a crash.
- The spoiler stays on when the game counts it as broken.

Tried in Tequila with one car, not on other ports. See [docs/valet-ini.md](docs/valet-ini.md).

## New in 1.2

- **No folder to write down.** Valet learns the game's folder from the running game, so `s21carloader.ini` needs no `game=` line. If it can't, it looks for a folder near the mods folder that holds `game_scarlett_master.exe`, and a `game=` line still works. Tried in Tequila with no line: the folder came from the layer. If nothing finds the game, a popup says what to write and where (tried outside the game only).
- **Mod shop parts of a car's own**, `[part1]` to `[part24]` (48 from 1.4 on) in `valet.ini`. Tried in Tequila: right names in the shop.
- **A rear spoiler that moves with the speed**, `[spoiler]`. Tried in Tequila: it goes up while driving.
- **Lamps** can keep lighting smoke, and a light can be told by its place on the joint. Not tried in the game.

The new things are described in [docs/valet-ini.md](docs/valet-ini.md).

## From 1.1: cars with their own catalogue item

A car no longer has to borrow one of the few unused items of the game. It names its own in a `valet.ini`, and Valet adds it in memory: registering at a Pay 'n' Spray, the mod shop, the price and the name. No code of your own: the car's `.dll` stays an empty switch (`src/loader/s21car_switch.c`). Engine sound, gauges, a soft top and lamps can be asked for in the same file.

**How: [docs/valet-ini.md](docs/valet-ini.md)**

- Tried in Tequila with one car: its own item (registered, still registered after a restart, mod shop, name), engine sound, soft top and points of light. Not tried: gauges and `valet_lights.txt`, and the new features on other ports.
- Cars without a `valet.ini` work as they did in 1.0.
- **A saved game that owns such a car needs Valet and that car.** Sell or get rid of the car before removing either; what the game does with such a save otherwise is not tested.

## Install

1. Close the game.
2. If you have s21's CarLoader: delete s21carloader.dll from your mods folder (and s21carloader_ds.dll, if you
   have one). Two loaders must never be there together.
3. Get the newest `Valet` zip from [Releases](../../releases) and copy the contents of its `mods` folder into your mods folder:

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

With MinGW-w64 gcc, from the repository's folder (`s21carloader.c` takes in `dstorage.c` and `features.c`):

```
gcc -O2 -mcx16 -Wall -Wextra -shared -static -s -o valet.dll src/loader/s21carloader.c -luser32 -lpsapi
```

`s21build.exe` is s21's, unchanged; its source is in `src/builder`. Licences of what it is built from: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
