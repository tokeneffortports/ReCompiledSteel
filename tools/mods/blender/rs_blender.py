"""Real Steel robot parts in Blender, driven by script.

Run inside Blender (blender --background --python <script>), with this
folder on sys.path. A robot folder (tools/mods/make_mod.py --new) holds seven
OBJ parts in the game's part space: +X = the robot's left, +Y = DOWN, the
robot faces -Z, every face in a named group (one bone each).

load_part()  reads a part: one mesh object per OBJ group, coordinates exactly
             as in the file, under a display parent that turns the game's
             space upright in Blender (Z up, facing -Y).
save_part()  writes it back: the objects' own mesh coordinates (the display
             parent's turn is not applied), one `g` per object, UVs and
             normals, faces as in the mesh.
Edits must change mesh data (edit mode / bmesh), not object transforms.
"""
import math
import os

import bmesh
import bpy
from mathutils import Matrix

PARTS = ["body", "legs", "head", "arm_l", "arm_r", "fist_l", "fist_r"]

# Game part space -> Blender display: (x, y_down, z_back) -> (x, z_back?, ...)
# A +90 degree turn about X maps +Y (down) to +Z... we want down -> -Z and
# front (-Z) -> -Y, i.e. rotate -90 degrees about X: y -> -z? Checked below:
# R_x(+90): (x, y, z) -> (x, -z, y). Game down (+Y) -> Blender +Z (up) - wrong.
# R_x(-90): (x, y, z) -> (x, z, -y). Game down (+Y) -> -Z (down), game front
# (-Z) -> -Y (Blender front view looks along +Y at -Y faces). Correct.
DISPLAY = Matrix.Rotation(math.radians(-90.0), 4, "X")


def _parse_obj(path):
    verts, uvs, norms = [], [], []
    groups = {}  # name -> list of faces [(vi, ti, ni), ...]
    order = []
    current = None
    for line in open(path, encoding="utf-8", errors="replace"):
        parts = line.split()
        if not parts:
            continue
        tag = parts[0]
        if tag == "v":
            verts.append(tuple(float(x) for x in parts[1:4]))
        elif tag == "vt":
            uvs.append((float(parts[1]), float(parts[2])))
        elif tag == "vn":
            norms.append(tuple(float(x) for x in parts[1:4]))
        elif tag == "g":
            current = parts[1] if len(parts) > 1 else "default"
            if current not in groups:
                groups[current] = []
                order.append(current)
        elif tag == "f":
            if current is None:
                current = "default"
                groups[current] = []
                order.append(current)
            face = []
            for corner in parts[1:]:
                idx = corner.split("/")
                vi = int(idx[0])
                ti = int(idx[1]) if len(idx) > 1 and idx[1] else 0
                ni = int(idx[2]) if len(idx) > 2 and idx[2] else 0
                face.append((vi, ti, ni))
            groups[current].append(face)
    return verts, uvs, norms, groups, order


def load_part(folder, part, collection=None):
    """Imports <folder>/<part>.obj; returns the display parent (an empty)."""
    verts, uvs, norms, groups, order = _parse_obj(os.path.join(folder, part + ".obj"))
    coll = collection or bpy.context.scene.collection
    parent = bpy.data.objects.new("PART_" + part, None)
    parent.matrix_world = DISPLAY
    coll.objects.link(parent)
    for index, name in enumerate(order):
        faces = groups[name]
        bm = bmesh.new()
        uv_layer = bm.loops.layers.uv.new("UVMap")
        vmap = {}
        for face in faces:
            bverts = []
            for vi, _, _ in face:
                if vi not in vmap:
                    vmap[vi] = bm.verts.new(verts[vi - 1])
                bverts.append(vmap[vi])
            try:
                f = bm.faces.new(bverts)
            except ValueError:
                continue  # duplicate face
            for loop, (_, ti, _) in zip(f.loops, face):
                if ti:
                    loop[uv_layer].uv = uvs[ti - 1]
        mesh = bpy.data.meshes.new(part + ":" + name)
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new(part + ":" + name, mesh)
        obj["rs_group"] = name
        obj["rs_part"] = part
        obj["rs_order"] = index  # written back in the file's group order
        coll.objects.link(obj)
        obj.parent = parent
        obj.matrix_parent_inverse = Matrix.Identity(4)
    return parent


def load_robot(folder):
    """All seven parts plus the assembled reference (hidden), in a new scene."""
    for p in PARTS:
        load_part(folder, p)


def save_part(folder, part, header=""):
    """Writes the objects of `part` back to <folder>/<part>.obj (and keeps the
    mtl / usemtl lines the tools expect)."""
    objs = [o for o in bpy.data.objects if o.get("rs_part") == part and o.type == "MESH"]
    objs.sort(key=lambda o: (o.get("rs_order", 1 << 20), o.name))
    lines = ["# %s - part space: +x = robot's left, +y = DOWN, front = -z%s" % (part, header),
             "mtllib %s.mtl" % part, "usemtl %s" % part]
    v_lines, vt_lines, vn_lines, f_lines = [], [], [], []
    v_base = vt_base = vn_base = 0
    for obj in objs:
        mesh = obj.data
        mesh.calc_loop_triangles()
        uv = mesh.uv_layers.active.data if mesh.uv_layers.active else None
        for v in mesh.vertices:
            v_lines.append("v %.6f %.6f %.6f" % tuple(v.co))
        corner_normals = mesh.corner_normals
        f_lines.append("g " + obj.get("rs_group", obj.name))
        for poly in mesh.polygons:
            refs = []
            for li in poly.loop_indices:
                loop = mesh.loops[li]
                u = uv[li].uv if uv is not None else (0.0, 0.0)
                vt_lines.append("vt %.6f %.6f" % (u[0], u[1]))
                n = corner_normals[li].vector
                vn_lines.append("vn %.5f %.5f %.5f" % tuple(c + 0.0 for c in n))
                vt_base += 1
                vn_base += 1
                refs.append("%d/%d/%d" % (v_base + loop.vertex_index + 1, vt_base, vn_base))
            f_lines.append("f " + " ".join(refs))
        v_base += len(mesh.vertices)
    with open(os.path.join(folder, part + ".obj"), "w", encoding="utf-8", newline="\n") as out:
        out.write("\n".join(lines + v_lines + vt_lines + vn_lines + f_lines) + "\n")


def save_robot(folder):
    for p in PARTS:
        save_part(folder, p)


def clear_scene():
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    for mesh in list(bpy.data.meshes):
        bpy.data.meshes.remove(mesh)
