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

[spoiler]                  ; a rear spoiler that moves with the speed, see below
parent=20                  ; number of the joint it hangs on (the boot lid's)
hinge=0 -0.135 -0.064      ; where it turns, from that joint, in metres
cruise=16                  ; degrees up while driving
brake=26.5                 ; and on the brakes
up=65                      ; km/h: up from here,
down=50                    ; down again below this,
air=50                     ; brake position from here

[item]                     ; the car's own catalogue item, ADDED to the game: no unused one to hunt for
id=valet_sl63_item         ; its internal name, yours alone. The item's code is the hash (joaat) of it: aa267395
code=aa267395              ; may be left out. Your vehicleinfo sheet and register file name this code
kit=de04b879               ; your kit code, as in the sheet
copy=6f41c811              ; the item to copy, usually the donor's: its mod shop slots come with it
prices=89218095            ; an item whose prices yours gets (with registering)
name=My Car                ; needs a script hook

[part1]                    ; a mod shop part of your own, [part1] to [part24]: ADDED to the game like [item]
id=valet_sl63_mansory_hood ; its internal name. The hash of it is the item's code: field 73b59518 of the part in your sheet
part=1a2b3c4d              ; the part's code in your sheet
copy=ae64ac90              ; the item of a part of the same kind: its page in the shop, its price
name=Mansory Vented Hood   ; needs a script hook

[names]                    ; more texts, with a script hook: text1 to text7
text1=1c0946cd My Brand
text2=991c85a4 My Model
```

The item code must stand in your car's register file (`<car>.s21reg`) as well as in the vehicleinfo sheet. The game goes by the register file: with the sheet alone, the car silently keeps its old item. Valet's log warns of this.

Never change `id` or `code` of `[item]` or `kit` once your car is released: saved games name them.

A player's `<car>.ini` beside the DLLs goes before `[sound]`, `[gauges]` and, for lamps, `[lights]`.

## A spoiler that moves

The game has a part for this that it no longer runs: it goes to every car whose skeleton has two joints named `spoiler` and `struts`, and Valet makes it work. Put the spoiler's shapes on `spoiler`, with no dent zone, and the joint at the hinge; `struts` only has to be there. With `[spoiler]` it turns about its hinge at your speeds and angles; without, it stays down.

A player's `<car>.ini` can keep it down: `[spoiler]` `on=0`.

### [dents]

```ini
[dents]
print=66f3e931   ; which car: FNV-1a (32 bit words) over the undamaged corners in the far model's crash table
ends=0.4         ; share of a dent that shows at the front and rear
middle=0.8       ; and at the doors. 1 = as the game has it, 0 = none
```

The game dents every car alike. `print` changes whenever the car's crash zones change. A player's `<car>.ini` can set `ends` and `middle`.

### [keep]

Parts that never come off in a crash.

```ini
[keep]
print=66f3e931   ; which car, the same number as in [dents]
joints=5 17 44 48   ; up to 6 joint numbers of your model whose parts stay on
```

In your model, give each of these parts the strength -2 in its part record: no car of the game has that value. Both are needed, because the game has more than one way of taking a part off. Don't remove the model's flag 4 from a part instead: the game crashes. Cars without `[keep]` are not touched.

## Lights: valet_lights.txt

Your own lamps' strength, reach and size. `[lights]` in the player's `<car>.ini` scales a group.

```
group doors
lamp <lamp code> <group number, from 0> <lumens> <reach> <along> <across> [<lights smoke: 0 or 1> [<x> <y> <z>]]
```

Without the last ones the light passes smoke and glass by. x y z: the light's offset on its joint, as in your `lights.zmt`. Give it when the game's own cars use the same lamp code, or their lamps change too.

## Points of light: valet_glow.txt

More points than the game's shared list has room for.

```
bar <lamp code> <first point> <how many>
point <x> <y> <z> <how far along the bar>
```
