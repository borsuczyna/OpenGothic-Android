#!/usr/bin/env python3
"""The icon of the application: magic ore held by iron claws, on cracked rock.

An own scene made of plain shapes: no mask, no logo and no picture of a game is used. Two steps:

    blender -b --factory-startup -t 5 -P tools/launcher_icon.py -- icon.png    # Blender 5 renders the scene (a minute or two)
    python tools/launcher_icon.py icon.png                                     # numpy, scipy, Pillow: the glow, android/res/*/ic_launcher*.png

The picture is the whole layer of the adaptive icon (108 dp); the system shows the middle 72 dp of it.
"""
import math
import random
import sys
from pathlib import Path

SIZE = 864
SAMPLES = 40
BLUE = (.015, .20, 1, 1)


def render(out):
    import bmesh
    import bpy
    from mathutils import Vector, noise

    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = SAMPLES
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 6
    sc.render.resolution_x = sc.render.resolution_y = SIZE
    sc.render.filepath = out
    sc.render.image_settings.file_format = 'PNG'
    sc.view_settings.view_transform = 'Standard'
    sc.view_settings.exposure = -.15
    sc.world = bpy.data.worlds.new('world')
    sc.world.use_nodes = True
    back = sc.world.node_tree.nodes['Background']
    back.inputs[0].default_value = (.10, .13, .18, 1)
    back.inputs[1].default_value = .35

    def add(name, data):
        o = bpy.data.objects.new(name, data)
        sc.collection.objects.link(o)
        return o

    def material(name, color, metal, rough, bump, scale, depth=.03, wear=None, transmission=0, ior=1.5):
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        n, l = m.node_tree.nodes, m.node_tree.links
        b = n['Principled BSDF']
        b.inputs['Base Color'].default_value = (*color, 1)
        b.inputs['Metallic'].default_value = metal
        b.inputs['IOR'].default_value = ior
        b.inputs['Transmission Weight'].default_value = transmission
        co, tex = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeTexNoise')
        tex.inputs['Scale'].default_value = scale
        tex.inputs['Detail'].default_value = 9
        tex.inputs['Roughness'].default_value = .62
        l.new(co.outputs['Object'], tex.inputs['Vector'])
        bm = n.new('ShaderNodeBump')
        bm.inputs['Strength'].default_value = bump
        bm.inputs['Distance'].default_value = depth
        l.new(tex.outputs[0], bm.inputs['Height'])
        l.new(bm.outputs[0], b.inputs['Normal'])
        l.new(ranged(m, tex.outputs[0], .35, .68, max(.08, rough - .16), min(1, rough + .22)), b.inputs['Roughness'])
        if wear:   # bright worn edges, dark hollows
            g, ramp = n.new('ShaderNodeNewGeometry'), n.new('ShaderNodeValToRGB')
            e = ramp.color_ramp.elements
            e[0].position, e[0].color = .44, (*[c * .35 for c in color], 1)
            e[1].position, e[1].color = .56, (*wear, 1)
            e.new(.50).color = (*color, 1)
            l.new(g.outputs['Pointiness'], ramp.inputs[0])
            l.new(ramp.outputs[0], b.inputs['Base Color'])
        return m

    def ranged(m, socket, a, b, c, d):
        r = m.node_tree.nodes.new('ShaderNodeMapRange')
        for i, v in enumerate((a, b, c, d)):
            r.inputs[i + 1].default_value = v
        m.node_tree.links.new(socket, r.inputs[0])
        return r.outputs[0]

    def times(m, a, b):
        x = m.node_tree.nodes.new('ShaderNodeMath')
        x.operation = 'MULTIPLY'
        for i, v in enumerate((a, b)):
            if isinstance(v, (int, float)):
                x.inputs[i].default_value = v
            else:
                m.node_tree.links.new(v, x.inputs[i])
        return x.outputs[0]

    iron = material('iron', (.10, .105, .115), 1, .34, .35, 5, wear=(.62, .63, .66))
    dark = material('dark', (.035, .035, .04), 1, .42, .5, 7, wear=(.30, .30, .33))
    gold = material('gold', (.62, .33, .09), 1, .27, .25, 6, wear=(1, .68, .28))

    # the ore: deep blue faces, light at the rims
    ore = material('ore', (.05, .28, .75), 0, .06, .12, 3, transmission=.35, ior=1.55)
    n, l = ore.node_tree.nodes, ore.node_tree.links
    facing, ramp = n.new('ShaderNodeLayerWeight'), n.new('ShaderNodeValToRGB')
    facing.inputs[0].default_value = .42
    ramp.color_ramp.elements[0].color = (.004, .07, .60, 1)
    ramp.color_ramp.elements[1].color = (.10, .55, 1, 1)
    l.new(facing.outputs['Facing'], ramp.inputs[0])
    l.new(ramp.outputs[0], n['Principled BSDF'].inputs['Emission Color'])
    l.new(ranged(ore, facing.outputs['Facing'], 0, 1, .10, 1.5), n['Principled BSDF'].inputs['Emission Strength'])

    # the rock: cells with cracks that glow near the middle
    bpy.ops.mesh.primitive_grid_add(x_subdivisions=340, y_subdivisions=340, size=9.2)
    ground = bpy.context.object
    for v in ground.data.vertices:
        p = v.co * 1.15
        d = noise.voronoi(Vector((p.x + 3.1, p.y - 1.7, 0)))[0]
        crack = min(1, (d[1] - d[0]) / .10)
        v.co.z = -1.05 + .17 * noise.fractal(Vector((p.x * 1.7, p.y * 1.7, 4)), 1, 2.1, 6) + .20 * crack ** .6
    for f in ground.data.polygons:
        f.use_smooth = True
    rock = material('rock', (.0085, .0078, .0078), 0, .60, .9, 7, depth=.05)
    n, l = rock.node_tree.nodes, rock.node_tree.links
    geo, xyz, length = n.new('ShaderNodeNewGeometry'), n.new('ShaderNodeSeparateXYZ'), n.new('ShaderNodeVectorMath')
    length.operation = 'LENGTH'
    l.new(geo.outputs['Position'], xyz.inputs[0])
    l.new(geo.outputs['Position'], length.inputs[0])
    deep = ranged(rock, xyz.outputs['Z'], -.985, -1.11, 0, 1)
    near = ranged(rock, length.outputs['Value'], 1.0, 2.35, 1, .02)
    l.new(times(rock, times(rock, deep, near), 4.5), n['Principled BSDF'].inputs['Emission Strength'])
    n['Principled BSDF'].inputs['Emission Color'].default_value = BLUE
    ground.data.materials.append(rock)

    def crystal(base, tip, width, seed, sides=6, sharp=.30):
        r = random.Random(seed)
        base, tip = Vector(base), Vector(tip)
        axis = tip - base
        q = axis.to_track_quat('Z', 'Y')
        rad = [width * r.uniform(.82, 1.12) for _ in range(sides)]
        v = []
        for z, k in ((0, .72), (axis.length * (1 - sharp), 1.0)):
            for i in range(sides):
                t = 2 * math.pi * i / sides
                v.append(base + q @ Vector((rad[i] * k * math.cos(t), rad[i] * k * math.sin(t), z * r.uniform(.96, 1.03))))
        v += [tip + q @ Vector((width * .12, width * .08, 0)), base]
        ring = [(i, (i + 1) % sides) for i in range(sides)]
        f = [(i, j, sides + j, sides + i) for i, j in ring] + [(sides + i, sides + j, 2 * sides) for i, j in ring] + [(j, i, 2 * sides + 1) for i, j in ring]
        me = bpy.data.meshes.new('crystal')
        me.from_pydata(v, [], f)
        b = bmesh.new()
        b.from_mesh(me)
        bmesh.ops.recalc_face_normals(b, faces=b.faces)
        b.to_mesh(me)
        b.free()
        me.materials.append(ore)
        bevel = add('crystal', me).modifiers.new('bevel', 'BEVEL')
        bevel.width, bevel.segments, bevel.limit_method = .018, 2, 'ANGLE'

    for i, c in enumerate((((0, -1.0, -.05), (.06, 1.62, .32), .40), ((-.22, -.95, -.1), (-.98, .98, .12), .27), ((.24, -.95, -.1), (1.02, .86, .16), .28),
                           ((.10, -1, .25), (.52, .48, .72), .22), ((-.12, -1, .25), (-.42, .36, .78), .20))):
        crystal(*c, i + 3)

    def claw(points):
        """A tapering horn along the points (x, y, z, radius)."""
        c = bpy.data.curves.new('claw', 'CURVE')
        c.dimensions, c.bevel_depth, c.bevel_resolution, c.resolution_u, c.use_fill_caps = '3D', 1, 10, 40, True
        s = c.splines.new('NURBS')
        s.points.add(len(points) - 1)
        s.use_endpoint_u, s.order_u = True, 4
        for p, (x, y, z, r) in zip(s.points, points):
            p.co, p.radius = (x, y, z, 1), r
        c.materials.append(iron)
        add('claw', c)

    def ring(big, small, at, turn=(0, 0, 0)):
        bpy.ops.mesh.primitive_torus_add(major_radius=big, minor_radius=small, major_segments=96, minor_segments=24, location=at, rotation=turn)
        bpy.context.object.data.materials.append(gold)
        bpy.ops.object.shade_smooth()

    for s in (-1, 1):
        claw([(s * .20, -1.42, .05, .26), (s * 1.05, -1.42, .10, .25), (s * 1.62, -.62, .22, .20), (s * 1.50, .28, .52, .13), (s * .78, .62, .80, .004)])
        claw([(s * .15, -1.40, .25, .20), (s * .62, -1.30, .70, .19), (s * .88, -.70, 1.00, .14), (s * .62, -.22, 1.08, .08), (s * .24, -.10, 1.0, .004)])
        ring(.262, .05, (s * .62, -1.43, .08), (0, math.pi / 2, s * .10))
        ring(.207, .05, (s * .42, -1.36, .48), (0, math.pi / 2, s * .22))
    bpy.ops.mesh.primitive_uv_sphere_add(radius=.40, segments=64, ring_count=32, location=(0, -1.42, .14))
    bpy.context.object.scale = (1.05, .86, .9)
    bpy.context.object.data.materials.append(dark)
    bpy.ops.object.shade_smooth()
    ring(.27, .045, (0, -1.42, .46))

    def light(kind, at, power, color, size):
        d = bpy.data.lights.new('light', kind)
        d.energy, d.color = power, color
        if kind == 'AREA':
            d.size = size
        else:
            d.shadow_soft_size = size
        o = add('light', d)
        o.location = at
        o.rotation_euler = (-Vector(at)).to_track_quat('-Z', 'Y').to_euler()

    warm = (1, .62, .34)
    light('AREA', (-3.2, 3.6, 4.2), 260, (.72, .84, 1), 2.2)
    light('AREA', (3.6, -2.8, 3.2), 170, warm, 2.0)
    light('AREA', (0, 4.6, 1.2), 130, warm, 2.5)
    light('AREA', (-4, -3, 1.4), 70, warm, 2)
    for x, y in ((-.9, -.4), (.9, -.4), (-.8, .8), (.8, .8), (0, 1.4), (0, -1)):
        light('POINT', (x, y, -.5), 75, (.05, .32, 1), .2)

    cam = bpy.data.cameras.new('camera')
    cam.lens = 62 * 72 / 108
    o = add('camera', cam)
    o.location = (0, -1.6, 7.2)
    o.rotation_euler = (-o.location).to_track_quat('-Z', 'Y').to_euler()
    sc.camera = o
    bpy.ops.render.render(write_still=True)


