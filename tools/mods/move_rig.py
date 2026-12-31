"""A robot's skeleton and a small pose language for making moves by script
(plain Python + numpy; also works inside Blender).

Everything is in the game's units (a robot is about 21 tall, 10.6 = a metre),
seen from the robot: side (+ = its left), up, forward. A pose is a set of
named figures; Move.key(frame, ...) sets the ones that change, the rest stay
as they were, and frames in between are eased. Arms and legs are placed by
their wrists and ankles, elbows and knees follow.

  hips      (side, height, forward)     position of the pelvis, standing 12.5
  pelvis    (turn, lean, tilt)          degrees; turn + = to its left,
  chest     (turn, lean, tilt)          lean + = forward, tilt + = to its left
  head      (turn, lean, tilt)          all three measured against the room
  fist_l/r  (side, up, forward)         wrist, from the middle of the chest and
                                        turned with it; at(...) = in the room,
                                        from the spot the robot stands on
  elbow_l/r (side, up, forward)         where the elbow points, chest-wise
  foot_l/r  (side, up, forward, turn, heel)  the ankle in the room (2.35 =
                                        flat on the floor), heel + = heel up
  travel    how far the robot has moved forward: carries hips, feet and at()

write_animation() writes the animation.txt the game reads (docs/moves.md).
"""
import math

import numpy as np

# bone, parent, offset from the parent (in the parent's axes), own turn at
# rest (degrees about x, y, z, applied in that order)
BONES = [
    ('root', None, (0, 0, 0), (0, 0, 90)),
    ('koshi', 'root', (-0.602, 0, 0), (0, 0, 180)),
    ('mune', 'koshi', (3.745, 0, 0.201), (0, 0, 0)),
    ('kubi', 'mune', (3.907, 0, -0.092), (0, 0, 0)),
    ('atama', 'kubi', (0.238, 0, -0.195), (0, 0, 0)),
    ('l_sakotsu', 'mune', (2.008, 0.948, 0.461), (0, 0, 90)),
    ('l_ninoude', 'l_sakotsu', (2.907, 0, 0), (0, 0, 90)),
    ('l_kote', 'l_ninoude', (4.498, 0, 0.026), (0, 20, 0)),
    ('l_te', 'l_kote', (2.400, 0, 0), (0, 0, 0)),
    ('r_sakotsu', 'mune', (2.008, -0.948, 0.461), (0, 0, -90)),
    ('r_ninoude', 'r_sakotsu', (2.907, 0, 0), (0, 0, -90)),
    ('r_kote', 'r_ninoude', (4.498, 0, 0.026), (0, 20, 0)),
    ('r_te', 'r_kote', (2.400, 0, 0), (0, 0, 0)),
    ('l_momo', 'root', (0.408, -1.360, -0.235), (0, 0, 0)),
    ('l_sune', 'l_momo', (5.383, 0, 0.051), (0, 0, 0)),
    ('l_ashi', 'l_sune', (4.576, 0, 0.012), (0, 0, 0)),
    ('l_tsumasaki', 'l_ashi', (1.004, 0, -1.558), (0, 0, 0)),
    ('r_momo', 'root', (0.408, 1.360, -0.235), (0, 0, 0)),
    ('r_sune', 'r_momo', (5.383, 0, 0.051), (0, 0, 0)),
    ('r_ashi', 'r_sune', (4.576, 0, 0.012), (0, 0, 0)),
    ('r_tsumasaki', 'r_ashi', (1.004, 0, -1.558), (0, 0, 0)),
]
NAMES = [b[0] for b in BONES]
PARENT = {b[0]: b[1] for b in BONES}
OFFSET = {b[0]: np.array(b[2], float) for b in BONES}
STANDING = 12.53
ANKLE = 2.35


