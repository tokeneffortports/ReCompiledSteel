"""Moves in Blender (docs/moves.md).

  blender --background --factory-startup --python rs_move.py -- <what> ...

  make <robot folder> <out.blend> [animation.txt]
      a scene to animate in: the robot on the game's skeleton, standing in its
      guard (or playing the animation), with handles for hands, elbows, feet,
      knees, hips, chest and head
  export <file.blend> <animation.txt>
      the scene's frames as the game reads them. In Blender, the scene's own
      text "export_move.py" does the same: open it and press Run Script
  preview <animation.txt> <out folder> <robot folder> [--every N] [--view side|front|hero]
      every Nth frame as a numbered PNG, without starting the game
"""
import math
import os
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..'))
import move_rig as rig  # noqa: E402
import rs_blender  # noqa: E402

# the bone that carries each group of a robot folder's parts
BONE = {
    'body': {'chest': 'mune', 'abdomen': 'koshi', 'hips': 'root'},
    'legs': {'thigh_l': 'l_momo', 'shin_l': 'l_sune', 'foot_l': 'l_ashi', 'toe_l': 'l_tsumasaki',
             'thigh_r': 'r_momo', 'shin_r': 'r_sune', 'foot_r': 'r_ashi', 'toe_r': 'r_tsumasaki'},
    'head': {'head': 'atama'},
    'arm_l': {'upper': 'l_ninoude', 'forearm': 'l_kote'}, 'arm_r': {'upper': 'r_ninoude', 'forearm': 'r_kote'},
    'fist_l': {'fist': 'l_te'}, 'fist_r': {'fist': 'r_te'},
}


def rest_places():
    """Joints of the straight robot, and the bones' axes the parts are built in."""
    place, axes = {}, {}
    for name, parent, offset, _ in rig.BONES:
        base = rig.REST[parent] if parent else None
        place[name] = Vector((0, 0, 0)) if parent is None else place[parent] + Vector(base @ rig.OFFSET[name])
        # the parts have straight arms: the forearm hangs as the upper arm does
        axes[name] = rig.REST[name[:2] + 'ninoude'] if name[2:] in ('kote', 'te') else rig.REST[name]
    for s in 'lr':
        place[s + '_te'] = place[s + '_kote'] + Vector(axes[s + '_kote'][:, 0] * 2.4)
    return place, axes


def part_places(place):
    zero = Vector((0, 0, 0))
    return {'body': zero, 'legs': zero, 'head': Vector((0, place['mune'][1], 0)),
            'arm_l': place['l_sakotsu'], 'arm_r': place['r_sakotsu'], 'fist_l': place['l_kote'], 'fist_r': place['r_kote']}


def load(folder):
    """[(object, bone, its place in the robot)], unparented."""
    place, _ = rest_places()
    at = part_places(place)
    out = []
    for part, groups in BONE.items():
        if not os.path.isfile(os.path.join(folder, part + '.obj')):
            continue
        for child in list(rs_blender.load_part(folder, part).children):
            child.parent = None
            bone = groups.get(child['rs_group'], next(iter(groups.values())))
            out.append((child, bone, Matrix.Translation(at[part])))
    return out


def matrix(axes, position):
    m = Matrix([list(r) for r in axes]).to_4x4()
    m.translation = Vector(position)
    return m


def preview(argv):
    animation, out, folder = (os.path.abspath(a) for a in argv[:3])
    every = int(argv[argv.index('--every') + 1]) if '--every' in argv else 3
    view = argv[argv.index('--view') + 1] if '--view' in argv else 'hero'
    rs_blender.clear_scene()
    poses = rig.read_animation(animation)
    place, axes = rest_places()
    objects = load(folder)
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.render.resolution_x, scene.render.resolution_y = 360, 330
    scene.render.film_transparent = False
    scene.display.shading.light = 'STUDIO'
    scene.display.shading.show_cavity = True
    scene.display.shading.color_type = 'OBJECT'
    colour = {'l': (0.9, 0.35, 0.2, 1), 'r': (0.2, 0.5, 0.9, 1)}
    for o, bone, _ in objects:
        o.color = colour.get(bone[0] if bone[1] == '_' else '', (0.75, 0.75, 0.72, 1))
    floor = bpy.data.objects.new('floor', bpy.data.meshes.new('floor'))
    floor.data.from_pydata([(-40, -40, 0), (40, -40, 0), (40, 40, 0), (-40, 40, 0)], [], [(0, 1, 2, 3)])
    floor.color = (0.3, 0.3, 0.3, 1)
    scene.collection.objects.link(floor)
    turn = {'front': 0.0, 'side': 90.0, 'hero': 50.0, 'back': 180.0}[view]
    cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam'))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = 34
    a = math.radians(turn)
    aim = Vector((0, -4, 12.5))
    away = Vector((math.sin(a), -math.cos(a), 0.16)).normalized()
    cam.location = aim + away * 90
    cam.rotation_euler = away.to_track_quat('Z', 'Y').to_euler()
    scene.collection.objects.link(cam)
    scene.camera = cam
    os.makedirs(out, exist_ok=True)
    for n, f in enumerate(range(0, len(poses), every)):
        for o, bone, own in objects:
            r, p = poses[f][bone]
            pose = matrix(r, p) @ matrix(axes[bone], place[bone]).inverted()
            o.matrix_world = rs_blender.DISPLAY @ pose @ own
        scene.render.filepath = os.path.join(out, '%03d.png' % n)
        bpy.ops.render.render(write_still=True)
    print('rendered', n + 1)


