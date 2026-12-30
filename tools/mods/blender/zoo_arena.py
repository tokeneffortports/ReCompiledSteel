"""The Old Zoo: the example arena, made from nothing (no pictures or models needed).

  blender -b --factory-startup -P zoo_arena.py -- <arena folder> [--fresh] [--samples 48]

Writes arena.obj, its textures, arena.txt and old_zoo.blend into the folder.
Units are metres with Z up; arena.txt scales them to the game's. The floor is
z = 0 and the fight takes place round the origin.
"""
import bpy, math, os, sys, time
import numpy as np

ARGS = sys.argv[sys.argv.index('--') + 1:]
OUT = os.path.abspath(ARGS[0]); FRESH = '--fresh' in ARGS
SAMPLES = int(ARGS[ARGS.index('--samples') + 1]) if '--samples' in ARGS else 48
os.makedirs(OUT, exist_ok=True)
RNG = np.random.default_rng(11)
TAU = 2 * math.pi
SCALE = 10.6                              # game units in a metre
SUN = np.array([-.62, -.52, .60]); SUN = SUN / np.linalg.norm(SUN)     # towards the sun
BRIGHT = 2.0                              # vertex colours hold half the light, so sunlit parts can go over 1


def log(*a): print('ZOO', *a, flush=True)


# --- textures ------------------------------------------------------------------
def noise(n, beta=2.0, seed=0, stretch=(1, 1), low=0):
    """Seamless cloudy noise, mean 0, about -1..1."""
    r = np.random.default_rng(seed); f = np.fft.fft2(r.standard_normal((n, n)))
    ky, kx = np.meshgrid(np.fft.fftfreq(n) * n * stretch[1], np.fft.fftfreq(n) * n * stretch[0], indexing='ij')
    k = np.hypot(kx, ky); k[0, 0] = 1; g = k ** (-beta / 2); g[0, 0] = 0; g[k < low] = 0
    v = np.fft.ifft2(f * g).real; return np.clip(v / (v.std() * 2.2), -1.6, 1.6)


def cells(n, count, seed, warp=0):
    """Seamless cracked-ground pattern: (distance to the nearest crack, cell number)."""
    r = np.random.default_rng(seed); p = r.random((count, 2)) * n
    y, x = np.mgrid[0:n, 0:n].astype(np.float32)
    if warp: x = x + noise(n, 2.4, seed + 1) * warp; y = y + noise(n, 2.4, seed + 2) * warp
    d1 = np.full((n, n), 1e9, np.float32); d2 = d1.copy(); who = np.zeros((n, n), np.int32)
    for i, (px, py) in enumerate(p):
        dx = np.abs(x - px) % n; dy = np.abs(y - py) % n
        d = np.hypot(np.minimum(dx, n - dx), np.minimum(dy, n - dy)); near = d < d1
        d2 = np.where(near, d1, np.minimum(d2, d)); d1 = np.where(near, d, d1); who[near] = i
    return d2 - d1, who


def mix(a, b, t): t = np.clip(t, 0, 1)[..., None]; return np.asarray(a, float) * (1 - t) + np.asarray(b, float) * t


def save_png(name, rgb, alpha=None):
    h, w = rgb.shape[:2]; px = np.ones((h, w, 4), np.float32); px[..., :3] = np.clip(rgb / 255., 0, 1)
    if alpha is not None: px[..., 3] = np.clip(alpha, 0, 1)
    im = bpy.data.images.new(name, w, h, alpha=alpha is not None); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'
    im.pixels.foreach_set(px[::-1].ravel()); im.filepath_raw = os.path.join(OUT, name + '.png'); im.file_format = 'PNG'; im.save(); bpy.data.images.remove(im)


def normal_map(height, strength):
    dx = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * strength; dy = (np.roll(height, -1, 0) - np.roll(height, 1, 0)) * strength
    n = np.stack([-dx, dy, np.ones_like(dx)], -1); n /= np.linalg.norm(n, axis=-1, keepdims=True); return n * 127.5 + 127.5


