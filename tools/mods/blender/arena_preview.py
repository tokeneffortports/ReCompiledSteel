"""A look at an arena's .blend the way the game draws it (picture x painted light, no lamps).
  blender -b arena.blend -P arena_preview.py -- <out folder> <name:x,y,z:look x,y,z:lens> ...
"""
import bpy, sys, os, mathutils
args = sys.argv[sys.argv.index('--') + 1:]; out = args[0]; sc = bpy.context.scene
for m in bpy.data.materials:
    if not m.use_nodes: continue
    nt = m.node_tree; tex = next((n for n in nt.nodes if n.type == 'TEX_IMAGE'), None); end = next((n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL'), None)
    if not tex or not end: continue
    tex.image.colorspace_settings.name = 'sRGB'; new = nt.nodes.new; link = nt.links.new
    a = new('ShaderNodeAttribute'); a.attribute_name = 'Light'; mul = new('ShaderNodeMix'); mul.data_type = 'RGBA'; mul.blend_type = 'MULTIPLY'; mul.inputs[0].default_value = 1
    link(tex.outputs['Color'], mul.inputs[6]); link(a.outputs['Color'], mul.inputs[7]); e = new('ShaderNodeEmission'); e.inputs[1].default_value = 4.595; link(mul.outputs[2], e.inputs[0])
    t = new('ShaderNodeBsdfTransparent'); g = new('ShaderNodeNewGeometry'); mix = new('ShaderNodeMixShader'); inv = new('ShaderNodeMath'); inv.operation = 'SUBTRACT'; inv.inputs[0].default_value = 1; link(g.outputs['Backfacing'], inv.inputs[1])      # one-sided, like the game
    fac = inv.outputs[0]
    if any(l.to_socket.name == 'Alpha' for l in nt.links):
        c = new('ShaderNodeMath'); c.operation = 'GREATER_THAN'; c.inputs[1].default_value = .5; link(tex.outputs['Alpha'], c.inputs[0]); k = new('ShaderNodeMath'); k.operation = 'MULTIPLY'; link(c.outputs[0], k.inputs[0]); link(fac, k.inputs[1]); fac = k.outputs[0]
    link(fac, mix.inputs[0]); link(t.outputs[0], mix.inputs[1]); link(e.outputs[0], mix.inputs[2]); link(mix.outputs[0], end.inputs[0])
crowd = bpy.data.objects.get('crowd')
if crowd:
    grey = bpy.data.materials.new('person'); grey.use_nodes = True; nt = grey.node_tree; e = nt.nodes.new('ShaderNodeEmission'); e.inputs[0].default_value = (.12, .09, .08, 1); nt.links.new(e.outputs[0], nt.nodes['Material Output'].inputs[0])
    bpy.ops.mesh.primitive_cylinder_add(vertices=8, radius=.22, depth=1.75); one = bpy.context.object.data; one.materials.append(grey); bpy.data.objects.remove(bpy.context.object)
    for v in crowd.data.vertices: o = bpy.data.objects.new('p', one); sc.collection.objects.link(o); o.location = v.co + mathutils.Vector((0, 0, .87))
for o in list(bpy.data.objects):
    if o.type == 'LIGHT': bpy.data.objects.remove(o)
sc.world = None; sc.render.engine = 'CYCLES'; sc.cycles.samples = 4; sc.cycles.use_denoising = False; sc.cycles.transparent_max_bounces = 40; sc.view_settings.view_transform = 'Standard'; sc.render.film_transparent = False
sc.render.resolution_x, sc.render.resolution_y = 960, 540
for a in args[1:]:
    name, at, look, lens = a.split(':'); at, look = (mathutils.Vector([float(c) for c in v.split(',')]) for v in (at, look)); c = bpy.data.cameras.new(name); c.lens = float(lens); o = bpy.data.objects.new(name, c); sc.collection.objects.link(o)
    o.location = at; o.rotation_euler = (look - at).to_track_quat('-Z', 'Y').to_euler(); sc.camera = o; sc.render.filepath = os.path.join(out, name + '.png'); bpy.ops.render.render(write_still=True)
