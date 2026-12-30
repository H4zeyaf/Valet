# valet.ini: what a car asks of Valet

Put `valet.ini` in your car's folder. Your `<car>.dll` stays the empty on/off switch (`src/loader/s21car_switch.c`): no code of your own.

```ini
[car]
code=613D0521BAC9DE8F      ; your car's 64 bit name code
donor=460AE9E4BC7992D1     ; the donor's, for the gauges

[sound]
like=schafters             ; engine sound of a car of the game, or off

[gauges]
on=1                       ; needles on the dials

[roof]
on=1                       ; a convertible: makes room past the game's 11

[item]                     ; the car's own catalogue item, ADDED to the game: no unused one to hunt for
id=valet_sl63_item         ; its internal name, yours alone. The item's code is the hash (joaat) of it: aa267395
code=aa267395              ; may be left out. Your vehicleinfo sheet and register file name this code
kit=de04b879               ; your kit code, as in the sheet
copy=6f41c811              ; the item to copy, usually the donor's: its mod shop slots come with it
prices=89218095            ; an item whose prices yours gets (with registering)
name=My Car                ; needs a script hook

[names]                    ; more texts, with a script hook: text1 to text7
text1=1c0946cd My Brand
text2=991c85a4 My Model
```

The item code must stand in your car's register file (`<car>.s21reg`) as well as in the vehicleinfo sheet. The game goes by the register file: with the sheet alone, the car silently keeps its old item. Valet's log warns of this.

Never change `id` or `code` of `[item]` or `kit` once your car is released: saved games name them.

A player's `<car>.ini` beside the DLLs goes before `[sound]`, `[gauges]` and, for lamps, `[lights]`.

## Lights: valet_lights.txt

Your own lamps' strength, reach and size. `[lights]` in the player's `<car>.ini` scales a group.

```
group doors
lamp <lamp code> <group number, from 0> <lumens> <reach> <along> <across>
```

## Points of light: valet_glow.txt

More points than the game's shared list has room for.

```
bar <lamp code> <first point> <how many>
point <x> <y> <z> <how far along the bar>
```