def make_textures():
    n = 1024
    # the floor: worn, cracked, sun-baked concrete with dried mud over it
    big, slab = cells(n, 13, 3, 26); small, _ = cells(n, 210, 9, 9); a, b, c = noise(n, 2.6, 1), noise(n, 1.6, 2), noise(n, .5, 4)
    tone = np.random.default_rng(5).random(13)[slab] - .5
    rgb = mix((134, 98, 72), (172, 140, 110), .5 + .45 * a + .3 * tone); rgb = mix(rgb, (112, 78, 56), np.clip(noise(n, 2.2, 8) - .25, 0, 1) * .7)
    rgb = rgb * (1 + .07 * b + .06 * c)[..., None]
    fine = np.clip(1 - small / 2.4, 0, 1) * np.clip(.35 + a * 1.1, 0, 1); deep = np.clip(1 - big / 4.5, 0, 1)
    rgb = rgb * (1 - .42 * fine)[..., None]; rgb = rgb * (1 - .66 * deep)[..., None]
    save_png('floor', rgb); save_png('floor_n', normal_map(-fine * 1.2 - deep * 3 + b * .35 + tone * .8, .9))
    # rock: beds of pale stone for the faces, weathered stone for the tops
    n = 512; s1, s2, r1 = noise(n, 1.9, 21, (5, 1)), noise(n, 1.3, 22, (9, 1)), noise(n, 1.5, 23)
    y = np.arange(n)[:, None] / n; beds = np.abs(((y * 5 + s1 * .22) % 1) - .5) * 2; seam = np.clip((beds - .86) / .14, 0, 1)
    rgb = mix((150, 134, 110), (203, 190, 166), .5 + .5 * s1 + .12 * r1) * (1 + .13 * s2 + .06 * noise(n, .4, 24))[..., None]
    save_png('rock_face', rgb * (1 - .5 * seam)[..., None])
    cr, _ = cells(n, 26, 31, 16); t = noise(n, 1.9, 32)
    rgb = mix((168, 153, 128), (208, 196, 172), .5 + .55 * t) * (1 + .1 * noise(n, .9, 33) + .05 * noise(n, .2, 34))[..., None]
    rgb = mix(rgb, (122, 116, 82), np.clip(noise(n, 2.2, 35) - .55, 0, 1)); save_png('rock_top', rgb * (1 - .4 * np.clip(1 - cr / 3., 0, 1))[..., None])
    # trodden earth, and grass with fallen leaves
    e = noise(n, 1.8, 41); rgb = mix((116, 86, 60), (160, 128, 94), .5 + .5 * e) * (1 + .12 * noise(n, .5, 42))[..., None]; save_png('earth', rgb)
    g = noise(n, 1.4, 51); rgb = mix((66, 78, 34), (128, 126, 62), .5 + .5 * g); rgb = mix(rgb, (134, 106, 72), np.clip(noise(n, 2.3, 52) - .1, 0, 1)) * (1 + .22 * noise(n, .1, 53, (2, 1)))[..., None]
    r = np.random.default_rng(54); leaf = [(190, 116, 40), (170, 84, 36), (206, 158, 62)]
    for _ in range(900):
        x, y = r.integers(0, n, 2); w = r.integers(1, 4); rgb[np.ix_(np.arange(y, y + w) % n, np.arange(x, x + w + 1) % n)] = np.array(leaf[r.integers(3)]) * r.uniform(.7, 1.1)
    save_png('grass', rgb)
    # wood: boards along v; bark; shingles
    k = 8; col = np.arange(n) * k // n; edge = np.abs((np.arange(n) * k / n) % 1 - .5) * 2; r = np.random.default_rng(61); shift = r.integers(0, n, k)
    grain = noise(n, 1.3, 62, (1, 14)); grain = np.stack([np.roll(grain[:, i], shift[col[i]]) for i in range(n)], 1)
    rgb = mix((104, 88, 72), (150, 132, 110), .5 + .5 * grain) * (r.uniform(.8, 1.12, k)[col])[None, :, None]; save_png('boards', rgb * (1 - .72 * np.clip((edge - .93) / .07, 0, 1))[None, :, None])
    b1 = noise(n, 1.2, 71, (1, 7)); rgb = mix((70, 56, 44), (138, 120, 98), .5 + .6 * b1) * (1 + .12 * noise(n, .4, 72))[..., None]; save_png('bark', rgb)
    b1 = noise(n, 1.4, 75, (1, 9)); rgb = mix((132, 118, 100), (196, 184, 162), .5 + .55 * b1) * (1 - .3 * np.clip(-noise(n, .9, 76, (1, 16)) - .5, 0, 1))[..., None]; save_png('dead_wood', rgb)
    rows, cols = 12, 14; yy, xx = np.mgrid[0:n, 0:n]; row = yy * rows // n; fx = xx * cols / n + (row % 2) * .5 + .22 * np.sin(row * 2.4); cc = np.floor(fx).astype(int) % cols
    r = np.random.default_rng(81); tone = r.uniform(.68, 1.12, (rows, cols))[row, cc]; drop = r.uniform(0, .16, (rows, cols))[row, cc]; fy = (yy * rows / n) % 1
    rgb = mix((92, 74, 58), (142, 120, 96), .5 + .5 * noise(n, 1.2, 82, (1, 8))) * (tone * (.62 + .45 * np.clip(fy * 3, 0, 1)))[..., None]
    rgb = rgb * (1 - .6 * ((np.abs(fx % 1 - .5) > .465) | (fy > 1 - drop * .5)))[..., None]; save_png('shingles', rgb)
    g = noise(n, 1.5, 85); rgb = mix((26, 36, 14), (92, 104, 40), .45 + .55 * g) * (1 + .3 * noise(n, .5, 86))[..., None]; save_png('undergrowth', rgb)
    # late afternoon sky, straight up at the top
    w, h = 1024, 512; v = np.linspace(0, 1, h)[:, None]; big = noise(1024, 3.4, 91, (1, 2.4), 2)[:h]; det = noise(1024, 2.5, 92, (1, 2.0), 5)[:h]
    rgb = mix(np.array((92, 138, 196)) * np.ones((h, w, 3)), (206, 214, 214), (v ** 1.7) * np.ones((h, w))); rgb = mix(rgb, (244, 224, 190), np.clip((v - .72) / .28, 0, 1) * .75 * np.ones((h, w)))
    cloud = np.clip((big + .45 * det - .05) * 1.15, 0, 1) ** 1.3 * np.clip(1.1 - v * .5, 0, 1); lit = np.clip(.62 + .4 * (big - np.roll(big, 14, 0)) * 5 + .25 * det, 0, 1)
    save_png('sky', mix(rgb, mix((176, 178, 186), (255, 246, 228), lit), cloud * .92))


# --- meshes --------------------------------------------------------------------
class Mesh:
    """Collects vertices and faces; faces carry their own texture coordinates."""
    def __init__(self): self.v, self.f, self.uv, self.m, self.light = [], [], [], [], {}
    def add(self, p): self.v.append(tuple(float(c) for c in p)); return len(self.v) - 1
    def face(self, ids, uvs, mat): self.f.append(tuple(ids)); self.uv.append([(float(u), float(w)) for u, w in uvs]); self.m.append(mat)

    def tube(self, points, radii, mat, sides=8, vscale=.5, caps=False, wobble=0.0):
        P = np.array(points, float); T = np.gradient(P, axis=0); T /= np.linalg.norm(T, axis=1, keepdims=True); up = np.array([0, 0, 1.]) if abs(T[0][2]) < .8 else np.array([1., 0, 0])
        rings, run = [], 0.0; around = max(1, round(TAU * radii[0] * vscale * 1.2))
        for i, (p, t, r) in enumerate(zip(P, T, radii)):
            if i: run += np.linalg.norm(P[i] - P[i - 1])
            a = np.cross(t, up); a /= np.linalg.norm(a) or 1; b = np.cross(t, a); up = -np.cross(t, a)
            rings.append(([self.add(p + (a * math.cos(q) + b * math.sin(q)) * r * (1 + wobble * RNG.uniform(-1, 1))) for q in np.arange(sides) * TAU / sides], run * vscale))
        for (r0, v0), (r1, v1) in zip(rings, rings[1:]):
            for j in range(sides):
                k = (j + 1) % sides; self.face((r0[j], r0[k], r1[k], r1[j]), [(j / sides * around, v0), ((j + 1) / sides * around, v0), ((j + 1) / sides * around, v1), (j / sides * around, v1)], mat)
        if caps:
            for ring, order in ((rings[0][0], -1), (rings[-1][0], 1)):
                c = [(.5 + .4 * math.cos(q), .5 + .4 * math.sin(q)) for q in np.arange(sides) * TAU / sides]; self.face(ring[::order], c[::order], mat)

    def box(self, centre, x, y, z, size, mat, uv=1.0):
        """x, y, z: directions; size: full lengths. Boards run along x."""
        c = np.array(centre, float); A = [np.array(a, float) * s / 2 for a, s in zip((x, y, z), size)]; sx, sy, sz = size; turned = np.dot(np.cross(A[0], A[1]), A[2]) < 0
        for u, w, n, su, sw in ((0, 1, 2, sx, sy), (1, 2, 0, sy, sz), (2, 0, 1, sz, sx)):
            for s in (1, -1):
                q = [(-1, -1), (1, -1), (1, 1), (-1, 1)]; q = q if (s > 0) != turned else q[::-1]
                ids = [self.add(c + A[u] * i + A[w] * j + A[n] * s) for i, j in q]
                self.face(ids, [((j * sw, i * su) if su >= sw else (i * su, j * sw)) for i, j in [((i + 1) / 2 * uv, (j + 1) / 2 * uv) for i, j in q]], mat)

    def build(self, name, mats, smooth=True):
        me = bpy.data.meshes.new(name); me.from_pydata(self.v, [], self.f); used = sorted(set(self.m)); at = {m: i for i, m in enumerate(used)}
        for m in used: me.materials.append(mats[m])
        layer = me.uv_layers.new(name='UVMap'); layer.data.foreach_set('uv', np.array([c for f in self.uv for c in f], np.float32).ravel())
        me.polygons.foreach_set('material_index', [at[m] for m in self.m]); me.polygons.foreach_set('use_smooth', [smooth] * len(self.f))
        col = me.color_attributes.new('Light', 'FLOAT_COLOR', 'POINT'); me.color_attributes.active_color = col
        me.update(); ob = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(ob); return ob


