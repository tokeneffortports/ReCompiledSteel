"""The example moves that come with the game, made with move_rig.py.

  python showcase_moves.py <mods folder> [NAME]     writes <mods folder>/<move>/

Times are frames, 30 a second. See docs/moves.md.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from move_rig import ANKLE, GUARD, Move, at, write_animation  # noqa: E402

FOOT_L, FOOT_R = GUARD['foot_l'], GUARD['foot_r']


def save(folder, name, move, text):
    path = os.path.join(folder, name)
    os.makedirs(path, exist_ok=True)
    write_animation(os.path.join(path, 'animation.txt'), [move.pose(f) for f in range(move.frames)],
                    'made with tools/mods/showcase_moves.py')
    with open(os.path.join(path, 'move.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write(text)
    print('wrote', path)


def dodge_this(folder):
    """Bends right back under a punch, arms wheeling, then whips up into an uppercut."""
    m = Move(84)
    # a small dip forward first: the bend back reads better after it
    m.key(6, pelvis=(-14, 12, 0), chest=(-10, 22, 0), head=(0, 18, 0), hips=(0, 11.9, 0.3))
    # knees forward, back almost level with the floor, arms thrown wide
    m.key(17, hips=(0, 8.6, 1.4), pelvis=(0, -42, 0), chest=(0, -78, 0), head=(0, -58, 0),
          fist_l=(8.2, 1.6, -0.8), fist_r=(-8.2, 1.6, -0.8), elbow_l=(0.6, -0.4, -0.8), elbow_r=(-0.6, -0.4, -0.8),
          foot_l=(2.6, ANKLE, 1.9, 14, 0), foot_r=(-2.6, ANKLE, -0.6, -26, 0))
    # the arms wheel round while he hangs there
    m.key(25, 'line', hips=(0, 8.1, 1.7), pelvis=(0, -46, 0), chest=(4, -86, 0), head=(0, -62, 0),
          fist_l=(6.6, -3.6, -2.6), fist_r=(-7.0, 5.2, -1.6))
    m.key(33, 'line', hips=(0, 8.4, 1.6), pelvis=(-4, -44, 0), chest=(-4, -82, 0), head=(0, -56, 0),
          fist_l=(7.0, 4.6, -1.4), fist_r=(-6.2, -4.4, -2.0), travel=(0.5,))
    # whips forward and low, right fist by the hip
    m.key(41, hips=(0, 8.9, 1.6), pelvis=(-34, 26, 0), chest=(-52, 34, -8), head=(-6, 8, 0),
          fist_l=(3.6, 1.2, 3.6), fist_r=(-3.4, -5.6, 0.6), elbow_l=GUARD['elbow_l'], elbow_r=(-0.6, -0.4, -0.9),
          foot_l=(2.4, ANKLE, 3.0, 8, 0), foot_r=(-2.1, ANKLE, -2.2, -40, 10), travel=(4.0,))
    # and straight up through the chin
    m.key(46, 'fast', hips=(0.3, 12.6, 2.4), pelvis=(24, -4, 0), chest=(42, -10, 6), head=(6, -14, 0),
          fist_l=(4.6, -1.6, 0.6), fist_r=at(-0.6, 21.0, 7.6), elbow_r=(-0.3, -1.0, 0.5),
          foot_r=(-1.8, ANKLE + 0.7, -0.6, -8, 38), travel=(7.0,))
    m.key(51, 'slow', hips=(0.4, 13.4, 2.6), pelvis=(34, -10, 0), chest=(58, -20, 8), head=(10, -24, 0),
          fist_l=(5.0, -3.0, -0.4), fist_r=at(0.8, 27.4, 5.4),
          foot_l=(2.4, ANKLE + 0.5, 3.0, 8, 24), foot_r=(-1.8, ANKLE + 1.1, -0.2, 0, 52), travel=(7.6,))
    m.hold(60, 'fist_r', 'chest', 'pelvis', 'head', 'hips', 'fist_l', 'elbow_r')
    m.key(62, foot_l=(2.3, ANKLE, 2.6, 8, 0), foot_r=(-1.8, ANKLE, -0.8, -16, 20))
    m.guard(83)
    save(folder, 'dodge_this', m, """name = DODGE THIS