def axis_turn(axis, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    i, j = {'x': (1, 2), 'y': (2, 0), 'z': (0, 1)}[axis]
    m = np.eye(3)
    m[i, i] = m[j, j] = c
    m[j, i], m[i, j] = s, -s
    return m


def _rest():
    out = {}
    for name, parent, _, (rx, ry, rz) in BONES:
        r = axis_turn('z', rz) @ axis_turn('y', ry) @ axis_turn('x', rx)
        out[name] = r if parent is None else out[parent] @ r
    return out


REST = _rest()      # each bone's axes in the room when the robot stands straight


def room(v):
    """(side, up, forward) -> the game's axes (x = left, y = down, z = back)."""
    return np.array((v[0], -v[1], -v[2]), float)


def turned(turn, lean, tilt):
    """A body part's turn: first tilt, then lean, then turn about the vertical."""
    return axis_turn('y', -turn) @ axis_turn('x', lean) @ axis_turn('z', tilt)


def unit(v, fallback=(0.0, 0.0, 1.0)):
    n = np.linalg.norm(v)
    return v / n if n > 1e-9 else np.array(fallback, float)


def two_bones(start, end, first, second, point):
    """Middle joint of a limb from start to end that bends towards `point`."""
    way = end - start
    far = min(max(np.linalg.norm(way), abs(first - second) + 1e-3), (first + second) * 0.9995)
    d = unit(way)
    side = point - d * (point @ d)
    side = unit(side, unit(np.cross(d, (1.0, 0.3, 0.2))))
    along = (first * first - second * second + far * far) / (2 * far)
    return start + d * along + side * math.sqrt(max(0.0, first * first - along * along)), start + d * far


class At:
    """A place in the room (see fist_l)."""

    def __init__(self, side, up, forward):
        self.v = (side, up, forward)


at = At

GUARD = {
    'travel': (0.0,),
    'hips': (0.0, STANDING, 0.0), 'pelvis': (-22.0, 5.0, 0.0), 'chest': (-19.0, 9.0, 0.0), 'head': (-2.0, 18.0, 0.0),
    'fist_l': (3.9, 0.4, 3.9), 'fist_r': (-3.9, 0.4, 3.0),
    'elbow_l': (0.7, -1.0, 0.1), 'elbow_r': (-0.9, -1.0, 0.1),
    'foot_l': (2.2, ANKLE, 1.8, 7.0, 0.0), 'foot_r': (-1.9, ANKLE, -1.9, -48.0, 0.0),
}


class Move:
    """Key poses -> frames."""

    def __init__(self, frames):
        self.frames = frames
        self.keys = {name: [] for name in GUARD}   # name -> [(frame, value, ease)]
        self.now = dict(GUARD)
        self.key(0, **GUARD)

    def key(self, frame, ease='smooth', **pose):
        """ease: how the figures arrive here: smooth, fast (snaps in, for a
        strike), slow (creeps in), line (even speed)."""
        for name, value in pose.items():
            if name not in self.keys:
                raise SystemExit('no such figure: ' + name)
            value = value if isinstance(value, At) else tuple(np.atleast_1d(np.array(value, float)))
            self.keys[name] = [k for k in self.keys[name] if k[0] != frame] + [(frame, value, ease)]
            self.keys[name].sort(key=lambda k: k[0])

    def hold(self, frame, *names):
        """Keeps these figures (default all) as they are at their last key before `frame`."""
        for name in names or self.keys:
            before = [k for k in self.keys[name] if k[0] < frame]
            if before:
                self.key(frame, **{name: before[-1][1]})

    def guard(self, frame, travel=None):
        """Back in the guard the fight goes on from."""
        self.key(frame, **{k: v for k, v in GUARD.items() if k != 'travel'})
        if travel is not None:
            self.key(frame, travel=(travel,))

    # --- in between ---------------------------------------------------------
    def _value(self, name, frame, chest):
        keys = self.keys[name]

        def plain(k):
            v = k[1]
            if not isinstance(v, At):
                return np.array(v, float)
            r, middle, travel = chest(k[0])
            return self._chestwise(r, room(v.v) + np.array((0, 0, -travel)) - middle)
        if frame <= keys[0][0]:
            return plain(keys[0])
        if frame >= keys[-1][0]:
            return plain(keys[-1])
        i = next(i for i in range(len(keys) - 1) if keys[i][0] <= frame <= keys[i + 1][0])
        a, b = keys[i], keys[i + 1]
        va, vb = plain(a), plain(b)
        span = b[0] - a[0]
        t = (frame - a[0]) / span
        ease = b[2]
        if ease == 'line':
            return va + (vb - va) * t
        if ease == 'fast':
            return va + (vb - va) * t ** 2.2
        if ease == 'slow':
            return va + (vb - va) * (1 - (1 - t) ** 2.4)

        def slope(before, here, after, vh):   # no overshoot
            if before is None or after is None:
                return np.zeros_like(vh)
            s0 = (vh - plain(before)) / (here[0] - before[0])
            s1 = (plain(after) - vh) / (after[0] - here[0])
            m = np.where(s0 * s1 > 0, 2 * s0 * s1 / np.where(np.abs(s0 + s1) < 1e-12, 1, s0 + s1), 0)
            return m
        ma = slope(keys[i - 1] if i > 0 else None, a, b, va)
        mb = slope(a, b, keys[i + 2] if i + 2 < len(keys) else None, vb)
        h = t * t * (3 - 2 * t)
        return (va * (1 - h) + vb * h + span * ma * (t ** 3 - 2 * t ** 2 + t) + span * mb * (t ** 3 - t ** 2))

    @staticmethod
    def _chestwise(r, v):
        v = r.T @ v
        return np.array((v[0], -v[1], -v[2]))

    def pose(self, frame):
        """{bone: (axes in the room, position)} in the game's space."""
        def chest(f):
            travel = self._value('travel', f, None)[0]
            hips = room(self._value('hips', f, None)) + np.array((0, 0, -travel))
            pelvis = turned(*self._value('pelvis', f, None))
            top = turned(*self._value('chest', f, None))
            mid = pelvis @ np.eye(3)
            w = {'root': (pelvis @ REST['root'], hips)}
            r = w['root'][0]
            w['koshi'] = (_between(mid, top) @ REST['koshi'], hips + r @ OFFSET['koshi'])
            w['mune'] = (top @ REST['mune'], w['koshi'][1] + w['koshi'][0] @ OFFSET['mune'])
            return w, top, travel

        def chest_only(f):
            w, top, travel = chest(f)
            return top, w['mune'][1], travel
        w, top, travel = chest(frame)
        middle = w['mune'][1]
        head = turned(*self._value('head', frame, chest_only))
        w['kubi'] = (_between(top, head) @ REST['kubi'], middle + w['mune'][0] @ OFFSET['kubi'])
        w['atama'] = (head @ REST['atama'], w['kubi'][1] + w['kubi'][0] @ OFFSET['atama'])
        for s in 'lr':
            target = middle + top @ room(self._value('fist_' + s, frame, chest_only))
            bend = top @ room(self._value('elbow_' + s, frame, chest_only))
            joint = middle + w['mune'][0] @ OFFSET[s + '_sakotsu']
            # the collar bone gives a little towards the fist
            straight = top @ REST[s + '_sakotsu'][:, 0]
            want = unit(target - joint)
            reach = min(1.0, np.linalg.norm(target - joint) / 9.0)
            d = unit(straight + want * 0.45 * reach)
            collar = _swing(straight, d) @ top @ REST[s + '_sakotsu']
            w[s + '_sakotsu'] = (collar, joint)
            shoulder = joint + collar @ OFFSET[s + '_ninoude']
            elbow, wrist = two_bones(shoulder, target, 4.498, 2.4, bend)
            upper, fore = unit(elbow - shoulder), unit(wrist - elbow)
            hinge = np.cross(upper, fore)
            hinge = unit(hinge, unit(np.cross(upper, bend)))
            w[s + '_ninoude'] = (_axes(upper, hinge), shoulder)
            w[s + '_kote'] = (_axes(fore, hinge), elbow)
            w[s + '_te'] = (_axes(fore, hinge), wrist)
            foot = self._value('foot_' + s, frame, chest_only)
            ankle = room(foot[:3]) + np.array((0, 0, -travel))
            hip = w['root'][1] + w['root'][0] @ OFFSET[s + '_momo']
            yaw = axis_turn('y', -foot[3])
            ahead = unit(0.6 * (yaw @ np.array((0, 0, -1.0))) + 0.4 * (turned(*self._value('pelvis', frame, None)) @ np.array((0, 0, -1.0))))
            knee, ankle = two_bones(hip, ankle, 5.383, 4.576, ahead)
            upper, fore = unit(knee - hip), unit(ankle - knee)
            hinge = unit(-np.cross(upper, fore), unit(np.cross(ahead, upper)))
            w[s + '_momo'] = (_axes(upper, hinge), hip)
            w[s + '_sune'] = (_axes(fore, hinge), knee)
            f = yaw @ axis_turn('x', foot[4]) @ REST[s + '_ashi']
            w[s + '_ashi'] = (f, ankle)
            w[s + '_tsumasaki'] = (yaw @ axis_turn('x', max(0.0, foot[4] * 0.3)) @ REST[s + '_ashi'], ankle + f @ OFFSET[s + '_tsumasaki'])
        return w


def _axes(x, y):
    y = unit(y - x * (x @ y))
    return np.column_stack((x, y, np.cross(x, y)))


def _between(a, b):
    """Half way from one turn to the other."""
    q = to_quat(a.T @ b)
    half = np.array((q[0], q[1], q[2], q[3] + 1.0))
    return a @ from_quat(half / np.linalg.norm(half))


def _swing(a, b):
    """The shortest turn from direction a to direction b."""
    c = np.cross(a, b)
    q = np.array((*c, 1.0 + a @ b))
    return from_quat(q / np.linalg.norm(q))


def from_quat(q):
    x, y, z, w = q
    return np.array(((1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)),
                     (2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)),
                     (2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y))))


