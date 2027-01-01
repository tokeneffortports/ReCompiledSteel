# Robot mods

(New places to fight in: [arenas.md](arenas.md). New moves:
[moves.md](moves.md). Leagues: [leagues.md](leagues.md). Achievements for any
mod: [achievements.md](achievements.md).)

The game loads extra robots from a folder called **`mods`** next to the game
executable, one sub-folder per robot. It installs them by itself each time it
starts. You don't run any tools, edit any files or rebuild anything.

```
ReCompiledSteel\
  realsteel.exe        (realsteel on Linux / Steam Deck)
  mods\
    MyRobot\           <- one folder per robot
```

## Installing a robot

1. Unzip the robot into the game's `mods` folder, so that the robot's folder
   is directly inside `mods` (`mods\MyRobot\robot.txt` must exist).
2. Start the game. The first start after a change takes a few seconds
   longer while the game builds and installs the robot.
3. **Assembly Mode → your robot → Customize**: the new parts are in each list
   (Head, Body, Arms, Fists, Legs), named after the robot. Buy them in the
   shop if they are not yours yet, equip them and save. Many robots are also
   **fighters of their own**: pick them in character select, next to Atom and
   the others.

- One of the game's later official add-ons must be installed: **REAL STEEL
  Add-on 19 or newer** (mods are added on top of the newest one).
- A robot that cannot be loaded - no such add-on, a base set (`based_on`) the
  game does not know or whose add-on files are missing, a model with a
  problem - is left out, and the game says which and why in a message at the
  bottom of the screen after it starts (and in its log).
- To switch a robot off or remove it, use the Mods page (below). Deleting its
  folder works too: a saved robot wearing its parts then looks like the set
  they are based on, and the page offers to clean up the rest.
- Online, players only see each other's matches when they have the same mods
  installed. The MULTIPLAYER panel lists which mods are missing on which side.
- To update a mod, overwrite its files. The game notices the change and
  reinstalls it. Keep the `name` in `robot.txt` the same: a renamed robot is a
  new robot.

## The Mods page

**Help and Options → Game Options**, then **LB**: the last pages list your
mods, sorted into robots, parts, moves, arenas and leagues. The line at the bottom says
what the mod under the cursor is, its id, and what the chosen value does.
Changes apply at the next start.

| Value | What happens |
| --- | --- |
| ON / OFF | Off leaves the folder where it is. Robots wearing the parts look like the standard set until you switch it on again |
| NEW ID | Moves the mod to a free id, for when two mods ask for the same one |
| AUTHOR'S ID | Back to the id the mod came with |
| REMOVE | Robots wearing its parts get the standard ones, robots with the move get one of the game's, and the id is free again. The folder goes to `mods_removed`, next to your saves, so you can still change your mind |
| NOT LOADED | Something is wrong with it, the bottom line says what |
| ON - ID CLASH | Another mod has the same id. It works with another one for now |
| GONE | You deleted the folder, but your save still has its parts. REMOVE cleans that up |

**USE MODS** at the top switches all of them off at once, to see whether a
problem comes from a mod.

Whenever an id change or a removal touches a save, the game first puts a copy
of the save into `mods_backups`, next to your saves.

## Making a robot

You need the game installed from your own copy, this repository, and
Python 3 with numpy (`pip install numpy`).

```bash
python tools/mods/make_mod.py --new mods/MyRobot --name "MY ROBOT" --based-on KOGA
```

This starts a robot: a `robot.txt` and a simple blocky robot fitted to the
chosen skeleton (seven OBJ models with PNG textures). Reshape and repaint it
in any 3D tool and paint program, then check it:

```bash
python tools/mods/make_mod.py mods/MyRobot
```

The check goes through every rule below and tells you exactly what is wrong.
There is nothing to build: copy the folder into the game's `mods` folder and
start the game, which makes the models into game files itself, from the
player's own copy of the base set. To share a robot, zip its folder as it is.
It holds only your own files, no data from the game, and players don't need
Python. (Older robots came with a `built` folder; the game still loads those,
but a folder with its models uses them and ignores `built`.)

`make_mod.py` reads the base set from the game folder and the add-ons from your
user data folder (`Documents\realsteel` on Windows,
`~/.local/share/realsteel` on Linux). Use `--game <folder>` and `--root <folder>`
if yours are elsewhere. To look at a robot without the game, run
`python tools/mods/render_folder.py mods/MyRobot preview.png hero front back`.

### The folder