id = 200
description = Bend right back under the punch, then answer. No guard stops it: the only way out is to dodge.
base = 2702
hits = 46
length = 5
limb = right
damage = 340
energy = 380
knockdown = yes
turn = 38
dodge = 9 39
unblockable = yes
recover = 76
sound = 8 2000
sound = 18 2000
sound = 37 2000
sound = 43 502
sound = 46 606
shake = 46 40
""")


def black_flash(folder):
    """One deep body punch; the real force arrives a moment later."""
    m = Move(84)
    # winds up: weight back, right fist at the hip, left hand measuring
    m.key(12, hips=(-0.5, 10.6, -1.5), pelvis=(-50, 6, 0), chest=(-72, 10, 4), head=(-4, 10, 0),
          fist_l=at(1.4, 16.2, 6.4), fist_r=(-3.6, -4.2, -2.2), elbow_r=(-0.7, -0.2, -1.0), elbow_l=(0.6, -0.9, 0.2),
          foot_l=(2.2, ANKLE + 1.6, 2.6, 6, -14), foot_r=(-1.9, ANKLE, -2.4, -52, 0))
    m.key(17, 'slow', hips=(-0.6, 10.2, -1.8), pelvis=(-56, 6, 0), chest=(-80, 10, 5), travel=(0.4,))
    # steps in and drives it into the body
    m.key(23, 'fast', hips=(0.4, 9.7, 2.4), pelvis=(26, 14, 0), chest=(48, 20, 0), head=(4, 6, 0),
          fist_l=(4.2, -1.8, -0.6), elbow_l=(0.8, -0.5, -0.8), fist_r=at(0.2, 13.8, 12.6), elbow_r=(-0.8, -0.6, 0.0),
          foot_l=(2.4, ANKLE, 4.6, 6, 0), foot_r=(-1.8, ANKLE + 0.6, -2.2, -14, 34), travel=(4.6,))
    # nothing moves: the fist stays in
    m.key(35, 'line', hips=(0.4, 9.6, 2.6), pelvis=(28, 14, 0), chest=(51, 21, 0), head=(4, 4, 0), fist_r=at(0.2, 13.9, 12.8),
          foot_r=(-1.8, ANKLE + 0.6, -2.2, -14, 34), foot_l=(2.4, ANKLE, 4.6, 6, 0), travel=(4.8,))
    # the second blow goes through him: a short jolt of the whole body
    m.key(38, 'fast', hips=(0.4, 9.2, 3.5), pelvis=(34, 17, 0), chest=(62, 25, 0), head=(4, 0, 0), fist_r=at(0.4, 14.4, 14.6), travel=(6.0,))
    m.key(42, 'slow', hips=(0.4, 9.5, 2.9), pelvis=(29, 14, 0), chest=(53, 20, 0), fist_r=at(0.2, 14.0, 13.2))
    m.key(54, 'line', hips=(0.4, 9.7, 2.7), pelvis=(28, 13, 0), chest=(50, 18, 0), head=(4, 4, 0), fist_r=at(0.2, 13.9, 12.9),
          foot_r=(-1.8, ANKLE + 0.6, -1.8, -14, 34), foot_l=(2.4, ANKLE, 4.2, 6, 0))
    m.guard(83)
    save(folder, 'black_flash', m, """name = BLACK FLASH