def material(name, picture=None, cut=False, colour=(.5, .5, .5), glow=False):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; b = nt.nodes['Principled BSDF']; b.inputs['Roughness'].default_value = 1; b.inputs['Specular IOR Level'].default_value = 0
    if picture:
        t = nt.nodes.new('ShaderNodeTexImage'); t.image = bpy.data.images.load(os.path.join(OUT, picture + '.png'), check_existing=True); nt.links.new(t.outputs['Color'], b.inputs['Base Color'])
        if cut: nt.links.new(t.outputs['Alpha'], b.inputs['Alpha'])
        if glow: nt.links.new(t.outputs['Color'], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 1
    else: b.inputs['Base Color'].default_value = (*colour, 1)
    return m


# --- tree pictures: real leafy trees, rendered once and used as cut-outs ---------
def leaf_cloud(centres, size, droop=0.0, seed=0):
    r = np.random.default_rng(seed); k = len(centres); n = r.standard_normal((k, 3)); n[:, 2] = np.abs(n[:, 2]) + .4; n /= np.linalg.norm(n, axis=1, keepdims=True)
    a = np.cross(n, r.standard_normal((k, 3))); a[:, 2] -= droop * 3; a /= np.linalg.norm(a, axis=1, keepdims=True); b = np.cross(n, a); b /= np.linalg.norm(b, axis=1, keepdims=True)
    s = size * r.uniform(.6, 1.3, (k, 1)); a, b = a * s, b * s * (.22 if droop else .5)
    V = np.stack([centres - a, centres + b, centres + a, centres - b], 1).reshape(-1, 3); return V, np.arange(4 * k).reshape(-1, 4)


def leaf_material(name, colours):
    m = bpy.data.materials.new(name); m.use_nodes = True; nt = m.node_tree; b = nt.nodes['Principled BSDF']; b.inputs['Roughness'].default_value = .8; b.inputs['Specular IOR Level'].default_value = .1
    i = nt.nodes.new('ShaderNodeNewGeometry'); ramp = nt.nodes.new('ShaderNodeValToRGB'); nt.links.new(i.outputs['Random Per Island'], ramp.inputs['Fac']); nt.links.new(ramp.outputs['Color'], b.inputs['Base Color'])
    e = ramp.color_ramp.elements; e[0].color = (*colours[0], 1); e[1].color = (*colours[-1], 1)
    for j, c in enumerate(colours[1:-1]): e.new((j + 1) / (len(colours) - 1)).color = (*c, 1)
    return m


def branches(r, base, direction, length, radius, depth, out, bend=.25, droop=0.0):
    pts = [np.array(base, float)]; d = np.array(direction, float); steps = 5
    for _ in range(steps): d = d + r.normal(0, bend, 3) * .5 + np.array([0, 0, -droop]); d /= np.linalg.norm(d); pts.append(pts[-1] + d * length / steps)
    out.append((pts, np.linspace(radius, radius * .55, steps + 1), depth))
    if depth:
        for _ in range(r.integers(3, 5)):
            at = r.integers(2, steps + 1); q = d + r.normal(0, .75, 3) + np.array([0, 0, .15]); q /= np.linalg.norm(q)
            branches(r, pts[at], q, length * r.uniform(.55, .78), radius * .5, depth - 1, out, bend, droop)


def render_picture(name, meshes, width, height, res):
    """meshes: [(vertices, faces, material)], seen from -y; bottom centre at the origin."""
    sc = bpy.data.scenes.new('picture'); bpy.context.window.scene = sc; sc.render.engine = 'CYCLES'; sc.cycles.samples = 40; sc.cycles.use_denoising = False; sc.render.film_transparent = True
    sc.render.resolution_x, sc.render.resolution_y = res; sc.view_settings.view_transform = 'Standard'; w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.62, .72, .9, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .75
    for v, f, m in meshes:
        me = bpy.data.meshes.new(name); me.from_pydata([tuple(p) for p in v], [], [tuple(int(i) for i in q) for q in f]); me.materials.append(m); sc.collection.objects.link(bpy.data.objects.new(name, me))
    s = bpy.data.lights.new('s', 'SUN'); s.energy = 3.4; s.color = (1, .9, .74); s.angle = .02; o = bpy.data.objects.new('s', s); sc.collection.objects.link(o); o.rotation_euler = (math.radians(48), 0, math.radians(-38))
    c = bpy.data.cameras.new('c'); c.type = 'ORTHO'; c.ortho_scale = max(width, height); o = bpy.data.objects.new('c', c); sc.collection.objects.link(o); o.location = (0, -60, height / 2); o.rotation_euler = (math.pi / 2, 0, 0); sc.camera = o
    path = os.path.join(OUT, name + '_raw.png'); sc.render.image_settings.file_format = 'PNG'; sc.render.image_settings.color_mode = 'RGBA'; sc.render.filepath = path; bpy.ops.render.render(write_still=True, scene=sc.name)
    im = bpy.data.images.load(path); im.colorspace_settings.name = 'Non-Color'; px = np.array(im.pixels[:], np.float32).reshape(res[1], res[0], 4)[::-1]; bpy.data.images.remove(im); os.remove(path)
    a = px[..., 3]; rgb = np.where(a[..., None] > .02, px[..., :3], 0); weight = (a > .3).astype(np.float32); col = rgb * weight[..., None]        # colour bled outwards, so edges don't go dark
    fill, w8 = col.copy(), weight.copy()
    for _ in range(24):
        s = sum(np.roll(fill, d, ax) for d in (1, -1) for ax in (0, 1)); t = sum(np.roll(w8, d, ax) for d in (1, -1) for ax in (0, 1)); new = (w8 == 0) & (t > 0)
        fill[new] = s[new] / t[new][:, None]; w8[new] = 1
    fill[w8 == 0] = col.sum((0, 1)) / max(weight.sum(), 1); save_png(name, fill * 255, np.clip((a - .15) * 1.5, 0, 1)); bpy.data.scenes.remove(sc)


def make_tree_pictures():
    wood = material('picture wood', colour=(.09, .07, .05)); green = leaf_material('green', [(.05, .10, .015), (.10, .17, .025), (.17, .22, .04)]); autumn = leaf_material('autumn', [(.30, .10, .015), (.42, .20, .03), (.28, .22, .04), (.16, .16, .03)])
    willow = leaf_material('willow', [(.13, .18, .03), (.22, .26, .05), (.30, .30, .08)])
    def tree(seed, height, spread, leaves, mat, size):
        r = np.random.default_rng(seed); br = []; branches(r, (0, 0, 0), (r.normal(0, .06), 0, 1), height * .42, height * .022, 3, br, .2); m = Mesh()
        for pts, rad, d in br: m.tube(pts, rad, 'w', 5)
        ends = np.array([p for pts, _, d in br if d <= 1 for p in pts[2:]]); ends[:, 0] *= spread; c = ends[r.integers(0, len(ends), leaves)] + r.normal(0, .055 * height, (leaves, 3)); c = c[c[:, 2] > height * .16]
        v, f = leaf_cloud(c, size, 0, seed); w = np.array(m.v); w[:, 0] *= 1; return [(w, m.f, wood), (v, f, mat)], max(np.abs(c[:, 0]).max() * 2.04, 1), c[:, 2].max() * 1.02
    for name, seed, mat in (('tree_green', 5, green), ('tree_oak', 8, green), ('tree_autumn', 12, autumn)):
        meshes, w, h = tree(seed, 12, 1.15, 26000, mat, .13); side = max(w, h); render_picture(name, meshes, side, side, (512, 512)); log(name, 'w %.1f h %.1f' % (w, h))
    # a willow: curtains of thin hanging twigs
    r = np.random.default_rng(3); m = Mesh(); br = []; branches(r, (0, 0, 0), (0, 0, 1), 5, .4, 1, br, .2)
    for pts, rad, d in br: m.tube(pts, rad, 'w', 6)
    pts = []
    for _ in range(420):
        q, rad = r.uniform(0, TAU), 4.6 * math.sqrt(r.random()); x, y = rad * math.cos(q), rad * math.sin(q); top = 9.6 * math.sqrt(max(.1, 1 - (rad / 6.2) ** 2)) + r.normal(0, .3); end = max(.4, top - r.uniform(3.5, 8.5)); k = int((top - end) * 11)
        t = np.linspace(0, 1, k); pts.append(np.stack([x * (1 + .16 * t) + r.normal(0, .04, k), y * (1 + .16 * t), top + (end - top) * t], 1))
    v, f = leaf_cloud(np.concatenate(pts), .16, 1.0, 4); render_picture('willow', [(m.v, m.f, wood), (v, f, willow)], 11, 11, (512, 512))


# --- the ground ------------------------------------------------------------------
def ring_noise(seed, waves):
    r = np.random.default_rng(seed); w = [(k, r.normal(0, 1) / k ** .55, r.uniform(0, TAU)) for k in range(2, waves)]; s = math.sqrt(sum(a * a for _, a, _ in w) / 2)
    return lambda q: sum(a * np.sin(k * q + p) for k, a, p in w) / s


FLOOR = 13.9
EDGES = [(15.3, .85, ring_noise(1, 26), ring_noise(11, 9)), (17.5, .95, ring_noise(2, 28), ring_noise(12, 9)), (19.9, .90, ring_noise(3, 30), ring_noise(13, 9)), (22.6, .75, ring_noise(4, 26), ring_noise(14, 9))]
GATE = math.radians(92); GATE_HALF = 2.7     # the way in, between the two pavilions
rough = ring_noise(6, 60); hills = ring_noise(7, 8)


def edge(i, q): return EDGES[i][0] + .55 * np.clip(EDGES[i][2](q), -2, 2)
def gate(r, q): d = np.abs((q - GATE + math.pi) % TAU - math.pi) * r; return np.clip((GATE_HALF + 1.2 - d) / 1.2, 0, 1)


def ground(r, q):
    r, q = np.asarray(r, float), np.asarray(q, float); h = np.zeros(np.broadcast(r, q).shape)
    for i, (_, up, _, vary) in enumerate(EDGES):
        t = np.clip((r - edge(i, q)) / .34, 0, 1); h = h + up * (1 + .22 * np.clip(vary(q), -1.5, 1.5)) * t * t * (3 - 2 * t)
    lumps = .07 * np.sin(q * 41 + r * 2.1) * np.sin(r * 3.3 + q * 17) * np.clip((r - 15.5) / 2, 0, 1); far = np.clip((r - 24) / 22, 0, 1); h = h + lumps + far * (1.6 + 1.1 * hills(q))
    ramp = np.clip((r - 14.4) / 13, 0, 1) * 3.4 + far * 1.2; g = gate(r, q); return h * (1 - g) + ramp * g - .05 * (r < 14.2)


def at(r, q, z=None): return np.array([r * math.cos(q), r * math.sin(q), float(ground(r, q)) if z is None else z])


def build_floor():
    m = Mesh(); rad = np.array([0, 3, 6, 8.5, 10.5, 12, 13, FLOOR]); n = 96; ids = []
    for i, r in enumerate(rad):
        ids.append([m.add((r * math.cos(q) * w, r * math.sin(q) * w, 0)) for q in np.arange(n) * TAU / n for w in [1 + (.016 * float(rough(q)) if i == len(rad) - 1 else 0)]])
    uv = lambda k: (m.v[k][0] / 8.5, m.v[k][1] / 8.5)
    for i in range(len(rad) - 1):
        for j in range(n):
            f = (ids[i][j], ids[i + 1][j], ids[i + 1][(j + 1) % n], ids[i][(j + 1) % n]); f = f if i else f[1:3] + (f[0],); m.face(f, [uv(k) for k in f], 'floor')
    return m


def build_ground():
    m = Mesh(); rad = np.concatenate([np.arange(13.3, 24, .27), np.arange(24, 34, 1.1), np.array([36, 40, 46, 54, 64])]); n = 300; q = np.arange(n) * TAU / n
    H = ground(rad[:, None], q[None]); jr = RNG.uniform(-.07, .07, H.shape) * (rad[:, None] > 14.6) * (rad[:, None] < 24); X, Y = (rad[:, None] + jr) * np.cos(q), (rad[:, None] + jr) * np.sin(q)
    base = np.arange(H.size).reshape(H.shape); m.v = [tuple(p) for p in np.stack([X, Y, H], -1).reshape(-1, 3)]; patch = ring_noise(9, 22)
    for i in range(len(rad) - 1):
        for j in range(n):
            k = (j + 1) % n; f = (base[i, j], base[i + 1, j], base[i + 1, k], base[i, k]); slope = max(abs(H[i + 1, j] - H[i, j]), abs(H[i + 1, k] - H[i, k])) / (rad[i + 1] - rad[i]); r = rad[i]
            g = gate(r, q[j]) > .4; grassy = r > 23.4 + .8 * float(patch(q[j]))
            if slope > .8 and not g: ang = lambda jj: jj / n * 26; f_uv = [(ang(j), H[i, j] / 4), (ang(j), H[i + 1, j] / 4), (ang(j + 1), H[i + 1, k] / 4), (ang(j + 1), H[i, k] / 4)]; mat = 'rock_face'
            else:
                mat = 'earth' if g or (r < 15.8 and max(H[i, j], H[i + 1, j], H[i, k], H[i + 1, k]) < .1) else 'grass' if grassy else 'rock_top'; s = {'earth': 4., 'grass': 5., 'rock_top': 4.5}[mat]; f_uv = [(m.v[v][0] / s, m.v[v][1] / s) for v in f]
            m.face([int(v) for v in f], f_uv, mat)
    return m


# --- things on it ----------------------------------------------------------------
def boulder(m, p, size, seed, detail):
    import bmesh
    bm = bmesh.new(); bmesh.ops.create_icosphere(bm, subdivisions=detail, radius=1); r = np.random.default_rng(seed); V = np.array([v.co[:] for v in bm.verts]); D = r.standard_normal((9, 3)); D /= np.linalg.norm(D, axis=1, keepdims=True)
    for d, c in zip(D, r.uniform(.55, .85, 9)): t = V @ d; V = V - np.outer(np.clip(t - c, 0, None), d)        # flat faces, like split stone
    V = V * size + .05 * np.sin(V * 7 + seed) * np.mean(size); a = r.uniform(0, TAU); R = np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]]); V = V @ R.T + np.asarray(p); o = len(m.v); m.v += [tuple(v) for v in V]
    for f in bm.faces:
        i = [v.index for v in f.verts]; n = np.cross(V[i[1]] - V[i[0]], V[i[2]] - V[i[0]]); k = int(np.argmax(np.abs(n))); u = [[1, 2], [0, 2], [0, 1]][k]
        m.face([o + j for j in i], [(V[j][u[0]] / 2.6, V[j][u[1]] / 2.6) for j in i], 'rock_top' if k == 2 else 'rock_face')
    bm.free()