# --- the scene to animate in ---------------------------------------------------
# Bones of the armature stand where the game's do on a straight robot. What a
# bone is turned by from there is the same in both, whichever way its own axes
# lie, so the exporter needs no table of Blender's axes.
TAIL = {'root': (0, -2.2, 0), 'koshi': 'mune', 'mune': 'kubi', 'kubi': (0, -1.0, 0), 'atama': (0, -3.0, 0)}
for _s in 'lr':
    TAIL.update({_s + '_sakotsu': _s + '_ninoude', _s + '_ninoude': _s + '_kote', _s + '_kote': _s + '_te', _s + '_te': (0, 1.8, 0),
                 _s + '_momo': _s + '_sune', _s + '_sune': _s + '_ashi', _s + '_ashi': _s + '_tsumasaki', _s + '_tsumasaki': (0, 0, -1.2)})


def shown(v):
    return rs_blender.DISPLAY.to_3x3() @ Vector(v)


def set_pose(arm, bones, w, place, axes):
    """Puts the armature's bones as one frame of an animation has them."""
    to = rs_blender.DISPLAY
    for name in rig.NAMES:
        pose = matrix(*w[name]) @ matrix(axes[name], place[name]).inverted()
        arm.pose.bones[name].matrix = to @ pose @ to.inverted() @ bones[name].matrix_local
        bpy.context.view_layer.update()


EXPORT_TEXT = '''# Press Run Script (the triangle above): writes animation.txt next to this file.
import bpy, sys, os
sys.path.insert(0, TOOLS)
import rs_move
rs_move.export_scene(bpy.path.abspath("//animation.txt"))
'''