```
MyRobot\
  robot.txt                 name, based_on, id, stats (below)
  body.obj  legs.obj  head.obj  arm_l.obj  arm_r.obj  fist_l.obj  fist_r.obj
  <part>_diffuse.png        colour, required for every part
  <part>_glow.png           glow mask (white glows), optional
  <part>_normal.png, _gloss.png, _ao.png    optional
  skeleton_scale.txt        one number, the robot's size, optional
  icon.png                  its picture in character select, optional
```

**Coordinates.** Each part has its own space. Reshape a part in place; don't
move, rotate or scale it as a whole, because the game attaches it to the
skeleton where it is. The axes are **+X = the robot's left, +Y = down, and the
robot faces −Z**. Most tools assume +Y up, so import and export without any
axis conversion or unit scaling. `body` and `legs` share one space, with the
hips at the origin and the floor at about Y = 11.3. A robot is roughly 24
units tall.

**Groups.** Every face must be in one of its part's named groups (OBJ `g`
lines). A group moves with one bone:

| Part | Groups |
| --- | --- |
| `body` | `chest`, `abdomen`, `hips` |
| `legs` | `thigh_l`, `shin_l`, `foot_l`, `toe_l`, `thigh_r`, `shin_r`, `foot_r`, `toe_r` |
| `head` | `head` |
| `arm_l`, `arm_r` | `upper` (with the shoulder armour), `forearm` (with the elbow) |
| `fist_l`, `fist_r` | `fist` |

`_l` is the robot's left. A suffix added by a tool (`chest.001`) is fine.

**Faces.** Use triangles and quads. Wind them counter-clockwise seen from
outside; back faces are not drawn. Every corner needs a texture coordinate.
Normals are used if present. Keep each group under about 20,000 faces. Stock
parts use a few thousand per part, and the game has to stay at 60 fps.

**Textures.** Use OBJ UVs in the 0..1 square of the part's own texture, with
no tiling. Sizes: `body` and `legs` 1024 × 512, `head` and arms 512 × 512,
fists 512 × 256. Other sizes are resampled. Use PNG, 8 bits per channel, not
interlaced. Alpha is ignored. The colour texture is reduced to 256 colours,
so flat colours survive best.

**Designer areas.** The garage's Designer can repaint a part in up to four
areas. Without anything special a part is one area. To split it, give its faces
materials called `area_1`, `area_2`, `area_3` and `area_4` (the OBJ's `usemtl`
lines; a suffix such as `.001` is fine). Faces with `area_none`, or with any
other material in a part that uses these, are never repainted. Don't let two
areas share the same place on the texture, and keep the texture light where
players should see their colour well. The 256 colours are then shared out
between the areas.

### robot.txt

```
name = MY ROBOT        # what the parts are called (letters and spaces, up to 14)
based_on = KOGA        # skeleton and starting stats, see Skeletons (default BASENJA)
id = 512               # see Ids
author = YOUR NAME     # optional, shown on the Mods page
version = 1.0          # optional, shown on the Mods page
```

### A fighter of its own

One more line puts the whole robot into character select, with its own name,
picture and stats:

```
fighter = yes
```

Players can fight with it right away, without buying parts first. The parts are
in the garage as well. These lines are optional:

```
fighter = 12                # its fighter id instead of "yes", see Ids
full_name = THE MIGHTY ONE  # name in select and fights, up to 31 letters (default: name)
title = PRIDE OF THE DOCKS  # shown when it enters the ring, up to 47 letters
height = 8'2.5              # the height shown, feet and inches (default 7'9)
lights = 40E080             # colour of the parts painted in _glow.png (default 91EBFF)
sort = 40                   # place in character select (default: at the end)
```

- **Picture.** Without one the game draws the robot's head and shoulders itself.
  For your own, add `icon.png` (8 bits per channel, any size from 256 x 256 up).
  The middle of it is shown in the game's frame; where it is transparent, the
  frame's blue or red shows.
- **Height** is only the number on the screen. The real size comes from the
  skeleton and `skeleton_scale.txt`.
- **Style and moves.** A fighter boxes like Atom unless you say otherwise:

  ```
  style = ZEUS                        # boxes like this robot of the game
  moves = BLACK FLASH, , DODGE THIS   # its tech moves, up to four
  ```

  `style` takes the punches, combos, blocks, stance and tech moves of any robot
  of the game or its add-ons, by the name shown in character select. `moves`
  then replaces the four tech moves: mods' moves (see [moves.md](moves.md)) and
  the game's own by name, in the order RB + B, A, X, Y. A place left empty, or a
  move that is not installed, stays as the style has it.
- **Strength** comes from the parts (Stats, below). To set the figures of the
  whole robot as character select shows them, add a `[feel]` section. It counts
  whenever all seven parts are worn together:

```
[feel]
core_hp = 3400
power_charge = 1600
attack = 2700
defense = 2500
resilience = 6          # this and the rest: 1 to 10
damage_recovery = 5
power_recovery = 6
punch_speed = 6
movement_speed = 5
mobility = 6
```

Atom's battle rating is about 2250, the strongest robots of the game reach
about 6000. The game has room for 80 more fighters at a time.

### Stats

Parts fight with the numbers of the `based_on` set. To change them, add
sections. Any value you leave out keeps the base set's:

```
[head]
sub_hp = 1100
defense = 950

[arms]            # both arms; [arm_l] / [arm_r] for one
attack = 1050

[fists]
attack = 1200

[all]
price = 2000
```

| Key | In the game | Parts |
| --- | --- | --- |
| `sub_hp` | SUB HP | head, body, arms |
| `attack` | ATK | arms, fists |
| `defense` | DFN | head, body, arms |
| `durability` | DRB | all |
| `energy` | ENG | all |
| `weight` | WGT (lbs) | all |
| `power_charge` | POWER CHARGE | body |
| `weight_capacity` | WEIGHT CAPACITY | legs |
| `price` | shop price | all |

Stock Lv.5 parts sit around sub HP 900-1300, attack 900-1100, defense
780-1070 and durability 5-9. The other fields of a part's record can be set
as `field<N> = value` (N = 0..97). `python tools/mods/show_stats.py <SET>`
prints a stock set's records to start from.

### Skeletons

`based_on` picks a stock set's skeleton: limb lengths, shoulder width and
where the parts plug together. The animations are shared, so every skeleton
works with every move. The choice also sets the starting stats, weight and
price. Pick it first, since the models are shaped around its joints.
`skeleton_scale.txt` scales the whole robot on top.

Lengths are in game units (legs = hip to floor; shoulder = how far the
shoulder joint sits out from the chest bone). The pictures show each set's
own robot on its skeleton, front and side.

| `based_on` | Legs | Thigh | Shin | Shoulder out | Forearm | Picture |
| --- | --- | --- | --- | --- | --- | --- |
| BASENJA | 11.3 | 4.3 | 4.6 | 4.3 | 4.2 | [view](skeletons/BASENJA.png) |
| BIOTECH | 12.8 | 5.5 | 5.7 | 0.4 | 3.7 | [view](skeletons/BIOTECH.png) |
| BOULDER | 11.9 | 4.6 | 4.9 | 1.2 | 4.0 | [view](skeletons/BOULDER.png) |
| CARAPACE | 12.9 | 5.6 | 6.6 | 1.6 | 3.9 | [view](skeletons/CARAPACE.png) |
| CHROMIUM | 13.0 | 5.6 | 5.7 | 1.7 | 3.9 | [view](skeletons/CHROMIUM.png) |
| FANTOM | 12.2 | 5.1 | 5.4 | 0.9 | 3.8 | [view](skeletons/FANTOM.png) |
| GEMINI | 13.1 | 5.3 | 6.4 | 2.7 | 3.7 | [view](skeletons/GEMINI.png) |
| GIMLET | 12.9 | 4.9 | 6.0 | 1.0 | 3.5 | [view](skeletons/GIMLET.png) |
| GORDIAS | 13.7 | 5.8 | 6.3 | 1.4 | 4.0 | [view](skeletons/GORDIAS.png) |
| JUPITER | 13.1 | 5.8 | 5.9 | 1.5 | 3.7 | [view](skeletons/JUPITER.png) |
| KOGA | 13.7 | 4.6 | 6.6 | 1.9 | 4.9 | [view](skeletons/KOGA.png) |
| MING | 13.6 | 4.7 | 7.1 | 0.5 | 3.6 | [view](skeletons/MING.png) |
| NECTRON | 12.7 | 5.2 | 5.3 | 2.1 | 3.9 | [view](skeletons/NECTRON.png) |
| PLATED | 12.3 | 5.5 | 4.9 | 0.9 | 4.5 | [view](skeletons/PLATED.png) |
| PROTON | 12.0 | 5.5 | 4.6 | 0.9 | 4.5 | [view](skeletons/PROTON.png) |
| QUADRITECH | 13.1 | 4.8 | 6.2 | 0.9 | 3.6 | [view](skeletons/QUADRITECH.png) |
| QUANTUM | 12.0 | 4.5 | 6.6 | 3.0 | 3.1 | [view](skeletons/QUANTUM.png) |
| RAMPAGE | 12.5 | 5.2 | 6.1 | 1.1 | 4.0 | [view](skeletons/RAMPAGE.png) |
| REPTILAX | 13.6 | 5.6 | 7.3 | 2.0 | 3.9 | [view](skeletons/REPTILAX.png) |
| ROCKET | 12.0 | 5.2 | 5.8 | 2.3 | 3.9 | [view](skeletons/ROCKET.png) |
| SCRAPHEAP | 11.7 | 3.2 | 5.9 | 1.4 | 4.5 | [view](skeletons/SCRAPHEAP.png) |
| SCYPHON | 13.8 | 5.4 | 6.8 | 1.4 | 2.8 | [view](skeletons/SCYPHON.png) |
| SHOGUN | 12.2 | 5.3 | 5.3 | 1.0 | 4.3 | [view](skeletons/SHOGUN.png) |
| ZELEZO | 13.1 | 5.1 | 5.5 | 3.5 | 4.5 | [view](skeletons/ZELEZO.png) |