def build_rocks():
    m = Mesh(); r = np.random.default_rng(5); k = 0
    for _ in range(44):
        q = r.uniform(0, TAU); i = r.integers(0, 4); rad = float(edge(i, q)) + r.uniform(-.5, .3)
        if gate(rad, q) > 0: continue
        s = r.uniform(.45, 1.05) * (1.25 if i == 0 else 1); boulder(m, at(rad, q) + (0, 0, s * .12), (s * r.uniform(.9, 1.5), s, s * r.uniform(.5, .8)), 100 + k, 2); k += 1
    for side in (-1, 1):                    # two big ones either side of the way in
        q = GATE + side * .27; boulder(m, at(16.6, q) + (0, 0, .5), (1.9, 1.5, 1.6), 300 + side, 3)
    return m


def build_dead_trees():
    m = Mesh(); r = np.random.default_rng(31)
    def limb(p, d, length, rad, depth):
        d = np.array(d, float); d /= np.linalg.norm(d); n = 7 if depth == 3 else 5; pts = [np.array(p, float)]
        for _ in range(n): d = d + r.normal(0, .15, 3); d[2] = np.clip(d[2], -.10, .10) if depth == 3 else d[2] + (.02 if pts[-1][2] > .5 else .12); d /= np.linalg.norm(d); pts.append(pts[-1] + d * length / n)
        m.tube(pts, np.linspace(rad, rad * (.45 if depth else .15), n + 1), 'dead_wood', 9 if depth == 3 else 6 if depth else 4, .45, caps=depth == 3, wobble=.07)
        if depth:
            for _ in range(5 if depth == 3 else 3):
                j = r.integers(2, n + 1); e = d + r.normal(0, .7, 3) + np.array([0, 0, .55]); limb(pts[j], e, length * r.uniform(.35, .6), rad * .45, depth - 1)
    for q, rad, turn, length, thick in ((math.radians(-52), 14.3, 1.72, 6.2, .42), (math.radians(196), 14.4, -1.70, 6.8, .46), (math.radians(20), 18.2, 1.75, 5.0, .34)):
        p = at(rad, q) + (0, 0, thick * .75); a = q + turn; limb(p, (math.cos(a), math.sin(a), .04), length, thick, 3)
    return m


