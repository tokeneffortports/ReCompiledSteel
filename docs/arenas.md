# Arena mods

The game loads extra arenas for **local multiplayer** from the same **`mods`**
folder as robots (see [modding.md](modding.md)), one sub-folder per arena. It
turns them into game files itself when it starts. Players run no tools and
nothing of the game is changed.

```
mods\
  old_zoo\             <- the example that comes with the game
    arena.txt          name and settings
    arena.obj          the model
    arena.mtl          which picture each material uses
    *.png              the pictures
    logo.png           the sign on the versus screen, optional
```

## Playing in one

Choose **Local Multiplayer**, pick the robots, and press **RB** (ARENA CHANGE)
on the versus screen until the arena's sign shows.

- Mod arenas are only offered in local multiplayer. The career, online matches
  and the arena the game picks by itself never use them, and saves don't refer
  to them, so an arena can be added or deleted at any time.
- The game has room for **nine** extra arenas. Any that don't fit are named in
  a message. `id = 1` to `9` in `arena.txt` asks for a certain place, see
  [Ids](modding.md#ids).
- An arena that can't be loaded is left out, and a message at the bottom of the
  screen says why. The other arenas and the robots still load.
- An arena can bring achievements, see [achievements.md](achievements.md).
- To switch an arena off or remove it, use the
  [Mods page](modding.md#the-mods-page), or delete its folder.

## Making one in Blender

The quickest start is the example: `arenas/old_zoo/old_zoo.blend` in the
project's repository is the scene behind THE OLD ZOO, and
`tools/mods/blender/zoo_arena.py` is the script that made it.

1. **Work in metres, Z up**, with the fight at the origin and the ground the
   robots stand on at Z = 0. A robot is a little over 2 m tall. Put
   `scale = 10.6` in `arena.txt`: the game uses 10.6 units to a metre.
2. **Keep the middle clear.** The Old Zoo's open floor is 14 m in radius and
   nothing stands inside it. The cameras circle the fighters, so anything
   closer gets between them and the camera.
3. **Close the view.** Build something all the way round (walls, trees, a
   backdrop) and a sky dome over it. Nothing is drawn behind your model.
4. **Use one picture per material** (PNG). Pictures may repeat.
5. **Paint the light into the vertex colours.** The game puts no lights on the
   scenery: what you see is picture × vertex colour × `brightness`. Blender can
   do it for you: add a colour attribute, then bake *Diffuse* (direct and
   indirect, without colour) with *Color Attribute* as the target.
6. **Export** with *File → Export → Wavefront (.obj)* as `arena.obj`: Forward
   **-Z**, Up **Y**, and *Normals*, *UV Coordinates*, *Materials*, *Colors* and
   *Triangulated Mesh* ticked, Path Mode **Strip Path**. Put the PNG files in
   the same folder.
7. Write `arena.txt`, copy the folder into `mods` and start the game. After a
   change, just start it again: it notices.

Other 3D tools work too. The game reads plain OBJ files with `v x y z r g b`
vertex colours.

Good to know:

- **Faces have one side.** If a wall is missing, flip its normals. For
  something seen from both sides, like leaves, add the back faces as well.
- **Split big scenery into several objects** (walls, trees, rocks). There can
  be 600.
- **The floor can be an object of its own** (`floor = yes`). The robots'
  shadows and reflections then fall on it. It must be one object with one
  material, and the arena can have one.
- **The crowd can be placed by you**: an object with `people = yes` isn't
  drawn. The game puts a spectator at each of its vertices, with their feet
  there. Loose vertices are enough.
- **The robots sit down between rounds.** With `ring = none` the game puts a
  steel stool under each of them, for the breaks only. To use your own, model
  one at the middle of the arena, about 0.5 m high and 0.8 m wide, and give that
  object `seat = yes`. It isn't drawn there: the game moves it to the two
  corners.
- Only use models and pictures you made or are allowed to share.

## arena.txt

One `key = value` per line; `#` starts a comment. Everything is optional.

```
name = THE OLD ZOO
ring = none
scale = 10.6

[object fight_floor]
floor = yes

[object crowd]
people = yes

[material tree_green]
blend = cutout
brightness = 2.54
```

**The arena** (at the top, before any `[...]`):

| Key | Default | Meaning |
| --- | --- | --- |
| `name` | the folder's name | Shown on the sign: up to 32 plain letters, digits and signs |
| `ring` | `underworld` | `underworld` or `wrb`: that arena's ring stays (mat, posts, ropes). `none`: no ring, your own ground |
| `scale` | `1` | Multiplies the model. `10.6` for a model in metres |
| `move` | `0 0 0` | Shifts the model after scaling: three numbers in game units |
| `axes` | `y_up` | `game` if the model is already in the game's own axes |
| `texture_size` | `1024` | Larger pictures are shrunk to this (64 to 1024) |
| `seats` | `yes` | With `ring = none`: `no` leaves out the seats between rounds |
| `crowd` | `ringside` | The ring's own spectators: `all`, `ringside` or `none`. Ignored when the arena places its own |
| `crowd_light` | the ring's | Light on the crowd: red green blue, 0 to 1 |
| `crowd_brightness` | `1` | Brightens the spectators' clothes, for daylight arenas |

**`[object NAME]`** (the object's name in the model):

| Key | Meaning |
| --- | --- |
| `floor = yes` | This object is the fighting floor |
| `people = yes` | Its vertices are the spectators' places |
| `seat = yes` | With `ring = none`: what the robots sit on between rounds |

**`[material NAME]`** (the material's name in the model):

| Key | Default | Meaning |
| --- | --- | --- |
| `texture` | from `arena.mtl`, else `NAME.png` | The picture |
| `brightness` | `1` | Multiplies the colour. `1.27` shows a picture in its true colours; use twice that if your vertex colours hold half the light, as the example's do |
| `blend` | `none` | `cutout`: see-through where the picture's alpha is low (leaves, fences). `blend`: glass, smoke. `add`: glows |
| `shine` | `0` (floor `0.6`) | Highlights |
| `lit` | `0` | How much the ring's own lights add |
| `normal` | none | The floor only: a normal map |
| `reflect` | `0.2` | The floor only: how much it mirrors |

## The sign

Without a `logo.png` the game draws a steel sign with the arena's name. Your
own can be any PNG; it is fitted into 512×256, and its transparency is kept.

## Limits

| | |
| --- | --- |
| Size in memory | 13 MB, everything included |
| Pictures | PNG, 8 bits per channel, not interlaced, at most 4096×4096 |
| Spectators | 2000 |
| Objects | 600 |

The log (`logs` in the game folder) has a line with each arena's size. If one
is too big, use fewer or smaller pictures first (`texture_size = 512`), then
fewer faces. For comparison, The Old Zoo is 12.5 MB with 16 pictures and 650
spectators.

## If something looks wrong

| You see | Look at |
| --- | --- |
| A wall or the ground is missing | Its faces point the other way |
| Everything is too dark or too bright | `brightness`, then the vertex colours |
| Plain grey surfaces | The picture's file name: the log lists missing ones |
| Leaves with solid squares round them | `blend = cutout`, and a PNG with transparency |
| The robots float or sink | The ground must be at height 0 |
| The arena is tiny or huge | `scale` |
