# Achievements for your mod

Any mod (a robot, a move or an arena) can bring achievements of its own. Put a
text file called `achievements.txt` into the mod's folder:

```
[Overtime]
description = Achieve a stack of 4 consecutive black flashes.
stack = 4

[Deep Trouble]
description = Win 10 fights as ANGLER.
win = 10
with = ANGLER
```

Each `[Title]` starts an achievement. They are listed under **Achievements** in
the main menu, after the game's own, and pop up when they are unlocked. They
are worth no G and are kept apart from the game's save. Nothing has to be
built: change the file, start the game again.

## What has to be done

Every achievement has a `description` (up to 96 letters) and exactly one of
these three:

| Line | Unlocks when the player has |
| --- | --- |
| `win = 10` | won 10 fights |
| `land = 50` | landed a mod's move 50 times (its first hit, not blocked) |
| `stack = 4` | landed a move that stacks 4 times in a row (see [moves.md](moves.md)) |

Counts go on from fight to fight and are kept when the game is closed. The list
shows them, for example 7/10.

## Only in some fights

These lines narrow it down. All that are given have to fit:

| Line | Means |
| --- | --- |
| `with = ANGLER` | the player's robot |
| `against = ZEUS` | the other robot |
| `arena = THE OLD ZOO` | where: a mod's arena by its name |
| `mode = league` | `league`, `local` (multiplayer on one device) or `online` |
| `move = BLACK FLASH` | with `land` and `stack`: which move. Without it, the move in the same folder |
| `one_fight = yes` | with `land` and `stack`: all of them in a single fight |
| `finish = knockout` | with `win`: `knockout`, or `points` for a win by the judges |
| `within = 60` | with `win`: in this many seconds of fighting |
| `health = 50` | with `win`: with at least this much health left, in percent |
| `hidden = yes` | the description is not shown until it is unlocked |

- Names are written as the game shows them, in capitals or not. `this` stands
  for the mod in the same folder: `with = this`.
- A robot from the player's garage goes by the mod its **body** is from.
- In local multiplayer player 1's fights count, online each player's own.
- Titles can have up to 32 letters, a mod up to 50 achievements.
- What is unlocked goes by the mod's name and the title. Changing either makes
  it a new achievement.
- If something in the file is wrong, the game says what when it starts. The
  rest of the mod still works.