def build_seat():
    """What a robot sits on between rounds: a sawn stump. Modelled at the middle; the
    game puts one in each robot's corner and shows them only during the breaks."""
    m = Mesh(); n = 18; r = np.random.default_rng(77); q = np.arange(n) * TAU / n; lobes = 1 + .05 * np.sin(q * 5 + .6) + r.normal(0, .018, n); rings = []
    for z, rad in ((0, .56), (.05, .49), (.14, .435), (.30, .41), (.455, .405), (.49, .385)):
        rings.append([m.add((rad * k * math.cos(a), rad * k * math.sin(a), z)) for a, k in zip(q, 1 + (lobes - 1) * (2.6 if z < .1 else 1))])
    for i, (a, b) in enumerate(zip(rings, rings[1:])):
        for j in range(n): k = (j + 1) % n; m.face((a[j], a[k], b[k], b[j]), [(j / n * 2, i * .16), ((j + 1) / n * 2, i * .16), ((j + 1) / n * 2, i * .16 + .16), (j / n * 2, i * .16 + .16)], 'bark')
    mid = m.add((0, 0, .492))
    for j in range(n): k = (j + 1) % n; m.face((rings[-1][j], rings[-1][k], mid), [(.5 + .3 * math.cos(q[j]), .5 + .3 * math.sin(q[j])), (.5 + .3 * math.cos(q[k]), .5 + .3 * math.sin(q[k])), (.5, .5)], 'dead_wood')
    return m