def make(argv):
    folder, out = (os.path.abspath(a) for a in argv[:2])
    rs_blender.clear_scene()
    scene = bpy.context.scene
    place, axes = rest_places()
    data = bpy.data.armatures.new('Robot')
    arm = bpy.data.objects.new('Robot', data)
    scene.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for name in rig.NAMES:
        b = data.edit_bones.new(name)
        tail = TAIL[name]
        b.head = shown(place[name])
        b.tail = shown(place[tail] if isinstance(tail, str) else place[name] + Vector(tail))
        if rig.PARENT[name]:
            b.parent = data.edit_bones[rig.PARENT[name]]

    def handle(name, at, way):
        b = data.edit_bones.new(name)
        b.head = shown(at)
        b.tail = shown(Vector(at) + Vector(way))
        b.use_deform = False
    for s in 'lr':
        handle('hand_' + s, place[s + '_te'], TAIL[s + '_te'])   # lies as the hand does, which copies its turn
        handle('elbow_' + s, place[s + '_kote'] + Vector((0, 0, 7)), (0, 0, -1))
        handle('foot_' + s, place[s + '_ashi'], place[s + '_tsumasaki'] - place[s + '_ashi'])
        handle('knee_' + s, place[s + '_sune'] + Vector((0, 0, -9)), (0, 0, -1))
    bpy.ops.object.mode_set(mode='POSE')
    bones = data.bones
    for o, bone, own in load(folder):
        o.parent, o.parent_type, o.parent_bone = arm, 'BONE', bone
        o.matrix_world = rs_blender.DISPLAY @ own
        o.hide_select = True
    data.display_type = 'STICK'
    arm.show_in_front = True

    poses = rig.read_animation(os.path.abspath(argv[2])) if len(argv) > 2 else [rig.Move(2).pose(0)] * 60
    for p in arm.pose.bones:
        p.rotation_mode = 'QUATERNION'
    for f, w in enumerate(poses):
        if len(argv) <= 2 and f not in (0, len(poses) - 1):
            continue
        set_pose(arm, bones, w, place, axes)
        to = rs_blender.DISPLAY
        for s in 'lr':
            for h, bone in (('hand_', '_te'), ('foot_', '_ashi')):
                pose = matrix(*w[s + bone]) @ matrix(axes[s + bone], place[s + bone]).inverted()
                arm.pose.bones[h + s].matrix = to @ pose @ to.inverted() @ bones[h + s].matrix_local
            for h, a, b, c, far in (('elbow_', '_ninoude', '_kote', '_te', 7.0), ('knee_', '_momo', '_sune', '_ashi', 9.0)):
                p0, p1, p2 = (Vector(w[s + n][1]) for n in (a, b, c))
                line = (p2 - p0).normalized()
                out_way = (p1 - p0) - line * (p1 - p0).dot(line)
                if out_way.length < 0.05:
                    out_way = Vector((0, 0, 1 if h == 'elbow_' else -1))
                m = bones[h + s].matrix_local.copy()
                m.translation = shown(p1 + out_way.normalized() * far)
                arm.pose.bones[h + s].matrix = m
        bpy.context.view_layer.update()
        for p in arm.pose.bones:
            p.keyframe_insert('rotation_quaternion', frame=f)
            if not p.parent:
                p.keyframe_insert('location', frame=f)
    # the handles take over the arms and legs
    for s in 'lr':
        for end, target, pole, turn in (('_kote', 'hand_', 'elbow_', '_te'), ('_sune', 'foot_', 'knee_', '_ashi')):
            c = arm.pose.bones[s + end].constraints.new('IK')
            c.target, c.subtarget, c.chain_count = arm, target + s, 2
            c.pole_target, c.pole_subtarget = arm, pole + s
            c.pole_angle = pole_angle(bones[s + ('_ninoude' if end == '_kote' else '_momo')], bones[s + end], bones[pole + s])
            t = arm.pose.bones[s + turn].constraints.new('COPY_ROTATION')
            t.target, t.subtarget = arm, target + s
            t.target_space = t.owner_space = 'POSE'
            t.mix_mode = 'REPLACE'
    bpy.ops.object.mode_set(mode='OBJECT')
    scene.render.fps = 30
    scene.frame_start, scene.frame_end = 0, len(poses) - 1
    scene.frame_set(0)
    text = bpy.data.texts.new('export_move.py')
    text.write(EXPORT_TEXT.replace('TOOLS', repr(HERE)))
    bpy.ops.wm.save_as_mainfile(filepath=out, compress=True)
    print('wrote', out)


def pole_angle(first, second, pole):
    """The angle Blender wants so that the elbow points at its handle."""
    axis = (second.tail_local - first.head_local)
    normal = axis.cross(pole.head_local - first.head_local)
    side = normal.cross(first.tail_local - first.head_local)
    x = first.matrix_local.to_3x3().col[0]
    y = first.tail_local - first.head_local
    a = x.angle(side)
    return -a if x.cross(side).angle(y) < 1 else a


def export_scene(path):
    scene = bpy.context.scene
    arm = bpy.data.objects['Robot']
    place, axes = rest_places()
    back = rs_blender.DISPLAY.inverted()
    poses = []
    now = scene.frame_current
    for f in range(scene.frame_start, scene.frame_end + 1):
        scene.frame_set(f)
        real = arm.evaluated_get(bpy.context.evaluated_depsgraph_get())
        w = {}
        for name in rig.NAMES:
            pose = back @ real.pose.bones[name].matrix @ arm.data.bones[name].matrix_local.inverted() @ rs_blender.DISPLAY
            m = pose @ matrix(axes[name], place[name])
            w[name] = (np.array(m.to_3x3().normalized()), np.array(m.translation))
        poses.append(w)
    scene.frame_set(now)
    rig.write_animation(path, poses, 'made in Blender')
    print('wrote', path, len(poses), 'frames')


def export(argv):
    bpy.ops.wm.open_mainfile(filepath=os.path.abspath(argv[0]))
    export_scene(os.path.abspath(argv[1]))


if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:]
    {'make': make, 'export': export, 'preview': preview}[args[0]](args[1:])
