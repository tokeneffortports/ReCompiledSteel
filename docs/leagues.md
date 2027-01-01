# Make your own league

A league is a ladder of four opponents in single player, the last one is the
boss. It appears under **Match Modes → Downloaded Stages**. All it takes is a
folder in `mods` with one text file, `league.txt` (the NEW BLOOD LEAGUE in the
mods download is a finished example):

```
name = DOCKSIDE LEAGUE
author = you
id = 3
arena = THE OLD ZOO
prize = 80000

opponent = SCRAPBOT
opponent = QUILLBACK
opponent = ANGLER, 120
opponent = ZEUS, 150
```

| Line | Means |
| --- | --- |
| `name` | up to 31 letters, shown in the menu |
| `opponent` | exactly four of them, the first fight first, the boss last |
| `id` | its place, 1 to 6 (see below) |
| `arena` | `underworld` (default), `wrb`, or the name of an arena mod |
| `prize` | the money for beating the boss (default 60000). The others pay five sixths of it, a repeated win a fifth |
| `author`, `version` | shown on the Mods page |

## Opponents

- Names are the ones shown in character select or in the game's own leagues.
  It can be a robot of the game, of an add-on, or a mod with `fighter = yes`
  (see [modding.md](modding.md)).
- The number after the comma is the strength in percent, 25 to 400. Without
  one it is 100. The battle rating goes with its square: 200 makes it four
  times as high. Below 100, health, power, attack and defense are that much of
  what the robot normally has. Above it, its speeds and recoveries go up as
  well, and the four large figures become more even: a slow robot gets
  quicker instead of impossible to hurt.
- If a robot is not installed, the league is left out and the game says which
  one is missing. So say in your readme which mods it needs, and which add-ons.
- If an arena mod is missing, the fights are in the Underworld.

## The six places

The game has room for nine downloaded stages. The official add-ons use the
first three, so there are **six places for mods** (`id` 1 to 6). Imported
fighters can bring leagues too, on places 1 and 2.

- Two leagues that ask for the same place: the first one (alphabetically) gets
  it, the other a free one. That does no harm, leagues are not used online.
- How far the player has come is saved per place. When another league takes a
  place over, it starts from the bottom.
- If all six are taken, switch one off on the Mods page.

## Together with achievements

Put an `achievements.txt` into the same folder (see
[achievements.md](achievements.md)):

```
[King of the Docks]
description = Beat ZEUS in a league fight.
win = 1
against = ZEUS
mode = league
```