def build_pavilion(m, q, r, R, floor_z, face):
    c = at(r, q, floor_z); n = 28; prof = [(1.16, 2.75), (1.0, 3.15), (.78, 3.85), (.55, 4.75), (.33, 5.75), (.14, 6.75), (.0, 7.2)]; rings = []       # a swooping roof
    for i, (k, z) in enumerate(prof[:-1]):
        rings.append([m.add(c + (R * k * math.cos(a), R * k * math.sin(a), z * R / 5 + (.16 * math.sin(a * 5 + 1) if i == 0 else 0))) for a in np.arange(n) * TAU / n])
    tip = m.add(c + (0, 0, prof[-1][1] * R / 5)); run = 0
    for i in range(len(rings) - 1):
        step = math.hypot(prof[i][0] - prof[i + 1][0], (prof[i + 1][1] - prof[i][1]) / 5) * R; v0, v1 = run / 2.6, (run + step) / 2.6; run += step; w = 9
        for j in range(n):
            k = (j + 1) % n; m.face((rings[i][j], rings[i][k], rings[i + 1][k], rings[i + 1][j]), [(j / n * w, v0), ((j + 1) / n * w, v0), ((j + 1) / n * w, v1), (j / n * w, v1)], 'shingles')
    for j in range(n): m.face((rings[-1][j], rings[-1][(j + 1) % n], tip), [(j / n * 9, 0), ((j + 1) / n * 9, 0), ((j + .5) / n * 9, .3)], 'shingles')
    inner = [m.add(c + (0, 0, prof[2][1] * R / 5))]                                       # the underside
    for j in range(n): m.face((rings[0][(j + 1) % n], rings[0][j], inner[0]), [(0, 0), (.4, 0), (.2, 2)], 'boards')
    under = [m.add(c + (R * 1.02 * math.cos(a), R * 1.02 * math.sin(a), 0)) for a in np.arange(n) * TAU / n]; low = [m.add(np.array(m.v[k]) - (0, 0, 3.2)) for k in under]
    for j in range(n): k = (j + 1) % n; m.face((low[j], low[k], under[k], under[j]), [(j * .4, 0), (j * .4 + .4, 0), (j * .4 + .4, .8), (j * .4, .8)], 'rock_face')
    m.face(under, [(m.v[k][0] / 4, m.v[k][1] / 4) for k in under], 'boards')
    for j in range(12):                     # log posts, with a rail between them
        a = j * TAU / 12; p = c + (R * .96 * math.cos(a), R * .96 * math.sin(a), 0); m.tube([p, p + (0, 0, 3.1 * R / 5)], [.17, .15], 'bark', 7, .5)
        b = (j + 1) * TAU / 12; p2 = c + (R * .96 * math.cos(b), R * .96 * math.sin(b), 0)
        for z in (.55, 1.05): m.tube([p + (0, 0, z), p2 + (0, 0, z)], [.06, .06], 'bark', 5, .5)
    back = [j for j in range(n) if math.cos(j * TAU / n - face) < .1]                       # a rock wall behind, open towards the fight
    for j in back:
        a, b = j * TAU / n, (j + 1) * TAU / n; h = 2.6 * R / 5; ids = [m.add(c + (R * .7 * math.cos(t), R * .7 * math.sin(t), z)) for t, z in ((b, 0), (a, 0), (a, h), (b, h))]; m.face(ids, [(j * .35 + .35, 0), (j * .35, 0), (j * .35, .75), (j * .35 + .35, .75)], 'rock_face')


WALK = (math.radians(150), math.radians(318), 29.5, 2.2, 5.7)      # from, to, radius, width, height


def build_wood():
    m = Mesh(); a0, a1, R, W, Z = WALK; n = 64; Q = np.linspace(a0, a1, n); up = (0, 0, 1)
    for q0, q1 in zip(Q, Q[1:]):            # the raised walkway
        q = (q0 + q1) / 2; out = np.array([math.cos(q), math.sin(q), 0]); along = np.array([-math.sin(q), math.cos(q), 0]); L = R * (q1 - q0)
        m.box(out * R + (0, 0, Z - .08), out, along, up, (W, L * 1.004, .12), 'boards', .5)
        for s in (-1, 1): m.box(out * (R + s * (W / 2 - .1)) + (0, 0, Z - .33), along, out, up, (L * 1.004, .12, .34), 'boards', .5)
    for i, q in enumerate(Q[::3]):
        for s in (-1, 1):
            p = np.array([math.cos(q), math.sin(q), 0]) * (R + s * W / 2); z = float(ground(R + s * W / 2, q)); m.tube([p + (0, 0, z - .2), p + (0, 0, Z + 1.12)], [.13, .11], 'bark', 6, .5)
    for s in (-1, 1):
        for h in (.5, 1.05): m.tube([(math.cos(q) * (R + s * W / 2), math.sin(q) * (R + s * W / 2), Z + h) for q in Q[::2]], [.055] * len(Q[::2]), 'bark', 5, .5)
    r = np.random.default_rng(9); q = math.radians(-36)                                     # the log fence
    while q < math.radians(58):
        rad = 25.6 + .35 * math.sin(q * 9); p = at(rad, q); h = 2.5 + r.uniform(-.25, .3); t = r.uniform(.13, .17); lean = r.normal(0, .04, 2); m.tube([p - (0, 0, .2), p + (lean[0], lean[1], h - .22), p + (lean[0], lean[1], h)], [t, t * .95, t * .25], 'bark', 6, .5); q += 2.02 * t / rad
    a0, a1 = math.radians(-36), math.radians(58); m.tube([at(25.35 + .35 * math.sin(q * 9), q) + (0, 0, 1.7) for q in np.linspace(a0, a1, 30)], [.07] * 30, 'bark', 5, .5)
    build_pavilion(m, math.radians(122), 28.2, 5.4, 4.3, math.radians(122) + math.pi); build_pavilion(m, math.radians(68), 28.6, 4.5, 4.1, math.radians(68) + math.pi)
    # stone lintel and sign board over the way in
    c = at(23.4, GATE); side = np.array([-math.sin(GATE), math.cos(GATE), 0]); out = np.array([math.cos(GATE), math.sin(GATE), 0])
    for s in (-1, 1): p = c + side * s * 2.9; m.tube([p - (0, 0, .4), p + (0, 0, 4.7)], [.24, .2], 'bark', 9, .5)
    m.tube([c - side * 3.5 + (0, 0, 4.35), c + side * 3.5 + (0, 0, 4.35)], [.18, .18], 'bark', 8, .5, caps=True); m.box(c + (0, 0, 3.75), side, out, up, (4.2, .1, .75), 'boards', .5)
    return m