def write(source):
    import numpy as np
    from PIL import Image, ImageDraw
    from scipy.ndimage import gaussian_filter

    res = Path(__file__).resolve().parent.parent / 'android' / 'res'
    a = np.asarray(Image.open(source).convert('RGB')).astype('float32') / 255
    size = a.shape[0]
    shown = size * 72 / 108
    top, low = a.max(2, keepdims=True), a.min(2, keepdims=True)
    hot = a * np.clip((top - .45) / .55, 0, 1) * np.clip((top - low) * 1.8, 0, 1)
    glow = sum(w * np.stack([gaussian_filter(hot[..., c], r * shown / 512) for c in range(3)], -1) for r, w in ((4, .30), (14, .35), (38, .45)))
    y, x = (np.mgrid[0:size, 0:size] - size / 2) / shown
    o = np.clip((1 - (1 - a) * (1 - np.clip(glow, 0, 1))) * np.clip(1.10 - (x * x + y * y) * 1.15, .30, 1)[..., None], 0, 1)
    o += (o * o * (3 - 2 * o) - o) * .35
    whole = Image.fromarray((np.clip(o, 0, 1) * 255).round().astype('uint8'), 'RGB')
    whole.resize((432, 432), Image.LANCZOS).save(res / 'drawable-nodpi' / 'ic_launcher_foreground.png', optimize=True)

    edge = round((size - shown) / 2)
    middle = whole.crop((edge, edge, size - edge, size - edge)).convert('RGBA')
    n = middle.width
    corner = Image.new('L', (n * 2, n * 2), 0)
    ImageDraw.Draw(corner).rounded_rectangle([0, 0, n * 2 - 1, n * 2 - 1], n * 2 * .19, fill=255)
    middle.putalpha(corner.resize((n, n), Image.LANCZOS))
    for name, side in (('mdpi', 48), ('hdpi', 72), ('xhdpi', 96), ('xxhdpi', 144), ('xxxhdpi', 192)):
        middle.resize((side, side), Image.LANCZOS).save(res / ('mipmap-' + name) / 'ic_launcher.png', optimize=True)


if __name__ == '__main__':
    if '--' in sys.argv:
        render(sys.argv[sys.argv.index('--') + 1])
    else:
        write(sys.argv[1])
