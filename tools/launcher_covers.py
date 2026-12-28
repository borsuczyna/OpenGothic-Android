#!/usr/bin/env python3
"""The covers of the cards in the Android launcher: small landscapes in 3D.

Own scenes made of plain shapes and noise, so that the APK carries no cover, logo or screenshot of a game. Two steps:

    blender -b --factory-startup -t 5 -P tools/launcher_covers.py -- KIND folder    # Blender 5 renders folder/KIND.png (a minute or two)
    python tools/launcher_covers.py folder                                          # numpy, scipy, Pillow: android/launcher-assets/covers/*.webp

KIND: gothic1, gothic2, myrtana, newbalance, gothic3. After KIND and the folder come, for a quick test, the scale and the samples
(0.4 14). The second step takes the pictures that are in the folder.
"""
import math
import random
import sys
from pathlib import Path

COVER = (640, 960)
COVERS = ('gothic1', 'gothic2', 'myrtana', 'newbalance', 'gothic3')
FAR = 80          # the sky is a wall there
CAM_Y, CAM_Z = -14, 1.5

# sky: from the top to the bottom; fog: the colour of the distance; horizon: part of the height
LOOK = {
    'gothic1': dict(sky=[(0, '#1a090b'), (.30, '#54180f'), (.52, '#b04a26'), (.63, '#f0a05a')], fog='#c0603a', horizon=.62, world=('#5a2a24', .55), key=('#ffb27a', 3.0), rim=('#ff8a4a', 3.2)),
    'gothic2': dict(sky=[(0, '#071019'), (.30, '#143247'), (.52, '#3f7084'), (.63, '#7fa9b2')], fog='#4f8292', horizon=.62, world=('#2a4a5e', .55), key=('#a8d0e6', 2.0), rim=('#cfeaff', 3.0)),
    'myrtana': dict(sky=[(0, '#1c1433'), (.28, '#57294f'), (.47, '#d9704a'), (.58, '#ffc878')], fog='#e58d5c', horizon=.58, world=('#5a3a5e', .60), key=('#ffb98a', 2.2), rim=('#ffc070', 4.0)),
    'newbalance': dict(sky=[(0, '#08160f'), (.28, '#1f4a39'), (.50, '#6f9a68'), (.63, '#dfe3a0')], fog='#8fb37c', horizon=.62, world=('#2f5240', .60), key=('#fff0b0', 2.8), rim=('#f4ffb0', 2.8)),
    'gothic3': dict(sky=[(0, '#22150a'), (.28, '#6b431a'), (.50, '#cf8f42'), (.63, '#f6cc82')], fog='#dca258', horizon=.62, world=('#6a4a2a', .60), key=('#ffd9a0', 3.0), rim=('#ffb860', 3.0)),
}


