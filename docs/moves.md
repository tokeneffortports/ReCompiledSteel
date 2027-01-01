# Move mods

The game loads extra **tech moves** from the same **`mods`** folder as robots
and arenas (see [modding.md](modding.md)), one sub-folder per move. Players run
no tools and nothing of the game is changed: the moves are added in memory each
time it starts.

```
mods\
  dodge_this\          <- one of the examples that come with the game
    move.txt           name, hits, damage and so on
    animation.txt      the animation, made in Blender or by a script
```

## Using one

A robot of your own: **Assembly Mode > your robot > Customize > Profile > Tech
Moves**. Mod moves are in the list with the game's, cost nothing and need no
level. **Y** shows a preview. In a fight they are on RB + X / Y / B / A like
any other tech move.

- The [Mods page](modding.md#the-mods-page) switches a move off or removes it. A
  saved robot that has it gets one of the game's moves instead.
- The list has room for 500 tech moves, the game's own and the add-on packs' (86
  with every pack) included. Any that don't fit are named in a message.
- A move that can't be loaded is left out, and a message at the bottom of the
  screen says why. Everything else still loads.
- **Online**, both players need the same moves, as with robot mods.
- A move can bring achievements, see [achievements.md](achievements.md).

## The quickest move: change one of the game's

Without an `animation.txt` a move plays one of the game's own animations. This
is a whole mod:

```
name = SLEDGEHAMMER
description = Slower on the energy, harder on the jaw.
base = 2702
damage = 400
energy = 700
```

`base` is a tech move of the game: 2700 to 2799, or 3000 to 3026. Not every
number is in use; the game tells you when one isn't.

## Your own animation in Blender

You need [Blender](https://www.blender.org) and this project's `tools` folder.

1. Make a scene to animate in, with any robot mod as the body:

   ```
   blender --background --factory-startup --python tools/mods/blender/rs_move.py -- make mods/angler my_move.blend
   ```

   Add one of the examples' `animation.txt` at the end to start from that move.
2. Open `my_move.blend`, select the robot and go to **Pose Mode**. Move the
   handles: `hand_l/r`, `foot_l/r`, `elbow_l/r` and `knee_l/r` (the last two
   say which way the joint points). Turn `root` (hips), `koshi` (waist),
   `mune` (chest), `kubi` (neck) and `atama` (head).
3. Key your poses. The scene runs at **30 frames a second**; set its end to the
   move's last frame. 10 to 300 frames; the game's own are 60 to 110.
4. Start and end in the guard the scene opens with, or the robot jumps when the
   move begins or is over.
5. Move the robot forward by moving `root` **and** the feet. The robot faces
   -Y. The game's moves step 16 to 29 units forward, a robot being 21 tall.
6. In the Text Editor open `export_move.py` and press **Run Script**. It writes
   `animation.txt` next to the .blend.
7. Put it in a folder with a `move.txt` and start the game.

To look at a move without the game:

```
blender --background --factory-startup --python tools/mods/blender/rs_move.py -- preview animation.txt pictures mods/angler
```

## Or by script

`tools/mods/move_rig.py` is a small pose language: place the fists, feet and
hips at a few frames and it works out the rest. The three examples are made
with it; [showcase_moves.py](../tools/mods/showcase_moves.py) is short and
meant to be copied.

## move.txt

One `name = value` per line, `#` starts a comment. Frames are frames of the
animation, 30 a second, counted from 0.

| Setting | Meaning |
|---|---|
| `name` | What the list shows, up to 31 letters. Also how the game knows the move, so don't change it later |
| `id` | A number from 0 to 472 that is the move's own, see [Ids](modding.md#ids) |
| `author`, `version` | Optional, shown on the Mods page |
| `description` | The text below the list |
| `base` | The game's move it takes everything from that you don't set. Default 2702 |
| `damage` | A strong move of the game does 250 to 350 |
| `part_damage` | What the part that is hit (head, body or an arm) loses, 0 to 500. The game's tech moves do about 30, the hardest 70. Without the line it is the base move's |
| `energy` | What it costs, 200 to 900 in the game's |
| `unblockable` | `yes`: a guard does not stop it, only getting out of the way does |
| `knockdown` | `yes`: the last hit throws the other robot |
| `reach` | How far around the fist it still hits: 10 is the fist itself, 20 twice its size |

Only with an animation of its own:

| Setting | Meaning |
|---|---|
| `hits` | The frame of every hit, up to 8, at least 4 frames apart. Needed |
| `limb` | `left`, `right` or `both` fists |
| `length` | How many frames the fist hits for. Default 3 |
| `turn` | Until this frame the robot still turns towards the other one |
| `recover` | From this frame the player can move again |
| `dodge` | The first and the last frame in which punches go past the robot |
| `sound` | A frame and a sound of the game. 2000 servo, 500 to 502 swings, 606 impact. As many lines as you like |
| `shake` | A frame and how strongly the picture shakes, 1 to 100. As many lines as you like |
| `first_must_land` | `yes`: if the first hit is guarded, dodged or misses, the robot goes back to its guard and the other hits don't come |
| `miss_cost` | Percent of a full POWER CHARGE bar lost when that happens, on top of `energy` |
| `hit_stamina` | Percent of a full bar (0 to 150) the POWER CHARGE is raised to when the first hit lands. Above 100 it stays there until it is used |
| `miss_stamina` | The same (0 to 100) for when the first hit is blocked or misses. Needs `first_must_land` |
| `stack` | How many in a row count (2 to 10) and the seconds (1 to 30) after one ends in which the next still counts. From the second on, the move plays without its `closeup` and `slow` lines. A first hit that does not land ends the row |
| `stack_speed` | How fast the move plays from the second on, in percent (100 to 180) |
| `stack_risk` | `yes`: from the second on, a first hit that does not land takes the whole POWER CHARGE and leaves the robot itself stunned until its player has hammered the buttons (about 15 presses). Needs `first_must_land` |
| `stack_stamina` | Percent (0 to 50) that each one after the first adds to `hit_stamina`, until the row is full |
| `stack_damage` | Percent (0 to 100) of its `damage` and `part_damage` that each one after the first does more, until the row is full |
| `stack_standing` | `yes`: a robot with little health left does not fall before the row is full, so that the next one can still hit it |
| `stun` | `yes`: a hit with a pause of more than 12 frames after it leaves the other robot stunned until the next one |
| `flash` | A frame, a strength (1 to 100), a length in frames and, if you like, a colour such as `C01020`: the picture blurs out from the fist, in that colour. Up to 16 lines |
| `impact` | A frame, a strength (1 to 100), a length in frames (5 to 60) and, if you like, a colour: black lightning with a glow of that colour bursts from the fist, the picture turns into an ink drawing for a moment, cracks and bends around the blow, and a deep boom goes with it. Up to 8 lines |
| `closeup` | The first and last frame and a size in percent (100 to 400): the picture closes in on the striker's face. It ends at once when an `impact` starts |
| `hush` | The first and last frame: the fight sounds dull and far away, with a crackle over it. An `impact` ends it |
| `dark` | A frame, how dark in percent and a length in frames: the picture goes black at once, only bright spots stay lit, and comes back. Up to 8 lines |
| `slow` | A frame, a speed in percent (5 to 100) and a length in frames (1 to 60): the whole fight slows down. Up to 8 lines |
| `effect` | A frame, one of the game's effects and a spot on the robot that was hit. 13 and 15 are sparks, 17 and 18 small electric arcs, 19 a big one; 2 to 4 are spots on the body, 13 and 21 the arms. Up to 32 lines |

`flash`, `impact`, `closeup`, `hush`, `dark`, `slow` and `effect` only show if the last hit before them landed.
Players can turn the bright frames of `impact` down with Settings > Graphics >
Reduce flashes.

`damage`, `part_damage`, `reach`, `limb` and `length` can list one value per hit; the last one
counts for the hits after it. Hits before the last only make the
other robot flinch or stagger for a moment, so the next one still lands.

## Trying a move quickly

Start the game with `--realsteel_try_moves="MY MOVE"` and every one of the
game's robots has it, on all four buttons. Give up to four names with commas
between them. **Local Multiplayer** with the second pad left alone is a good
punch bag. Saves aren't touched.

## animation.txt

For writing your own exporter. Plain text:

```
move animation 1
bones root koshi mune ...
<x y z> <x y z w> <x y z w> ...      one line per frame
```

Each line has the place of `root`, then one rotation (a quaternion) per bone in
the order of the `bones` line, each relative to its parent. +X is the robot's
left, +Y **down**, and it faces -Z. All 21 bones have to be there; their names,
parents and lengths are the table at the top of
[move_rig.py](../tools/mods/move_rig.py).