def build_tree_wall():
    """Trees that never come close: pictures standing up, each turned to the fight."""
    m = Mesh(); r = np.random.default_rng(55); light = []
    def stand(q, rad, size, mat, tone):
        p = at(rad, q) - (0, 0, .35); a = np.array([-math.sin(q), math.cos(q), 0]) * (-1 if r.random() < .5 else 1); face = np.array([-math.cos(q), -math.sin(q), 0]); ids = [m.add(p + a * i * size / 2 + np.array([0, 0, j * size])) for i, j in ((-1, 0), (1, 0), (1, 1), (-1, 1))]; uv = [(0, 0), (1, 0), (1, 1), (0, 1)]
        if np.dot(np.cross(np.subtract(m.v[ids[1]], m.v[ids[0]]), np.subtract(m.v[ids[2]], m.v[ids[0]])), face) < 0: ids, uv = ids[::-1], uv[::-1]
        m.face(ids, uv, mat); light.extend([tone] * 4)
    names = ('tree_green', 'tree_oak', 'tree_autumn'); n = 72; Q = np.arange(n + 1) * TAU / n; H = 6 + 1.2 * np.sin(Q * 9) + .8 * np.sin(Q * 23)
    low, top = [m.add(at(62.5, q) - (0, 0, .5)) for q in Q], [m.add(at(63, q) + (0, 0, h)) for q, h in zip(Q, H)]; light += [.55] * (n + 1) + [.8] * (n + 1)
    for j in range(n): m.face((low[j + 1], low[j], top[j], top[j + 1]), [(j + 1, 0), (j, 0), (j, 1.2), (j + 1, 1.2)], 'undergrowth')
    for rad, count, lo, hi, tone in ((60, 64, 15, 21, .66), (51, 54, 12, 17, .8), (43, 36, 9, 13, .95)):
        for j in range(count):
            q = (j + r.uniform(-.35, .35)) * TAU / count; near = abs((q - GATE + math.pi) % TAU - math.pi) < .07
            if near and rad < 50: continue
            stand(q, rad + r.uniform(-2, 2), r.uniform(lo, hi), names[r.choice(3, p=(.42, .36, .22))], tone * (.82 + .3 * max(0, -float(np.dot((math.cos(q), math.sin(q)), SUN[:2])))) * r.uniform(.92, 1.06))
    for deg, rad, size in ((-8, 36, 11), (52, 37, 12), (186, 38.5, 12), (247, 39, 11.5), (307, 38, 12), (156, 39, 10)): stand(math.radians(deg), rad, size, 'willow', 1.0)
    for deg, rad, size, k in ((-22, 34, 12, 1), (8, 33.5, 11, 2), (24, 35, 13, 0), (38, 34, 11.5, 1), (81, 37, 12, 0), (104, 38, 13, 2), (140, 36.5, 12, 1), (171, 37, 13, 2), (203, 36, 12, 0), (218, 37, 13.5, 1), (231, 36, 11.5, 2), (262, 36.5, 13, 0), (277, 37.5, 12, 1), (291, 36, 12.5, 2), (323, 35, 12, 0)): stand(math.radians(deg), rad, size, names[k], 1.0)
    return m, light


def build_sky():
    m = Mesh(); R = 150; el = np.radians([-6, 0, 6, 14, 24, 38, 56, 74]); n = 40; ids = [[m.add((R * math.cos(e) * math.cos(q), R * math.cos(e) * math.sin(q), R * math.sin(e))) for q in np.arange(n) * TAU / n] for e in el]; top = m.add((0, 0, R)); v = lambda e: max(0.004, min(.996, math.sin(max(e, 0)) ** .8))
    for i in range(len(el) - 1):
        for j in range(n): k = (j + 1) % n; m.face((ids[i][k], ids[i][j], ids[i + 1][j], ids[i + 1][k]), [((j + 1) / n * 2, v(el[i])), (j / n * 2, v(el[i])), (j / n * 2, v(el[i + 1])), ((j + 1) / n * 2, v(el[i + 1]))], 'sky')
    for j in range(n): m.face((ids[-1][(j + 1) % n], ids[-1][j], top), [((j + 1) / n * 2, v(el[-1])), (j / n * 2, v(el[-1])), ((j + .5) / n * 2, .996)], 'sky')
    return m


def crowd_places():
    """Where people stand: along the ledges and on the walkway."""
    r = np.random.default_rng(101); out = []
    for i, gap in ((0, .74), (1, .60), (2, .58), (3, .66)):
        q = 0.0
        while q < TAU:
            rad = float(edge(i, q)) + r.uniform(.75, 1.35); step = gap * r.uniform(.75, 1.5) / rad
            if gate(rad, q) == 0 and r.random() < (.62 if i == 0 else .93): out.append(at(rad, q))
            q += step
    a0, a1, R, W, Z = WALK; q = a0 + .03
    while q < a1 - .03: out.append(np.array([math.cos(q) * (R - .55), math.sin(q) * (R - .55), Z])); q += r.uniform(.75, 1.6) / R
    return out


# --- put together ------------------------------------------------------------------
def to_linear(c): c = np.clip(c, 0, 1); return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)


def set_light(ob, rgb):
    a = ob.data.color_attributes['Light']; k = len(ob.data.vertices); v = np.ones((k, 4), np.float32); v[:, :3] = to_linear(np.asarray(rgb, np.float32) / BRIGHT); a.data.foreach_set('color', v.ravel())