def render(kind, out, scale=1.0, samples=40):
    import bmesh
    import bpy
    from mathutils import Matrix, Vector, noise

    look = LOOK[kind]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = 'CYCLES'
    sc.cycles.device = 'CPU'
    sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.cycles.max_bounces = 5
    sc.render.resolution_x, sc.render.resolution_y = (round(v * scale) for v in COVER)
    sc.render.filepath = out
    sc.render.image_settings.file_format = 'PNG'
    sc.view_settings.view_transform = 'Standard'

    def lin(h):
        return tuple((c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4) for c in (int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)))

    sc.world = bpy.data.worlds.new('world')
    sc.world.use_nodes = True
    back = sc.world.node_tree.nodes['Background']
    back.inputs[0].default_value = (*lin(look['world'][0]), 1)
    back.inputs[1].default_value = look['world'][1]

    def add(name, data):
        o = bpy.data.objects.new(name, data)
        sc.collection.objects.link(o)
        return o

    def ranged(m, socket, a, b, c, d):
        r = m.node_tree.nodes.new('ShaderNodeMapRange')
        for i, v in enumerate((a, b, c, d)):
            r.inputs[i + 1].default_value = v
        m.node_tree.links.new(socket, r.inputs[0])
        return r.outputs[0]

    def times(m, a, b):
        x = m.node_tree.nodes.new('ShaderNodeMath')
        x.operation = 'MULTIPLY'
        m.node_tree.links.new(a, x.inputs[0])
        m.node_tree.links.new(b, x.inputs[1])
        return x.outputs[0]

    def material(name, color, metal=0, rough=.8, bump=.3, scale_=6, depth=.05, second=None, stretch=(1, 1, 1), fog=(17, 74, .93)):
        """A material that fades into the colour of the distance; second: the other colour of its pattern."""
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        n, l = m.node_tree.nodes, m.node_tree.links
        b = n['Principled BSDF']
        b.inputs['Base Color'].default_value = (*lin(color), 1)
        b.inputs['Metallic'].default_value = metal
        b.inputs['Roughness'].default_value = rough
        co, mp, tex, bm = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeMapping'), n.new('ShaderNodeTexNoise'), n.new('ShaderNodeBump')
        mp.inputs['Scale'].default_value = stretch
        tex.inputs['Scale'].default_value = scale_
        tex.inputs['Detail'].default_value = 7
        l.new(co.outputs['Object'], mp.inputs[0])
        l.new(mp.outputs[0], tex.inputs['Vector'])
        bm.inputs['Strength'].default_value, bm.inputs['Distance'].default_value = bump, depth
        l.new(tex.outputs[0], bm.inputs['Height'])
        l.new(bm.outputs[0], b.inputs['Normal'])
        if second:
            r = n.new('ShaderNodeValToRGB')
            e = r.color_ramp.elements
            e[0].position, e[0].color = .40, (*lin(color), 1)
            e[1].position, e[1].color = .62, (*lin(second), 1)
            l.new(tex.outputs[0], r.inputs[0])
            l.new(r.outputs[0], b.inputs['Base Color'])
        if fog:
            cam, geo, xyz = n.new('ShaderNodeCameraData'), n.new('ShaderNodeNewGeometry'), n.new('ShaderNodeSeparateXYZ')
            l.new(geo.outputs['Position'], xyz.inputs[0])
            far = ranged(m, cam.outputs['View Z Depth'], fog[0], fog[1], 0, fog[2])
            low = ranged(m, xyz.outputs['Z'], -1, 9, 1, .50)     # thicker in the valleys
            em, mix = n.new('ShaderNodeEmission'), n.new('ShaderNodeMixShader')
            em.inputs[0].default_value = (*lin(look['fog']), 1)
            l.new(times(m, far, low), mix.inputs[0])
            l.new(b.outputs[0], mix.inputs[1])
            l.new(em.outputs[0], mix.inputs[2])
            l.new(mix.outputs[0], n['Material Output'].inputs[0])
        return m

    def shining(name, color, power):
        m = bpy.data.materials.new(name)
        m.use_nodes = True
        n = m.node_tree.nodes
        em = n.new('ShaderNodeEmission')
        em.inputs[0].default_value, em.inputs[1].default_value = (*lin(color), 1), power
        m.node_tree.links.new(em.outputs[0], n['Material Output'].inputs[0])
        return m

    def mesh(name, v, f, m, bevel=0, smooth=False):
        me = bpy.data.meshes.new(name)
        me.from_pydata([tuple(p) for p in v], [], f)
        b = bmesh.new()
        b.from_mesh(me)
        bmesh.ops.recalc_face_normals(b, faces=b.faces)
        b.to_mesh(me)
        b.free()
        me.materials.append(m)
        for p in me.polygons:
            p.use_smooth = smooth
        o = add(name, me)
        if bevel:
            w = o.modifiers.new('bevel', 'BEVEL')
            w.width, w.segments, w.limit_method = bevel, 2, 'ANGLE'
        return o

    # ---- the sky, seen from the camera

    horizon = look['horizon']

    def seen(fx, fy, y):
        """The point at the depth y that is seen at the part fx of the width and fy of the height."""
        h = .72 * (y - CAM_Y)
        return Vector(((fx - .5) * h * COVER[0] / COVER[1], y, CAM_Z + (horizon - fy) * h))

    m = bpy.data.materials.new('sky')
    m.use_nodes = True
    n, l = m.node_tree.nodes, m.node_tree.links
    co, xyz, ramp, em = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeSeparateXYZ'), n.new('ShaderNodeValToRGB'), n.new('ShaderNodeEmission')
    e = ramp.color_ramp.elements
    stops = sorted((1 - p, c) for p, c in look['sky'])
    e[0].position, e[0].color = stops[0][0], (*lin(stops[0][1]), 1)
    e[1].position, e[1].color = stops[-1][0], (*lin(stops[-1][1]), 1)
    for p, c in stops[1:-1]:
        e.new(p).color = (*lin(c), 1)
    l.new(co.outputs['Window'], xyz.inputs[0])
    l.new(xyz.outputs['Y'], ramp.inputs[0])
    l.new(ramp.outputs[0], em.inputs[0])
    l.new(em.outputs[0], n['Material Output'].inputs[0])
    sky = mesh('sky', [(-160, FAR, -60), (160, FAR, -60), (160, FAR, 160), (-160, FAR, 160)], [(0, 1, 2, 3)], m)
    sky.visible_shadow = False
    sky.visible_diffuse = False

    def disc(fx, fy, part, color, power, spots=None):
        """The sun or the moon; part: its radius as a part of the width."""
        c = seen(fx, fy, FAR - 1)
        r = part * .72 * (FAR - 1 - CAM_Y) * COVER[0] / COVER[1]
        m = shining('disc', color, power)
        if spots:
            n, l = m.node_tree.nodes, m.node_tree.links
            co, tex, ramp = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeTexNoise'), n.new('ShaderNodeValToRGB')
            tex.inputs['Scale'].default_value, tex.inputs['Detail'].default_value = .22, 6
            q = ramp.color_ramp.elements
            q[0].position, q[0].color, q[1].position, q[1].color = .42, (*lin(spots), 1), .60, (*lin(color), 1)
            l.new(co.outputs['Object'], tex.inputs['Vector'])
            l.new(tex.outputs[0], ramp.inputs[0])
            l.new(ramp.outputs[0], [x for x in n if x.type == 'EMISSION'][0].inputs[0])
        k = 96
        o = mesh('disc', [(c.x + r * math.cos(2 * math.pi * i / k), c.y, c.z + r * math.sin(2 * math.pi * i / k)) for i in range(k)], [tuple(range(k))], m)
        o.visible_shadow = o.visible_diffuse = False
        return c

    def stars(count, seed, low):
        r = random.Random(seed)
        for i in range(count):
            c = seen(r.uniform(0, 1), r.uniform(0, low) * r.uniform(.4, 1), FAR - .5)
            s = r.uniform(.05, .13)
            o = mesh('star', [(c.x - s, c.y, c.z), (c.x, c.y, c.z - s), (c.x + s, c.y, c.z), (c.x, c.y, c.z + s)], [(0, 1, 2, 3)], shining('star', '#fff4dd', r.uniform(.4, 1.3)))
            o.visible_shadow = o.visible_diffuse = o.visible_glossy = False

    def cloud(fx, fy, y, wide, seed, m):
        """Flat, soft bodies of a cloud."""
        r = random.Random(seed)
        c = seen(fx, fy, y)
        for i in range(26):
            u = r.uniform(-1, 1) * r.uniform(.3, 1)
            bpy.ops.mesh.primitive_uv_sphere_add(radius=1, segments=24, ring_count=12, location=(c.x + u * wide, c.y + r.uniform(-1, 1), c.z + r.uniform(-.2, .2) * wide * .25))
            o = bpy.context.object
            k = (1 - abs(u) * .6) * wide
            o.scale = (k * r.uniform(.12, .40), .8, k * r.uniform(.012, .035))
            o.data.materials.append(m)
            o.visible_shadow = False
            bpy.ops.object.shade_smooth()

    # ---- the land

    def terrain(x0, x1, y0, y1, nx, ny, height, m, seed=1, smooth=False):
        r = random.Random(seed)
        v = []
        for j in range(ny + 1):
            for i in range(nx + 1):
                k = 0 if smooth else .32
                x = x0 + (x1 - x0) * (i + r.uniform(-k, k)) / nx
                y = y0 + (y1 - y0) * (j + r.uniform(-k, k)) / ny
                v.append((x, y, height(x, y)))
        f = []
        for j in range(ny):
            for i in range(nx):
                a, b, c, d = j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i
                f += [(a, b, c, d)] if smooth else ([(a, b, c), (a, c, d)] if (i + j) % 2 else [(a, b, d), (b, c, d)])
        return mesh('land', v, f, m, smooth=smooth)

    def mountains(y, deep, height, seed, m, freq=.11, base=-3, side=0, cells=.55):
        """A range across the picture; side: how much higher it gets to the edges."""
        half = .40 * (y - CAM_Y) + 4

        def z(x, q):
            u = (q - y) / deep
            env = max(0, 1 - abs(2 * u - 1) ** 1.6)
            k = noise.ridged_multi_fractal(Vector((x * freq + seed * 7.3, q * freq * 1.1, seed)), .95, 2.1, 5, 1.0, 1.9) * .42
            return base + height * env * (.30 + k) * (1 + side * (abs(x) / half - .45))
        s = cells * (y - CAM_Y) / 40
        terrain(-half, half, y, y + deep, int(2 * half / s), max(10, int(deep / s)), z, m, seed)

    pine_kinds = []

    def pine(at, size, m, seed=0):
        """Five skirts of branches, a little uneven."""
        if len(pine_kinds) < 4:
            r = random.Random(len(pine_kinds) + 5)
            v, f = [], []
            k = 9
            for t in range(5):
                low, r0 = .10 + .17 * t, .235 * (1 - t * .165)
                top = low + .30
                i0 = len(v)
                for i in range(k):
                    q = 2 * math.pi * (i + (t % 2) * .5) / k
                    w = r0 * (r.uniform(.98, 1.18) if i % 2 else r.uniform(.70, .85))
                    v.append((w * math.cos(q), w * math.sin(q), low - (.035 if i % 2 else 0) + r.uniform(-.01, .01)))
                v += [(0, 0, min(1.0, top)), (0, 0, low + .05)]
                f += [(i0 + i, i0 + (i + 1) % k, i0 + k) for i in range(k)] + [(i0 + (i + 1) % k, i0 + i, i0 + k + 1) for i in range(k)]
            i0 = len(v)
            v += [(.025 * math.cos(q), .025 * math.sin(q), z) for z in (-.1, .2) for q in (0, 2.1, 4.2)]
            f += [(i0 + i, i0 + (i + 1) % 3, i0 + 3 + (i + 1) % 3, i0 + 3 + i) for i in range(3)]
            o = mesh('pine', v, f, m)
            pine_kinds.append(o.data)
        else:
            o = add('pine', pine_kinds[seed % 4])
        o.location = at
        o.scale = (size, size, size)
        o.rotation_euler = (0, 0, seed * 1.7)

    def forest(x0, x1, y0, y1, count, size, ground, m, seed, free=lambda x, y: True):
        r = random.Random(seed)
        for i in range(count):
            for _ in range(20):
                x, y = r.uniform(x0, x1), r.uniform(y0, y1)
                if free(x, y):
                    pine((x, y, ground(x, y) - .05), size * r.uniform(.6, 1.2), m, r.randrange(1000))
                    break

    def boulder(at, size, m, seed):
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=3, radius=1, location=at)
        o = bpy.context.object
        for v in o.data.vertices:
            v.co *= 1 + .55 * noise.noise(v.co * 1.1 + Vector((seed * 3.1, 0, 0))) + .16 * noise.noise(v.co * 3 + Vector((0, seed * 2.3, 0)))
        o.scale = size
        o.rotation_euler = (0, 0, seed)
        o.data.materials.append(m)
        w = o.modifiers.new('less', 'DECIMATE')
        w.ratio = .35

    # ---- things

    def lathe(profile, m, at=(0, 0, 0), axis=(0, 0, 1), k=40, smooth=True):
        """A turned body: (distance along the axis, radius)."""
        v = [(r * math.cos(2 * math.pi * i / k), r * math.sin(2 * math.pi * i / k), z) for z, r in profile for i in range(k)]
        f = [(a * k + i, a * k + (i + 1) % k, (a + 1) * k + (i + 1) % k, (a + 1) * k + i) for a in range(len(profile) - 1) for i in range(k)]
        f += [tuple(range(k))[::-1], tuple(range((len(profile) - 1) * k, len(profile) * k))]
        o = mesh('turned', v, f, m, .012)
        o.matrix_world = Matrix.Translation(at) @ Vector(axis).to_track_quat('Z', 'X').to_matrix().to_4x4()
        for p in o.data.polygons:
            p.use_smooth = smooth and len(p.vertices) == 4
        return o

    def horn(points, m):
        """A tube along the points (x, y, z, radius)."""
        c = bpy.data.curves.new('horn', 'CURVE')
        c.dimensions, c.bevel_depth, c.bevel_resolution, c.resolution_u, c.use_fill_caps = '3D', 1, 8, 32, True
        s = c.splines.new('NURBS')
        s.points.add(len(points) - 1)
        s.use_endpoint_u, s.order_u = True, min(4, len(points))
        for p, (x, y, z, r) in zip(s.points, points):
            p.co, p.radius = (x, y, z, 1), r
        c.materials.append(m)
        return add('horn', c)

    def ring(big, small, at, axis, m):
        bpy.ops.mesh.primitive_torus_add(major_radius=big, minor_radius=small, major_segments=64, minor_segments=16)
        o = bpy.context.object
        o.matrix_world = Matrix.Translation(at) @ Vector(axis).to_track_quat('Z', 'X').to_matrix().to_4x4()
        o.data.materials.append(m)
        bpy.ops.object.shade_smooth()

    def ball(r, at, m):
        bpy.ops.mesh.primitive_uv_sphere_add(radius=r, segments=48, ring_count=24, location=at)
        bpy.context.object.data.materials.append(m)
        bpy.ops.object.shade_smooth()

    def box(v, f, size, at, turn=0):
        """Adds a box to the lists of a mesh."""
        i = len(v)
        c, s = math.cos(turn), math.sin(turn)
        for z in (-1, 1):
            for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                x, y = x * size[0] / 2, y * size[1] / 2
                v.append((at[0] + x * c - y * s, at[1] + x * s + y * c, at[2] + z * size[2] / 2))
        f += [(i, i + 1, i + 2, i + 3), (i + 4, i + 5, i + 6, i + 7)] + [(i + a, i + (a + 1) % 4, i + 4 + (a + 1) % 4, i + 4 + a) for a in range(4)]

    def sun(source, power, color, soft):
        d = bpy.data.lights.new('sun', 'SUN')
        d.energy, d.color, d.angle = power, lin(color), soft
        o = add('sun', d)
        o.visible_glossy = kind != 'myrtana'    # the water shows the sun of the sky only
        o.rotation_euler = Vector(source).to_track_quat('Z', 'Y').to_euler()

    def lamp(at, power, color, size=.2):
        d = bpy.data.lights.new('lamp', 'POINT')
        d.energy, d.color, d.shadow_soft_size = power, lin(color), size
        add('lamp', d).location = at

    steel = material('steel', '#e6dfd0', .45, .36, .10, 5, .015, '#c4bbaa', fog=None)
    iron = material('iron', '#8d8780', .9, .42, .35, 7, .03, '#5f5a56', fog=None)
    gold = material('gold', '#d8a350', .95, .30, .15, 6, .02, '#b67a30', fog=None)
    wood = material('wood', '#8a5a34', 0, .6, .5, 6, .03, '#5a3418', (3, 3, .3), fog=None)
    leather = material('leather', '#4a2614', 0, .6, .5, 14, .02, '#33180c', fog=None)

    def mound(x, y, cx=0, cy=0, top=0, low=-2.0, wx=2.6, wy=2.6):
        return low + (top - low) * math.exp(-(((x - cx) / wx) ** 2 + ((y - cy) / wy) ** 2)) + .16 * noise.noise(Vector((x * .8, y * .8, 3))) + .05 * noise.noise(Vector((x * 2.6, y * 2.6, 9)))

    # ---- the pictures

    if kind == 'gothic1':      # a pickaxe on a rock, the valley of the mines behind it
        disc(.56, .53, .18, '#ffb869', 1.15)
        far, mid, soil = material('far', '#7a3a2c', rough=.9), material('mid', '#5c281e', rough=.9), material('soil', '#3a1a14', rough=.95, second='#28100c')
        tree, stone = material('pine', '#2a1512', rough=.9), material('stone', '#6e4438', rough=.85, bump=.6, second='#4a2a24')
        mountains(44, 18, 14.5, 3, far, .10, side=.55)
        mountains(26, 13, 7.8, 8, mid, .15, side=.7)
        ground = lambda x, y: mound(x, y, .1, .2, -.35, -2.0, 2.3, 2.2)
        terrain(-9, 9, -7, 24, 70, 100, lambda x, y: ground(x, y) + max(0, y - 6) * .02, soil, 4)
        for i, (x, y, z, s) in enumerate(((-.1, .1, -.25, 1.15), (.95, -.25, -.65, .75), (-1.10, -.1, -.75, .80), (.45, -.95, -.95, .55), (-.55, -1.05, -1.0, .50), (1.75, .3, -1.25, .6), (-1.9, .5, -1.4, .6))):
            boulder((x, y, z), (s, s * .85, s * .68), stone, i + 1)
        d = Vector((math.sin(math.radians(27)), 0, math.cos(math.radians(27))))
        c = Vector((d.z, 0, -d.x))
        foot = Vector((-1.50, -.15, -.10))
        lathe([(-.3, .14), (.2, .15), (1.6, .125), (4.2, .13), (5.3, .15), (5.62, .16), (5.68, .12)], wood, foot, d)
        for t in (1.0, 1.10, 1.20, 1.30, 1.40, 1.50):
            ring(.135, .045, foot + d * t, d, leather)
        head = foot + d * 5.1
        for s in (-1, 1):
            horn([(*(head + c * s * .05), .29), (*(head + c * s * .85 + d * .10), .245), (*(head + c * s * 1.60 - d * .18), .16), (*(head + c * s * 2.20 - d * .78), .012)], steel)
        lathe([(-.36, .25), (-.30, .30), (.30, .30), (.36, .25)], iron, head, d)
        for t in (-.31, .31):
            ring(.285, .05, head + d * t, d, gold)
        ore = material('ore', '#2f7fd8', 0, .12, .1, 4, fog=None)
        ore.node_tree.nodes['Principled BSDF'].inputs['Emission Color'].default_value = (.02, .28, 1, 1)
        ore.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value = .22
        r = random.Random(6)
        for x, y, z, h, lean in ((1.25, -.85, -.55, 1.05, .25), (1.62, -.75, -.75, .75, .6), (.92, -1.05, -.65, .70, -.2), (1.40, -1.15, -.85, .55, .4), (-1.55, -.85, -.95, .75, -.45), (-1.22, -1.05, -.95, .50, -.1)):
            lathe([(0, .10), (h * .68, .15 * h ** .4), (h, .01)], ore, (x, y, z), (lean, -.15, 1), 6, False)
        lamp((1.3, -1.5, -.1), 16, '#3f8cff')
        lamp((-1.4, -1.5, -.4), 8, '#3f8cff')
        forest(-8, 8, 5, 22, 120, 1.7, lambda x, y: ground(x, y) + max(0, y - 6) * .02, tree, 2)
        forest(-4, 4, -4.2, -2.6, 13, 1.9, ground, tree, 5, lambda x, y: abs(x) > 1.0)
        light = ((-.75, -.55, .62), (.25, .9, .30))

    elif kind == 'gothic2':    # a watchtower at the full moon
        disc(.68, .22, .125, '#f2f5e8', 1.15, '#bcd0d0')
        stars(70, 3, .5)
        far, mid, soil = material('far', '#3c6474', rough=.9), material('mid', '#27495a', rough=.9), material('soil', '#1d3642', rough=.95, second='#142730')
        tree, stone = material('pine', '#16323a', rough=.9), material('stone', '#7f939a', rough=.85, bump=.5, scale_=9, second='#566a72')
        mountains(44, 18, 15, 12, far, .10, side=.35)
        mountains(26, 13, 7.6, 5, mid, .15, side=.6)
        ground = lambda x, y: mound(x, y, -1.0, 2, .35, -2.0, 3.0, 3.4)
        up = lambda x, y: ground(x, y) + max(0, y - 6) * .02
        terrain(-9, 9, -7, 24, 70, 100, up, soil, 4)
        r = random.Random(2)
        v, f = [], []
        cx, cy, z = -1.0, 2.0, -.2
        rows = 17
        for j in range(rows):       # blocks of stone, row by row
            h = .30
            rad = 1.02 - .012 * j if j < 13 else (.90, 1.0, 1.10, 1.14)[j - 13]
            k = 15
            for i in range(k):
                t = 2 * math.pi * (i + (j % 2) * .5) / k
                q = rad + r.uniform(-.025, .025)
                box(v, f, (.36, 2 * math.pi * rad / k * .97, h * .965), (cx + (q - .16) * math.cos(t), cy + (q - .16) * math.sin(t), z + h * (j + .5)), t)
        top = z + .30 * rows
        for i in range(8):          # the battlements
            t = 2 * math.pi * (i + .25) / 8
            box(v, f, (.30, .50, .52), (cx + 1.0 * math.cos(t), cy + 1.0 * math.sin(t), top + .26), t)
        mesh('tower', v, f, stone, .025)
        lathe([(0, .86), (.30 * rows + .05, .92)], stone, (cx, cy, z))
        flame = shining('window', '#ffbe62', 3.2)
        for zz, side in ((1.45, -.10), (3.05, .22)):
            t = -math.pi / 2 + side
            rad = .99
            px, py = cx + rad * math.cos(t), cy + rad * math.sin(t)
            wv, wf = [], []
            pts = [(-.15, -.30), (.15, -.30), (.15, .16), (.09, .30), (0, .38), (-.09, .30), (-.15, .16)]
            for a, b in pts:
                wv.append((px - a * math.sin(t) + .03 * math.cos(t), py + a * math.cos(t) + .03 * math.sin(t), zz + b))
            mesh('window', wv, [tuple(range(7))], flame)
            fv, ff = [], []
            for a, b, w, h in ((-.21, -.05, .10, .56), (.21, -.05, .10, .56), (0, -.38, .56, .12)):
                box(fv, ff, (.16, w, h), (px - a * math.sin(t), py + a * math.cos(t), zz + b), t)
            for a, b, q in ((-.13, .34, .7), (.13, .34, -.7)):
                box(fv, ff, (.16, .22, .10), (px - a * math.sin(t), py + a * math.cos(t), zz + b), t)
            mesh('frame', fv, ff, stone, .015)
            lamp((px + .5 * math.cos(t), py + .5 * math.sin(t), zz), 10, '#ffb050')
        lamp((cx, cy - .3, top + .7), 22, '#ffae50')
        for i, (x, y, q, s) in enumerate(((.5, .2, -.5, .6), (-2.3, .4, -.6, .65), (.95, -.6, -1.0, .45), (-1.2, -.5, -.6, .35))):
            boulder((x, y, q), (s, s * .8, s * .6), stone, i + 1)
        forest(-8, 8, 5, 22, 120, 1.8, up, tree, 2, lambda x, y: abs(x + 1) > 1.8 or y > 7)
        forest(-4.2, 4.2, -4.2, -2.4, 16, 2.0, ground, tree, 5, lambda x, y: x < -2.0 or x > .2)
        forest(.8, 4.5, -1, 4, 9, 1.9, ground, tree, 8)
        light = ((.75, -.45, .60), (.35, .9, .55))

    elif kind == 'myrtana':    # a ship on the way to an island
        spot = disc(.60, .555, .155, '#ffcf86', 1.5)
        stars(45, 5, .30)
        far = material('far', '#5b3560', rough=.9, fog=(17, 95, .80))
        puff = material('puff', '#c9705c', rough=1, bump=0, fog=(17, 95, .75))
        for a in ((.80, .20, 60, 11, 3), (.18, .29, 64, 9, 6), (.62, .36, 66, 8, 9)):
            cloud(*a, puff)

        def isle(x, y):
            d = ((x - 13.5) / 13.5) ** 2 + ((y - 52) / 9) ** 2
            k = noise.ridged_multi_fractal(Vector((x * .13 + 4, y * .13, 2)), .95, 2.1, 5, 1.0, 1.9) * .42
            return -2 + max(0, 1 - d) ** .8 * (3.5 + 15 * k * math.exp(-((x - 14.5) / 7) ** 2))
        terrain(-1, 34, 42, 62, 90, 50, isle, far, 3)
        water = material('water', '#2a1f48', 0, .10, 0, 6, fog=(26, 95, .55))
        n, l = water.node_tree.nodes, water.node_tree.links
        co, mp, tex, bm = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeMapping'), n.new('ShaderNodeTexNoise'), n.new('ShaderNodeBump')
        mp.inputs['Scale'].default_value = (.55, 1.5, 1)
        tex.inputs['Scale'].default_value, tex.inputs['Detail'].default_value = 1.4, 5
        bm.inputs['Strength'].default_value, bm.inputs['Distance'].default_value = .55, .10
        l.new(co.outputs['Object'], mp.inputs[0])
        l.new(mp.outputs[0], tex.inputs['Vector'])
        l.new(tex.outputs[0], bm.inputs['Height'])
        l.new(bm.outputs[0], n['Principled BSDF'].inputs['Normal'])
        mesh('sea', [(-90, -13, 0), (90, -13, 0), (90, FAR - 1.5, 0), (-90, FAR - 1.5, 0)], [(0, 1, 2, 3)], water)

        # the ship, built along the x axis and turned
        hull, sail = material('hull', '#6a3f28', 0, .55, .5, 5, .03, '#432414', (.4, 3, 7), fog=None), material('sail', '#f0dcb8', 0, .85, .22, 2.2, .05, '#e2c9a0', (1, 1, 2.5), fog=None)
        n, l = sail.node_tree.nodes, sail.node_tree.links
        n['Principled BSDF'].inputs['Emission Color'].default_value = (*lin('#ffc890'), 1)
        n['Principled BSDF'].inputs['Emission Strength'].default_value = .16
        parts = []
        ns, nk = 26, 14
        v, f = [], []
        width = lambda t: .62 * max(0, 1 - abs(t) ** (2.6 if t < 0 else 2.0)) ** .75 + .02
        sheer = lambda t: .62 + .52 * abs(t) ** 2.2 + (.22 if t < -.55 else 0)
        for i in range(ns + 1):
            t = -1 + 2 * i / ns
            for j in range(nk + 1):
                a = math.pi * j / nk
                q = abs(math.cos(a)) ** .75 * (1 if math.cos(a) > 0 else -1)
                v.append((t * 1.95 + .22 * t * abs(t) * (1 - math.sin(a)), width(t) * q, sheer(t) - (sheer(t) + .45) * math.sin(a) ** .85))
        f = [(i * (nk + 1) + j, (i + 1) * (nk + 1) + j, (i + 1) * (nk + 1) + j + 1, i * (nk + 1) + j + 1) for i in range(ns) for j in range(nk)]
        o = mesh('hull', v, f, hull, smooth=True)
        w = o.modifiers.new('wall', 'SOLIDIFY')
        w.thickness = .07
        parts.append(o)
        v, f = [], []
        for i in range(ns + 1):
            t = -1 + 2 * i / ns
            v += [(t * 1.9, width(t) * .95, sheer(t) - .22), (t * 1.9, -width(t) * .95, sheer(t) - .22)]
        parts.append(mesh('deck', v, [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(ns)], wood))
        for s in (-1, 1):
            for drop, thick in ((.02, .045), (.26, .03)):
                parts.append(horn([((-1 + 2 * i / 12) * 1.97 * (1 + .05 * abs(-1 + 2 * i / 12)), s * (width(-1 + 2 * i / 12) + .02), sheer(-1 + 2 * i / 12) - drop, thick) for i in range(13)], wood))
        parts.append(lathe([(0, .075), (4.7, .035)], wood, (.10, 0, .1)))
        parts.append(lathe([(0, .06), (3.5, .03)], wood, (-1.15, 0, .3)))
        parts.append(lathe([(0, .055), (1.5, .02)], wood, (1.7, 0, 1.0), (1, 0, .42)))

        def cloth(corners, belly, m=sail, k=16):
            """A sail between the corners a (low left), b (low right), c (high right), d (high left) that the wind fills."""
            a, b, c, d = (Vector(p) for p in corners)
            v = []
            for j in range(k + 1):
                for i in range(k + 1):
                    s, t = i / k, j / k
                    p = (a * (1 - s) + b * s) * (1 - t) + (d * (1 - s) + c * s) * t
                    v.append(p + Vector((.35, -1, 0)) * belly * 1.7 * math.sin(math.pi * s) ** .8 * math.sin(math.pi * (.12 + .80 * t)) ** .8)
            f = [(j * (k + 1) + i, j * (k + 1) + i + 1, (j + 1) * (k + 1) + i + 1, (j + 1) * (k + 1) + i) for j in range(k) for i in range(k)]
            o = mesh('sail', v, f, m, smooth=True)
            w = o.modifiers.new('cloth', 'SOLIDIFY')
            w.thickness = .02
            parts.append(o)

        for x, low, high, wide in ((.10, 1.25, 2.95, 1.12), (.10, 3.05, 4.20, .80), (-1.15, 1.35, 3.0, .74)):
            cloth(((x - wide, -.10, low), (x + wide, -.10, low), (x + wide * .80, -.10, high), (x - wide * .80, -.10, high)), .34)
            parts.append(lathe([(0, .03), (wide * .90, .045), (wide * 1.8, .03)], wood, (x - wide * .90, -.10, high + .03), (1, 0, 0)))
        cloth(((1.05, -.02, 1.45), (2.95, -.02, 1.55), (.22, -.02, 4.35), (.20, -.02, 4.30)), .16)
        flag = material('flag', '#c0392b', 0, .8, .1, fog=None)
        cloth(((.10, 0, 4.62), (-.62, -.05, 4.56), (-.62, -.05, 4.78), (.10, 0, 4.86)), .05, flag, 8)
        for a, b in (((.10, 0, 4.6), (3.0, 0, 1.58)), ((.10, 0, 4.6), (-1.9, 0, 1.4)), ((-1.15, 0, 3.7), (.10, 0, 4.0))):
            parts.append(horn([(*a, .010), (*b, .010)], leather))
        turn = Matrix.Translation((-1.02, .3, -.05)) @ Matrix.Rotation(math.radians(-24), 4, 'Z') @ Matrix.Rotation(math.radians(3), 4, 'X') @ Matrix.Scale(.84, 4)
        bpy.context.view_layer.update()
        for o in parts:
            o.matrix_world = turn @ o.matrix_world
        light = ((.65, -.75, .55), (spot.x / 60, 1, .16))

    elif kind == 'newbalance':  # a pair of scales on a stone, a forest behind it
        disc(.5, .40, .19, '#dfe09a', .92)
        far, mid, soil = material('far', '#3f6a54', rough=.9), material('mid', '#2f5744', rough=.9), material('soil', '#28492f', rough=.95, second='#1b3524')
        tree, stone = material('pine', '#1d4633', rough=.9), material('stone', '#7d8a78', rough=.85, bump=.5, scale_=9, second='#586655')
        mountains(44, 18, 14, 21, far, .10, side=.35)
        mountains(28, 12, 6.0, 14, mid, .15, side=.5)
        ground = lambda x, y: mound(x, y, 0, .1, -.55, -2.0, 2.5, 2.4)
        up = lambda x, y: ground(x, y) + max(0, y - 6) * .03
        terrain(-9, 9, -7, 26, 70, 105, up, soil, 4)
        for z, r_, h in ((-.75, 1.25, .34), (-.41, 1.02, .30), (-.11, .80, .26)):     # the steps of the stone
            lathe([(0, r_), (h, r_)], stone, (0, 0, z), k=8, smooth=False)
        lathe([(0, .52), (.10, .52), (.16, .40), (.30, .22), (.42, .15), (.55, .20), (.66, .12), (2.0, .095), (2.10, .17), (2.22, .17), (2.32, .095), (4.0, .085), (4.10, .16), (4.40, .19), (4.62, .14), (4.72, .05), (4.86, .10), (4.98, .10), (5.12, .01)], gold, (0, 0, .13))
        tilt = .10
        beam = lambda u: Vector((u * 2.05, 0, 4.42 + .20 * math.cos(u * math.pi * .5) - .16 * abs(u) + tilt * u))
        horn([(*beam(u), .035 + .075 * (1 - abs(u))) for u in (-1, -.75, -.5, -.25, 0, .25, .5, .75, 1)], gold)
        ore = material('ore', '#2f7fd8', 0, .12, .1, 4, fog=None)
        fire = material('ember', '#e8641c', 0, .12, .1, 4, fog=None)
        for m, c in ((ore, (.02, .28, 1, 1)), (fire, (1, .16, .01, 1))):
            m.node_tree.nodes['Principled BSDF'].inputs['Emission Color'].default_value = c
            m.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value = .30
        for s, m in ((-1, ore), (1, fire)):
            e = beam(s)
            ring(.10, .032, e + Vector((0, 0, -.10)), (0, 1, 0), gold)
            pan = e + Vector((0, 0, -1.95))
            for i in range(3):
                t = 2 * math.pi * i / 3 + math.pi / 6
                q = pan + Vector((.74 * math.cos(t), .74 * math.sin(t), 0))
                horn([(e.x, e.y, e.z - .18, .016), (q.x, q.y, q.z, .016)], gold)
            k, rows = 48, 12
            v = [(pan.x + .78 * math.cos(p) * math.cos(t), pan.y + .78 * math.cos(p) * math.sin(t), pan.z - .40 * math.sin(p)) for p in [math.pi / 2 * j / rows for j in range(rows)] for t in [2 * math.pi * i / k for i in range(k)]] + [(pan.x, pan.y, pan.z - .40)]
            f = [(j * k + i, j * k + (i + 1) % k, (j + 1) * k + (i + 1) % k, (j + 1) * k + i) for j in range(rows - 1) for i in range(k)] + [((rows - 1) * k + i, (rows - 1) * k + (i + 1) % k, rows * k) for i in range(k)]
            w = mesh('pan', v, f, gold, smooth=True).modifiers.new('wall', 'SOLIDIFY')
            w.thickness = .04
            ring(.78, .042, pan, (0, 0, 1), gold)
            for x, y, h, lean in ((0, 0, .80, 0), (-.28, -.08, .55, -.35), (.28, -.05, .60, .35), (.12, -.30, .42, .15), (-.12, .25, .5, -.1)):
                lathe([(0, .09), (h * .68, .16 * h ** .5), (h, .01)], m, pan + Vector((x, y, -.22)), (lean, -.1, 1), 6, False)
            lamp(pan + Vector((0, -.9, .5)), 14, '#3f8cff' if s < 0 else '#ff7a28')
        for i, (x, y, q, s) in enumerate(((1.7, -.6, -1.2, .5), (-1.75, -.3, -1.15, .55), (-1.1, -1.4, -1.3, .35))):
            boulder((x, y, q), (s, s * .8, s * .6), stone, i + 1)
        forest(-9, 9, 6, 25, 190, 2.0, up, tree, 2)
        forest(-4.2, 4.2, -4.2, -2.6, 15, 2.1, ground, tree, 5, lambda x, y: abs(x) > 1.1)
        forest(-5, 5, 1, 5, 16, 2.0, ground, tree, 9, lambda x, y: abs(x) > 2.6)
        light = ((-.60, -.70, .62), (.2, .9, .55))

    elif kind == 'gothic3':    # a sword in the sand, the mountains of the north behind the desert
        disc(.5, .43, .21, '#f59a3e', 1.0)
        far, mid = material('far', '#9a6a38', rough=.9), material('mid', '#86552a', rough=.9)
        mountains(48, 18, 14.5, 31, far, .10, side=.25)
        mountains(34, 12, 5.8, 17, mid, .14, side=.45)
        sand = material('sand', '#c98f4c', 0, .9, 0, 6, second='#b67c3c')
        n, l = sand.node_tree.nodes, sand.node_tree.links
        co, wave, bm = n.new('ShaderNodeTexCoord'), n.new('ShaderNodeTexWave'), n.new('ShaderNodeBump')
        wave.inputs['Scale'].default_value, wave.inputs['Distortion'].default_value, wave.inputs['Detail'].default_value, wave.inputs['Detail Scale'].default_value = 1.5, 5, 2, .8
        wave.bands_direction = 'Y'
        bm.inputs['Strength'].default_value, bm.inputs['Distance'].default_value = .45, .06
        l.new(co.outputs['Object'], wave.inputs['Vector'])
        l.new(wave.outputs[1], bm.inputs['Height'])
        l.new(bm.outputs[0], n['Principled BSDF'].inputs['Normal'])

        def dune(x, y):
            """Long crests: a gentle side and a steep one."""
            z = 0
            for freq, amp, seed in ((.16, 1.9, 1), (.33, .7, 5)):
                u = y * freq + .35 * x * freq + 1.1 * noise.noise(Vector((x * .12, y * .10, seed)))
                k = u - math.floor(u)
                z += amp * (k / .72 if k < .72 else (1 - k) / .28) ** 1.25
            near = math.exp(-((x / 3.2) ** 2 + ((y - .2) / 2.6) ** 2))
            return (-2.6 + z * .85) * (1 - near) + (-.10 - .10 * (x * .5) ** 2 - .05 * abs(y)) * near
        terrain(-26, 26, -7, 40, 300, 270, dune, sand, 1, True)
        lean = Matrix.Translation((0, 0, -.55)) @ Matrix.Rotation(math.radians(5), 4, 'Y') @ Matrix.Rotation(math.radians(18), 4, 'Z')
        parts = []
        w, t = .36, .11
        v = []
        for z, k in ((0, .86), (4.3, 1.0)):
            v += [(-w * k, 0, z), (-w * k * .30, -t, z), (w * k * .30, -t, z), (w * k, 0, z), (w * k * .30, t, z), (-w * k * .30, t, z)]
        f = [(i, (i + 1) % 6, 6 + (i + 1) % 6, 6 + i) for i in range(6)] + [tuple(range(6)), tuple(range(6, 12))]
        parts.append(mesh('blade', v, f, steel, .012))
        v, f = [], []
        box(v, f, (.10, .25, 3.1), (0, 0, 2.6))
        parts.append(mesh('groove', v, f, iron, .02))
        parts.append(horn([(-1.30, 0, 4.12, .05), (-1.08, 0, 4.22, .13), (-.5, 0, 4.42, .13), (0, 0, 4.42, .20), (.5, 0, 4.42, .13), (1.08, 0, 4.22, .13), (1.30, 0, 4.12, .05)], gold))
        for s in (-1, 1):
            bpy.ops.mesh.primitive_uv_sphere_add(radius=.13, segments=32, ring_count=16, location=(s * 1.28, 0, 4.11))
            bpy.context.object.data.materials.append(gold)
            bpy.ops.object.shade_smooth()
            parts.append(bpy.context.object)
        parts.append(lathe([(0, .13), (.55, .165), (1.15, .12)], leather, (0, 0, 4.55)))
        for i in range(10):
            ring(.150, .030, (0, 0, 4.63 + i * .108), (0, 0, 1), leather)
            parts.append(bpy.context.object)
        parts.append(lathe([(0, .13), (.05, .19), (.10, .19), (.16, .12), (.24, .20), (.40, .29), (.56, .25), (.66, .12), (.70, .02)], gold, (0, 0, 5.68)))
        red = material('stone', '#d83a18', 0, .1, 0, fog=None)
        red.node_tree.nodes['Principled BSDF'].inputs['Emission Color'].default_value = (1, .08, .01, 1)
        red.node_tree.nodes['Principled BSDF'].inputs['Emission Strength'].default_value = .5
        bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=2, radius=.17, location=(0, -.19, 4.42))
        bpy.context.object.scale.y = .5
        bpy.context.object.data.materials.append(red)
        parts.append(bpy.context.object)
        bpy.context.view_layer.update()
        for o in parts:
            o.matrix_world = lean @ o.matrix_world
        stone = material('rock', '#8a5e34', rough=.9, bump=.5, second='#6a4524')
        for i, (x, y, q, s) in enumerate(((1.9, -.9, -.95, .45), (-1.95, .2, -.75, .55), (-1.35, -1.2, -.85, .28))):
            boulder((x, y, q), (s, s * .8, s * .7), stone, i + 1)
        light = ((-.80, -.50, .45), (.3, .9, .35))

    sun(light[0], look['key'][1], look['key'][0], .05)
    sun(light[1], look['rim'][1], look['rim'][0], .05)

    cam = bpy.data.cameras.new('camera')
    cam.lens, cam.shift_y, cam.clip_end = 50, horizon - .5, 400
    o = add('camera', cam)
    o.location = (0, CAM_Y, CAM_Z)
    o.rotation_euler = (math.pi / 2, 0, 0)
    sc.camera = o
    bpy.ops.render.render(write_still=True)