### Generators, fluids and motherboards

A folder with a `core.txt` instead of a `robot.txt` is a single inner part for
the garage. It needs no model and works in any robot:

```
name = IRONHEART X
type = generator                # generator, fluid or motherboard
based_on = KING 10Z             # a stock part of that type
description = Too much power    # the line shown under the list
author = YOUR NAME              # optional
version = 1.0                   # optional
id = 640                        # optional, see Ids

attack = 150
energy_output = 1900
weight = 99
price = 12000
```

Any figure you leave out keeps the value of the `based_on` part:

| Key | Range |
| --- | --- |
| `hp`, `power_charge`, `attack`, `defense`, `energy` | -9999 to 9999 |
| `mobility`, `movement_speed`, `punch_speed`, `resilience`, `damage_recovery`, `power_recovery` | -9 to 9 |
| `energy_output` | 0 to 9999 (generators) |
| `generator_power`, `weight` | 0 to 999 |
| `weight_capacity` | -999 to 999 |
| `price` | 0 to 999999 |

The part belongs to the player from the start. Complete mod robots with a
`[feel]` section fight with their own fixed figures, so most of a core part's
bonuses don't change them.

### Ids

Every mod has an id. Saves and online matches refer to a mod by it, so it has
to be the same on every machine and must not change once people use your mod.
Write it into the mod's text file:

```
id = 512
```

| Kind | File | Ids |
| --- | --- | --- |
| Robot parts | `robot.txt` | 0 to 959 |
| Fighters | `robot.txt`, `fighter = 12` | 1 to 150 |
| Moves | `move.txt` | 0 to 472 |
| Arenas | `arena.txt` | 1 to 9 |
| Leagues | `league.txt` | 1 to 6 |

Each kind has its own row of ids: a move and a robot can both be 200. There are
only nine arena ids and six for leagues, so clashes are normal there and do no
harm.

1. Pick an id that is not in the lists below.
2. Add your mod to the list with a pull request. Never take a published id.

Without an `id` the game works one out from the mod's name. That is fine while
you are trying things, but two names can end up at the same id.

If two installed mods ask for the same id, the first one (alphabetically) keeps
it, the other gets a free one, and the Mods page shows the clash. Online, both
players need the same ids: after NEW ID, the other player has to do the same.

**Robot parts**

| ID | Robot | Based on | Where to get it |
| --- | --- | --- | --- |
| 351 | VESSEL | CHROMIUM | the ReCompiled Steel mods download (release page) |
| 412 | BLACK MAMBA | NECTRON | the ReCompiled Steel mods download (release page) |
| 606 | ANGLER | BOULDER | the ReCompiled Steel mods download (release page) |
| 773 | QUILLBACK | KOGA | the ReCompiled Steel mods download (release page) |

**Fighters**

| ID | Fighter | Where to get it |
| --- | --- | --- |
| 1 | ANGLER | the ReCompiled Steel mods download (release page) |
| 2 | QUILLBACK | the ReCompiled Steel mods download (release page) |
| 3 | VESSEL | the ReCompiled Steel mods download (release page) |
| 4 | BLACK MAMBA | the ReCompiled Steel mods download (release page) |

**Moves**

| ID | Move | Where to get it |
| --- | --- | --- |
| 200 | DODGE THIS | comes with the game |
| 336 | FIVE POINT CORE EXPLODER | comes with the game |
| 337 | BLACK FLASH | comes with the game |

**Leagues**

| ID | League | Where to get it |
| --- | --- | --- |
| 3 | NEW BLOOD LEAGUE | the ReCompiled Steel mods download (release page) |

### Limits

A robot mod can't change the skeleton or the animations. To make it an opponent
in single player, give it a league, see [leagues.md](leagues.md). At most 80 mod fighters fit into character select.
New moves are mods of their own, see [moves.md](moves.md).
Each group moves rigidly with its bone, so there is no smooth bending at the
joints.