def clean_pictures():
    """Keeps only what a picture needs of the PNG files Blender writes."""
    import struct
    for name in os.listdir(OUT):
        if not name.endswith('.png'): continue
        p = os.path.join(OUT, name); d = open(p, 'rb').read(); out, i = d[:8], 8
        while i < len(d):
            n = struct.unpack('>I', d[i:i + 4])[0] + 12
            if d[i + 4:i + 8] not in (b'eXIf', b'oFFs', b'tEXt', b'iTXt', b'zTXt', b'tIME'): out += d[i:i + n]
            i += n
        if out != d: open(p, 'wb').write(out)


def save_clean(path):
    """Saves the scene without this computer's folders (Blender keeps the file
    browser's last ones inside every file)."""
    import re, zstandard
    bpy.ops.wm.save_as_mainfile(filepath=path, compress=False); d = open(path, 'rb').read()
    blank = lambda m: b'\0' * len(m.group(0))
    d = re.sub(rb'(?:[A-Za-z]:[\\/]+Users|/home|/Users)[\\/][\x20-\xff]*', blank, d)
    open(path, 'wb').write(zstandard.ZstdCompressor(level=9).compress(d))
    for old in (path + '1',):
        if os.path.isfile(old): os.remove(old)


def main():
    t0 = time.time(); bpy.ops.wm.read_factory_settings(use_empty=True); have = lambda n: os.path.isfile(os.path.join(OUT, n + '.png'))
    if FRESH or not have('undergrowth'): make_textures(); log('textures %.0fs' % (time.time() - t0))
    if FRESH or not have('willow'): make_tree_pictures(); log('tree pictures %.0fs' % (time.time() - t0))
    scene = bpy.context.scene; cut = ('tree_green', 'tree_oak', 'tree_autumn', 'willow')
    mats = {n: material(n, n, n in cut, glow=n == 'sky') for n in ('floor', 'rock_face', 'rock_top', 'earth', 'grass', 'boards', 'bark', 'dead_wood', 'shingles', 'undergrowth', 'sky') + cut}
    baked = [build_floor().build('fight_floor', mats), build_ground().build('ground', mats), build_rocks().build('rocks', mats), build_dead_trees().build('dead_trees', mats), build_wood().build('woodwork', mats, False)]
    wall, wl = build_tree_wall(); wall = wall.build('tree_wall', mats); sky = build_sky().build('sky', mats)
    seat = build_seat().build('seat', mats, False); seat.hide_render = True
    warm = np.array([1.06, 1.0, .88]); set_light(wall, np.outer(wl, warm) * 1.2); set_light(sky, np.ones((len(sky.data.vertices), 3)))
    places = crowd_places(); me = bpy.data.meshes.new('crowd'); me.from_pydata([tuple(p) for p in places], [], []); people = bpy.data.objects.new('crowd', me); scene.collection.objects.link(people); log(len(places), 'people; built %.0fs' % (time.time() - t0))
    # light: a low warm sun and a blue sky, kept in the vertex colours
    scene.render.engine = 'CYCLES'; scene.cycles.samples = SAMPLES; w = bpy.data.worlds.new('sky light'); scene.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .68, .92, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .55
    s = bpy.data.lights.new('sun', 'SUN'); s.energy = 3.6; s.color = (1, .86, .66); s.angle = .03; o = bpy.data.objects.new('sun', s); scene.collection.objects.link(o)
    import mathutils; o.rotation_euler = mathutils.Vector(SUN.tolist()).to_track_quat('Z', 'Y').to_euler(); sky.hide_render = True; people.hide_render = True
    b = scene.render.bake; b.target = 'VERTEX_COLORS'; b.use_clear = True
    for ob in baked + [seat]:
        seat.hide_render = ob is not seat     # it only comes out for the breaks: no shadow on the ground
        bpy.ops.object.select_all(action='DESELECT'); ob.select_set(True); bpy.context.view_layer.objects.active = ob; bpy.ops.object.bake(type='DIFFUSE', pass_filter={'DIRECT', 'INDIRECT'}, target='VERTEX_COLORS')
        a = ob.data.color_attributes['Light']; v = np.zeros(4 * len(ob.data.vertices), np.float32); a.data.foreach_get('color', v); L = v.reshape(-1, 4)[:, :3]; g = np.clip(L, 0, None) ** (1 / 2.2); log(ob.name, len(L), 'vertices, light', np.percentile(g, (5, 50, 95)).round(2)); set_light(ob, np.clip(np.maximum(g * 1.05 + .05, (.34, .36, .40)), 0, BRIGHT))
    log('light %.0fs' % (time.time() - t0)); sky.hide_render = False; people.hide_render = False
    bpy.ops.wm.obj_export(filepath=os.path.join(OUT, 'arena.obj'), export_colors=True, export_materials=True, export_triangulated_mesh=True, forward_axis='NEGATIVE_Z', up_axis='Y', path_mode='STRIP', export_normals=True)
    text = ['# The Old Zoo - an example arena', 'name = THE OLD ZOO', 'ring = none', 'crowd_light = 1.0 .84 .80', 'crowd_brightness = 2.0', 'texture_size = 1024', 'scale = %g' % SCALE, '', '[object fight_floor]', 'floor = yes', '', '[object crowd]', 'people = yes', '', '[object seat]', 'seat = yes', '', '[material floor]', 'normal = floor_n.png', 'brightness = .62', 'shine = .15', 'reflect = 0', '']
    for n in mats:
        if n in ('floor', 'sky'): continue
        text += ['[material %s]' % n, 'brightness = %g' % (BRIGHT * 1.27)] + (['blend = cutout'] if n in cut else []) + ['']
    text += ['[material sky]', 'brightness = %g' % (BRIGHT * 1.27), '']; open(os.path.join(OUT, 'arena.txt'), 'w').write('\n'.join(text))
    # a camera for a look inside Blender, then the scene itself for others to open
    c = bpy.data.cameras.new('camera'); c.lens = 24; o = bpy.data.objects.new('camera', c); scene.collection.objects.link(o); o.location = (-9, -10, 2.6); o.rotation_euler = (math.radians(86), 0, math.radians(-32)); scene.camera = o
    for i in bpy.data.images:
        if i.filepath: i.filepath = '//' + os.path.basename(i.filepath)
    clean_pictures(); save_clean(os.path.join(OUT, 'old_zoo.blend')); log('done %.0fs' % (time.time() - t0))


main()