def finish(source):
    """The glow of the bright parts, darker corners and a little grain."""
    import numpy as np
    from PIL import Image
    from scipy.ndimage import gaussian_filter

    a = np.asarray(Image.open(source).convert('RGB')).astype('float32') / 255
    h, w = a.shape[:2]
    hot = a * np.clip((a.max(2, keepdims=True) - .62) / .38, 0, 1)
    glow = sum(k * np.stack([gaussian_filter(hot[..., c], r * w / 640) for c in range(3)], -1) for r, k in ((5, .10), (22, .18), (70, .30)))
    y, x = np.mgrid[0:h, 0:w]
    d = np.sqrt(((x / w - .5) * 1.25) ** 2 + ((y / h - .45) * 1.05) ** 2)[..., None]
    o = (1 - (1 - a) * (1 - np.clip(glow, 0, 1))) * (1 - np.clip(d - .42, 0, 1) * 1.1)
    o += (o * o * (3 - 2 * o) - o) * .25
    o += np.random.default_rng(7).normal(0, .005, (h, w, 1))
    return Image.fromarray((np.clip(o, 0, 1) * 255).round().astype('uint8'), 'RGB')


if __name__ == '__main__' and '--' in sys.argv:
    a = sys.argv[sys.argv.index('--') + 1:]
    render(a[0], str(Path(a[1]).resolve() / (a[0] + '.png')), *(float(v) if '.' in v else int(v) for v in a[2:4]))
elif __name__ == '__main__':
    covers = Path(__file__).resolve().parent.parent / 'android' / 'launcher-assets' / 'covers'
    for name in COVERS:
        if (Path(sys.argv[1]) / (name + '.png')).exists():
            finish(Path(sys.argv[1]) / (name + '.png')).save(covers / (name + '.webp'), quality=88, method=6)