def to_quat(m):
    k = np.array(((m[0, 0] - m[1, 1] - m[2, 2], 0, 0, 0),
                  (m[0, 1] + m[1, 0], m[1, 1] - m[0, 0] - m[2, 2], 0, 0),
                  (m[0, 2] + m[2, 0], m[1, 2] + m[2, 1], m[2, 2] - m[0, 0] - m[1, 1], 0),
                  (m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1], m[0, 0] + m[1, 1] + m[2, 2])))
    values, vectors = np.linalg.eigh(k + np.tril(k, -1).T)
    q = vectors[:, -1]
    return q if q[3] >= 0 else -q


def write_animation(path, poses, note=''):
    """poses: one {bone: (axes in the room, position)} per frame, 30 a second."""
    lines = ['# ' + (note or 'made with move_rig.py'), 'move animation 1', 'bones ' + ' '.join(NAMES)]
    for w in poses:
        row = ['%.4f %.4f %.4f' % tuple(w['root'][1] + 0.0)]
        for name in NAMES:
            r = w[name][0] if PARENT[name] is None else w[PARENT[name]][0].T @ w[name][0]
            row.append('%.6f %.6f %.6f %.6f' % tuple(to_quat(r) + 0.0))
        lines.append(' '.join(row))
    with open(path, 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


def read_animation(path):
    """The reverse: [{bone: (axes in the room, position)}]."""
    names, poses = None, []
    for line in open(path, encoding='utf-8'):
        line = line.strip()
        if not line or line.startswith('#') or line == 'move animation 1':
            continue
        if line.startswith('bones '):
            names = line.split()[1:]
            continue
        v = [float(x) for x in line.split()]
        own = {n: from_quat(np.array(v[3 + 4 * i:7 + 4 * i])) for i, n in enumerate(names)}
        w = {}
        for n in NAMES:
            r = own.get(n, np.eye(3))
            if PARENT[n] is None:
                w[n] = (r, np.array(v[:3]))
            else:
                pr, pp = w[PARENT[n]]
                w[n] = (pr @ r, pp + pr @ OFFSET[n])
        poses.append(w)
    return poses