id = 337
description = One punch, two impacts. If the fist lands, the real force arrives a moment later.
base = 2702
hits = 23 38
length = 4 5
limb = right
damage = 50 220
reach = 13 40
energy = 380
knockdown = yes
turn = 16
recover = 76
sound = 4 2000
sound = 19 501
sound = 23 606
sound = 37 500
sound = 38 606
shake = 23 14
shake = 38 90
first_must_land = yes
hit_stamina = 120
miss_stamina = 1
stack = 5 5
stack_speed = 160
stack_stamina = 20
stack_damage = 18
stack_standing = yes
stack_risk = yes
impact = 23 100 26 FF1020
effect = 23 17 3
effect = 23 18 2
effect = 25 17 4
slow = 31 20 24
hush = 27 38
closeup = 29 38 320
impact = 38 85 30 FF1020
effect = 38 19 3
effect = 38 19 4
effect = 38 15 2
effect = 38 15 3
effect = 38 15 4
effect = 40 19 2
effect = 40 18 3
effect = 40 15 13
effect = 40 15 21
effect = 43 19 13
effect = 43 19 21
effect = 43 15 3
effect = 47 17 3
effect = 47 17 4
effect = 47 15 4
effect = 51 18 2
effect = 51 15 3
effect = 39 13 9
effect = 39 13 17
effect = 39 15 12
effect = 39 15 20
effect = 41 19 4
effect = 41 15 10
effect = 41 15 18
effect = 42 13 11
effect = 42 13 19
effect = 45 15 2
effect = 45 19 3
effect = 49 15 13
""")


def five_point_core_exploder(folder):
    """Five quick palm strikes, a bow of the head, then the open hand that finishes it."""
    m = Move(122)
    m.key(9, hips=(0, 11.2, 0.4), pelvis=(-20, 6, 0), chest=(-34, 8, 0), head=(0, 6, 0),
          fist_l=(2.6, 0.8, 4.6), fist_r=(-2.6, -0.4, 1.2), elbow_l=(0.8, -0.8, 0), elbow_r=(-0.8, -0.8, -0.5),
          foot_l=(2.4, ANKLE, 3.6, 6, 0), foot_r=(-2.1, ANKLE, -1.8, -40, 0), travel=(1.6,))
    # five points: left shoulder, right shoulder, ribs, ribs, heart
    points = [('r', 2.4, 17.6), ('l', -2.4, 17.6), ('r', 1.6, 14.4), ('l', -1.6, 14.4), ('r', 0.0, 16.2)]
    for i, (hand, side, up) in enumerate(points):
        f = (14, 21, 28, 35, 43)[i]
        sign = 1 if hand == 'r' else -1
        other = 'l' if hand == 'r' else 'r'
        back = 2.8 if other == 'l' else -2.8
        m.key(f, 'fast', **{
            'chest': (30 * sign, 12, 0), 'pelvis': (12 * sign, 7, 0), 'head': (0, 6, 0), 'hips': (0.2 * sign, 10.9, 1.6 + 0.2 * i),
            'fist_' + hand: at(side * 0.7, up, 13.0 + 0.2 * i), 'elbow_' + hand: (-0.8 * sign, -0.7, 0),
            'fist_' + other: (back, -0.2, 2.2), 'elbow_' + other: (0.8 * sign, -0.8, -0.4),
            'travel': (3.2 + i * 0.7,)})
    # rests on the last one for a beat
    m.key(50, 'line', chest=(32, 13, 0), pelvis=(13, 7, 0), fist_r=at(0.0, 16.2, 13.8), hips=(0.2, 10.9, 2.4))
    # straightens up, brings the feet together and lowers the hands
    m.key(61, hips=(0, 12.7, 0.8), pelvis=(0, 0, 0), chest=(0, -2, 0), head=(0, 0, 0),
          fist_l=(2.0, -5.2, 2.6), fist_r=(-2.0, -5.2, 2.6), elbow_l=(1.0, -0.5, -0.4), elbow_r=(-1.0, -0.5, -0.4),
          foot_l=(1.6, ANKLE, 1.4, 8, 0), foot_r=(-1.6, ANKLE, 0.2, -10, 0), travel=(6.4,))
    # a slow nod
    m.key(71, chest=(0, 12, 0), pelvis=(0, 4, 0), head=(0, 34, 0), hips=(0, 12.6, 0.6),
          fist_l=(1.2, -4.8, 3.2), fist_r=(-1.2, -4.8, 3.2), travel=(6.4,))
    m.key(78, 'line', chest=(-8, 13, 0), pelvis=(-4, 4, 0), head=(0, 35, 0), hips=(0, 12.5, 0.5), fist_r=(-2.0, -3.6, 2.4), fist_l=(1.2, -4.8, 3.2))
    # the open hand snaps out, and it lands
    m.key(82, 'fast', chest=(34, 0, 0), pelvis=(12, 0, 0), head=(0, -2, 0), hips=(0, 12.3, 1.0),
          fist_r=at(-0.6, 17.4, 12.6), elbow_r=(-0.7, -0.7, 0), fist_l=(2.6, -4.6, 1.6), travel=(9.4,),
          foot_l=(1.9, ANKLE, 3.4, 8, 0), foot_r=(-1.7, ANKLE, -1.6, -20, 20))
    m.key(97, 'slow', chest=(36, -1, 0), pelvis=(13, 0, 0), fist_r=at(-0.6, 17.7, 12.4), head=(0, -3, 0))
    m.hold(97, 'foot_l', 'foot_r', 'fist_l', 'hips', 'travel')
    m.guard(121)
    save(folder, 'five_point_core_exploder', m, """name = FIVE POINT CORE EXPLODER
id = 336
description = Land the first touch and four more follow. Bow, then finish it. Miss it and you are spent.
base = 2702
hits = 14 21 28 35 43 82
length = 3 3 3 3 3 4
limb = right left right left right right
damage = 40 30 30 30 40 420
reach = 12 12 12 12 12 22
energy = 450
knockdown = yes
turn = 36
recover = 113
sound = 4 2000
sound = 12 500
sound = 19 500
sound = 26 500
sound = 33 500
sound = 41 501
sound = 79 502
sound = 82 606
shake = 82 80
first_must_land = yes
stun = yes
miss_cost = 50
flash = 82 30 30
""")


MOVES = {'dodge_this': dodge_this, 'black_flash': black_flash,
         'five_point_core_exploder': five_point_core_exploder}

if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    for name, make in MOVES.items():
        if len(sys.argv) < 3 or sys.argv[2] == name:
            make(sys.argv[1])
