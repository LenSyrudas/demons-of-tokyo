"""Bespoke hero-art authoring pipeline for Demons of Tokyo.

Run headless with Blender 5.1:

    blender --background --python pipeline/art/blender_bespoke_assets.py

The script procedurally models three bespoke hero assets at real-world metre
scale, exports one FBX per asset into pipeline/art/export/, and writes
pipeline/art/export/bespoke_manifest.json.  build_unreal.py imports every
manifest entry into /Game/Bespoke, replaces the FBX material slots with the
game's kit materials by slot name, adds box collision, and spawns them in
Neo-Kyoto (see ensure_bespoke_art + spawn_flagship_district).

Asset design notes
------------------
* hero_pagoda     - 5-tier pagoda: stone plinth + steps, red lacquer bodies,
                    balconies/railings, curved hipped roofs with upturned
                    corners (closed top/bottom shells), glowing windows,
                    hanging lanterns, metal finial.  ~22 m tall.
* hero_ramen_stall- open-front night-market ramen stall: counter, stools,
                    pots, back shelves/bottles, menu board, noren curtains,
                    striped awning, lanterns, neon signage.  Front is -Y.
* hero_vending    - Japanese vending machine with lit product window, coin
                    panel, pickup slot and roof sign.  Front is -Y.

Material slots are named with the exact build_unreal kit keys (m_wood,
m_accentred, ...) so apply_kit_materials() wires the real PBR/emissive
materials automatically.
"""
import bmesh
import bpy
import json
import math
import os
import time

HERE = os.path.dirname(os.path.abspath(__file__))
WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT') or os.path.abspath(os.path.join(HERE, '..', '..'))
EXPORT_DIR = os.path.join(WORKSPACE_ROOT, 'pipeline', 'art', 'export')
os.makedirs(EXPORT_DIR, exist_ok=True)

# Viewport/FBX preview colours only; Unreal replaces these with kit materials.
PALETTE = {
    'm_wood': (0.20, 0.10, 0.05, 1.0),
    'm_roof': (0.06, 0.06, 0.07, 1.0),
    'm_accentred': (0.55, 0.05, 0.04, 1.0),
    'm_accentyellow': (0.72, 0.52, 0.05, 1.0),
    'm_concrete_stone': (0.42, 0.40, 0.36, 1.0),
    'm_concrete_dark': (0.16, 0.17, 0.19, 1.0),
    'm_metal': (0.28, 0.30, 0.34, 1.0),
    'm_lamp': (1.0, 0.78, 0.42, 1.0),
    'm_bodywhite': (0.72, 0.72, 0.76, 1.0),
    'm_neon_pink': (1.0, 0.08, 0.55, 1.0),
    'm_neon_cyan': (0.05, 0.80, 1.0, 1.0),
    'm_neon_amber': (1.0, 0.52, 0.08, 1.0),
    'm_neon_green': (0.12, 1.0, 0.42, 1.0),
    'm_neon_board': (0.03, 0.02, 0.05, 1.0),
    'm_clothc': (0.08, 0.14, 0.30, 1.0),
    'm_clothd': (0.04, 0.04, 0.05, 1.0),
}

_materials = {}


def mat(key):
    if key in _materials:
        return _materials[key]
    m = bpy.data.materials.new(key)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get('Principled BSDF')
    col = PALETTE.get(key, (0.5, 0.5, 0.5, 1.0))
    if bsdf is not None:
        try:
            bsdf.inputs['Base Color'].default_value = col
            bsdf.inputs['Roughness'].default_value = 0.55
            if key.startswith('m_neon_') or key == 'm_lamp':
                bsdf.inputs['Emission Color'].default_value = col
                bsdf.inputs['Emission Strength'].default_value = 4.0
        except Exception:
            pass
    m.diffuse_color = col
    _materials[key] = m
    return m


def _apply_rot_scale(ob, rot=None):
    if rot is not None:
        ob.rotation_euler = rot
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)


def _paint(ob, mat_key):
    ob.data.materials.clear()
    ob.data.materials.append(mat(mat_key))
    return ob


def box(parts, loc, size, mat_key, rot=None, name='box'):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    ob.scale = size
    _apply_rot_scale(ob, rot)
    _paint(ob, mat_key)
    parts.append(ob)
    return ob


def cyl(parts, loc, radius, depth, mat_key, verts=12, rot=None, scale=None, name='cyl'):
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    if scale is not None:
        ob.scale = scale
    _apply_rot_scale(ob, rot)
    _paint(ob, mat_key)
    parts.append(ob)
    return ob


def cone(parts, loc, r1, r2, depth, mat_key, verts=12, rot=None, name='cone'):
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=depth, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    _apply_rot_scale(ob, rot)
    _paint(ob, mat_key)
    parts.append(ob)
    return ob


def sphere(parts, loc, radius, mat_key, segs=12, rings=8, scale=None, name='sphere'):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segs, ring_count=rings, radius=radius, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    if scale is not None:
        ob.scale = scale
    _apply_rot_scale(ob, None)
    _paint(ob, mat_key)
    parts.append(ob)
    return ob


def roof_shell(parts, top_x, top_y, eave_x, eave_y, z_top, z_eave, lift, thickness, mat_key,
               name='roof', seg=8):
    """Curved hipped roof as a closed shell (top, underside, inner + outer fascia).

    The eave edges rise toward the four corners by `lift` (upturned pagoda
    corners).  `top_x/top_y` is the flat crown half-size, `eave_x/eave_y` the
    overhanging eave half-size.  Closed geometry keeps both the top and the
    underside visible from ground level with single-sided materials.
    """
    corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    verts = []
    faces = []

    def addv(v):
        verts.append(v)
        return len(verts) - 1

    for i in range(4):
        ax, ay = corners[i]
        bx, by = corners[(i + 1) % 4]
        top_pts, top_bot, eave_top, eave_bot = [], [], [], []
        for j in range(seg + 1):
            t = j / float(seg)
            cx = ax + (bx - ax) * t
            cy = ay + (by - ay) * t
            corner_lift = lift * (abs(2.0 * t - 1.0) ** 3)
            top_pts.append(addv((cx * top_x, cy * top_y, z_top)))
            top_bot.append(addv((cx * top_x, cy * top_y, z_top - thickness)))
            eave_top.append(addv((cx * eave_x, cy * eave_y, z_eave + corner_lift)))
            eave_bot.append(addv((cx * eave_x, cy * eave_y, z_eave + corner_lift - thickness)))
        for j in range(seg):
            faces.append((top_pts[j], top_pts[j + 1], eave_top[j + 1], eave_top[j]))
            faces.append((top_bot[j], eave_bot[j], eave_bot[j + 1], top_bot[j + 1]))
            faces.append((eave_top[j], eave_top[j + 1], eave_bot[j + 1], eave_bot[j]))
            faces.append((top_pts[j], top_bot[j], top_bot[j + 1], top_pts[j + 1]))

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    ob = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(ob)
    _paint(ob, mat_key)
    parts.append(ob)
    return ob


def join_parts(parts, name):
    bpy.ops.object.select_all(action='DESELECT')
    for ob in parts:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    ob = bpy.context.active_object
    ob.name = name
    bpy.context.scene.cursor.location = (0.0, 0.0, 0.0)
    bpy.ops.object.origin_set(type='ORIGIN_CURSOR')
    return ob


def mesh_stats(ob):
    mesh = ob.data
    mesh.calc_loop_triangles()
    xs = [v.co.x for v in mesh.vertices]
    ys = [v.co.y for v in mesh.vertices]
    zs = [v.co.z for v in mesh.vertices]
    return {
        'vertices': len(mesh.vertices),
        'triangles': len(mesh.loop_triangles),
        'materials': [m.name for m in mesh.materials],
        'bounds_m': {
            'min': [round(min(xs), 2), round(min(ys), 2), round(min(zs), 2)],
            'max': [round(max(xs), 2), round(max(ys), 2), round(max(zs), 2)],
        },
    }


def export_fbx(ob, filename):
    path = os.path.join(EXPORT_DIR, filename)
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.export_scene.fbx(
        filepath=path,
        use_selection=True,
        apply_scale_options='FBX_SCALE_ALL',
        use_mesh_modifiers=True,
        object_types={'MESH'},
        mesh_smooth_type='FACE',
        add_leaf_bones=False,
    )
    return path


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    _materials.clear()


# ---------------------------------------------------------------------------
# hero_pagoda
# ---------------------------------------------------------------------------
def build_pagoda():
    parts = []
    base_half = 6.25
    base_h = 0.8
    box(parts, (0, 0, base_h / 2), (base_half * 2, base_half * 2, base_h), 'm_concrete_stone', name='plinth')

    # Broad stone steps on all four sides (3 treads down to ground).
    for side in range(4):
        dx, dy = [(0, -1), (1, 0), (0, 1), (-1, 0)][side]
        for k in range(3):
            h = base_h * (1.0 - (k + 1) / 3.6)
            dist = base_half + 0.20 + k * 0.40
            loc = (dx * dist, dy * dist, h / 2)
            size = (3.8, 0.42, h) if dy != 0 else (0.42, 3.8, h)
            box(parts, loc, size, 'm_concrete_stone', name='step')

    tiers = [(7.4, 2.70), (6.4, 2.55), (5.5, 2.40), (4.7, 2.30), (4.0, 2.20)]
    z = base_h
    for ti, (w, h) in enumerate(tiers):
        bw = w - 1.10
        floor_z = z + 0.10
        # Balcony deck + red lacquer body + dark corner posts + timber bands.
        box(parts, (0, 0, floor_z), (w + 1.30, w + 1.30, 0.20), 'm_wood', name='balcony')
        body_z0 = floor_z + 0.10
        box(parts, (0, 0, body_z0 + h / 2), (bw, bw, h), 'm_accentred', name='body')
        for sx in (-1, 1):
            for sy in (-1, 1):
                box(parts, (sx * (bw / 2 - 0.10), sy * (bw / 2 - 0.10), body_z0 + h / 2),
                    (0.34, 0.34, h), 'm_roof', name='corner_post')
        box(parts, (0, 0, body_z0 + 0.16), (bw + 0.18, bw + 0.18, 0.28), 'm_wood', name='band_low')
        box(parts, (0, 0, body_z0 + h - 0.16), (bw + 0.24, bw + 0.24, 0.28), 'm_wood', name='band_high')

        # Window bays: dark recess + three glowing vertical slits per side.
        face = bw / 2 + 0.03
        for side in range(4):
            dx, dy = [(0, -1), (1, 0), (0, 1), (-1, 0)][side]
            cx, cy = dx * face, dy * face
            long_size = (bw * 0.62, 0.07, h * 0.46) if dy != 0 else (0.07, bw * 0.62, h * 0.46)
            box(parts, (cx, cy, body_z0 + h * 0.52), long_size, 'm_roof', name='window_recess')
            for wi in (-1, 0, 1):
                off = wi * bw * 0.16
                sx_off, sy_off = (off, 0.0) if dy != 0 else (0.0, off)
                slit = (bw * 0.085, 0.05, h * 0.30) if dy != 0 else (0.05, bw * 0.085, h * 0.30)
                pos = (cx + dx * 0.05 + sx_off, cy + dy * 0.05 + sy_off, body_z0 + h * 0.52)
                box(parts, pos, slit, 'm_lamp', name='window_glow')
            if ti == 0 and side == 0:
                # Front entrance doors on the ground tier.
                box(parts, (0, -(face + 0.07), body_z0 + 0.95), (1.35, 0.08, 1.90), 'm_roof', name='door')
                for sx in (-1, 1):
                    box(parts, (sx * 0.68, -(face + 0.10), body_z0 + 0.95), (0.09, 0.07, 1.90),
                        'm_lamp', name='door_glow')

        # Balcony railings: posts around the deck + top rails.
        rail_half = w / 2 + 0.58
        rail_z = floor_z + 0.10 + 0.38
        for side in range(4):
            dx, dy = [(0, -1), (1, 0), (0, 1), (-1, 0)][side]
            for pi in range(5):
                t = -1.0 + pi * 0.5
                px = t * rail_half if dy != 0 else dx * rail_half
                py = dy * rail_half if dy != 0 else t * rail_half
                box(parts, (px, py, rail_z), (0.10, 0.10, 0.72), 'm_wood', name='rail_post')
            rail_size = (rail_half * 2 + 0.12, 0.11, 0.11) if dy != 0 else (0.11, rail_half * 2 + 0.12, 0.11)
            box(parts, (dx * rail_half, dy * rail_half, floor_z + 0.10 + 0.74), rail_size, 'm_wood', name='rail_top')

        # Bracket ring + curved hipped roof with upturned corners.
        eave_half = w / 2 + 1.35
        roof_top_z = body_z0 + h + 1.05
        roof_eave_z = body_z0 + h + 0.02
        box(parts, (0, 0, roof_eave_z + 0.02), (bw + 0.75, bw + 0.75, 0.16), 'm_wood', name='eave_bracket')
        roof_shell(parts, bw * 0.30, bw * 0.30, eave_half, eave_half,
                   roof_top_z, roof_eave_z, 0.62, 0.18, 'm_roof', name=f'roof_{ti}', seg=8)

        # Four hanging lanterns under the lifted corners.
        lantern_r = 0.26
        lantern_z = roof_eave_z + 0.62 * 0.55 - 0.42
        for sx in (-1, 1):
            for sy in (-1, 1):
                lx, ly = sx * eave_half * 0.72, sy * eave_half * 0.72
                sphere(parts, (lx, ly, lantern_z), lantern_r, 'm_lamp', segs=10, rings=6,
                       scale=(1.0, 1.0, 1.18), name='lantern')
                cyl(parts, (lx, ly, lantern_z + lantern_r * 1.18 + 0.04), lantern_r * 0.55, 0.10,
                    'm_roof', verts=8, name='lantern_cap')
                cyl(parts, (lx, ly, lantern_z - lantern_r * 1.18 - 0.04), lantern_r * 0.45, 0.08,
                    'm_roof', verts=8, name='lantern_cap')
                cyl(parts, (lx, ly, lantern_z - lantern_r * 1.18 - 0.22), 0.035, 0.28,
                    'm_accentyellow', verts=6, name='lantern_tassel')
                box(parts, (lx, ly, roof_eave_z + 0.30), (0.04, 0.04, 0.62), 'm_metal', name='lantern_chain')

        z = body_z0 + h + 0.86

    # Metal finial + glowing orb + spire.
    top_z = z + 0.20
    cyl(parts, (0, 0, top_z + 0.10), 0.46, 0.24, 'm_metal', verts=12, name='finial_base')
    cyl(parts, (0, 0, top_z + 1.15), 0.15, 2.10, 'm_metal', verts=10, name='finial_spire')
    for rz in (0.55, 1.20, 1.85):
        cyl(parts, (0, 0, top_z + rz), 0.52 - rz * 0.12, 0.10, 'm_metal', verts=12, name='finial_ring')
    sphere(parts, (0, 0, top_z + 2.40), 0.32, 'm_lamp', segs=12, rings=8, name='finial_orb')
    cone(parts, (0, 0, top_z + 3.05), 0.20, 0.02, 0.95, 'm_metal', verts=10, name='finial_tip')

    return join_parts(parts, 'Hero_Pagoda')


# ---------------------------------------------------------------------------
# hero_ramen_stall
# ---------------------------------------------------------------------------
def build_ramen_stall():
    parts = []
    # Platform.
    box(parts, (0, 0, 0.08), (4.8, 2.8, 0.16), 'm_wood', name='platform')
    # Posts.
    for sx in (-2.25, 2.25):
        for sy in (-1.25, 1.25):
            box(parts, (sx, sy, 1.58), (0.16, 0.16, 3.0), 'm_wood', name='post')
    # Back wall + side lower panels + shelves.
    box(parts, (0, 1.27, 1.35), (4.4, 0.12, 2.40), 'm_concrete_dark', name='back_wall')
    # Timber trim strips frame the dark back wall behind the shelves.
    for tx in (-2.05, 2.05):
        box(parts, (tx, 1.19, 1.35), (0.12, 0.06, 2.40), 'm_wood', name='back_trim')
    box(parts, (0, 1.19, 2.48), (4.4, 0.06, 0.14), 'm_wood', name='back_trim_top')
    for sx in (-2.25, 2.25):
        box(parts, (sx, 0.0, 0.95), (0.10, 2.40, 1.55), 'm_roof', name='side_panel')
    for sz in (1.35, 1.80, 2.25):
        box(parts, (0, 1.12, sz), (3.8, 0.22, 0.07), 'm_wood', name='shelf')
    # Bottles on the shelves.
    bottle_mats = ('m_neon_green', 'm_neon_amber', 'm_metal', 'm_neon_cyan', 'm_accentred')
    for row, sz in enumerate((1.35, 1.80, 2.25)):
        for bi in range(7):
            bx = -1.62 + bi * 0.54
            bm = bottle_mats[(row + bi) % len(bottle_mats)]
            cyl(parts, (bx, 1.02, sz + 0.18), 0.075, 0.28, bm, verts=8, name='bottle')
            cyl(parts, (bx, 1.02, sz + 0.35), 0.035, 0.10, 'm_metal', verts=6, name='bottle_neck')
    # Menu board with glowing text bars.
    box(parts, (0, 1.16, 2.66), (1.85, 0.08, 0.72), 'm_neon_board', name='menu_board')
    for row in range(4):
        box(parts, (-0.45 + (row % 2) * 0.25, 1.10, 2.86 - row * 0.14),
            (0.70 - (row % 2) * 0.18, 0.05, 0.055), 'm_neon_amber' if row % 2 == 0 else 'm_neon_cyan',
            name='menu_text')
    for row in range(4):
        box(parts, (0.55, 1.10, 2.86 - row * 0.14), (0.28, 0.05, 0.055), 'm_neon_pink', name='menu_price')

    # Counter + top + neon front stripes.
    box(parts, (0, -0.92, 0.62), (4.30, 0.62, 0.95), 'm_wood', name='counter')
    box(parts, (0, -0.92, 1.15), (4.52, 0.80, 0.10), 'm_concrete_stone', name='counter_top')
    box(parts, (0, -1.245, 0.82), (3.70, 0.05, 0.11), 'm_neon_amber', name='counter_neon')
    box(parts, (0, -1.245, 0.58), (2.50, 0.05, 0.07), 'm_neon_pink', name='counter_neon')
    # Counter front slats.
    for sx in (-2.0, -1.0, 0.0, 1.0, 2.0):
        box(parts, (sx, -1.25, 0.62), (0.07, 0.04, 0.95), 'm_roof', name='counter_slat')
    # Pots + lids on the counter.
    for px in (-1.35, -0.05, 1.25):
        cyl(parts, (px, -0.92, 1.38), 0.27, 0.36, 'm_metal', verts=12, name='pot')
        cyl(parts, (px, -0.92, 1.58), 0.29, 0.05, 'm_metal', verts=12, name='pot_lid')
        cyl(parts, (px, -0.92, 1.64), 0.05, 0.08, 'm_roof', verts=8, name='pot_knob')
    # Bowls stacked at the right side of the counter.
    for bi in range(3):
        cyl(parts, (1.95, -0.78, 1.24 + bi * 0.07), 0.13, 0.06, 'm_bodywhite', verts=10, name='bowl')

    # Stools in front of the counter.
    for sx in (-1.55, -0.52, 0.52, 1.55):
        cyl(parts, (sx, -1.86, 0.34), 0.20, 0.66, 'm_accentred', verts=10, name='stool_leg')
        cyl(parts, (sx, -1.86, 0.70), 0.27, 0.09, 'm_wood', verts=12, name='stool_seat')

    # Roof shell + striped awning valance.
    roof_shell(parts, 2.0, 0.80, 2.72, 1.70, 3.38, 2.95, 0.10, 0.12, 'm_roof', name='stall_roof', seg=4)
    box(parts, (0, -1.70, 2.82), (5.0, 0.07, 0.34), 'm_accentred', name='awning_valance')
    for k in range(6):
        box(parts, (-2.1 + k * 0.84, -1.735, 2.82), (0.30, 0.04, 0.34), 'm_accentyellow', name='awning_stripe')
    # Noren curtain rod + cloth strips across the open front.
    cyl(parts, (0, -1.42, 2.70), 0.04, 4.4, 'm_metal', verts=8, rot=(0, math.pi / 2, 0), name='noren_rod')
    for k in range(6):
        nx = -1.80 + k * 0.72
        nm = 'm_clothc' if k % 2 == 0 else 'm_accentred'
        box(parts, (nx, -1.43, 2.36), (0.60, 0.045, 0.62), nm, name='noren')
        box(parts, (nx, -1.46, 2.36), (0.30, 0.02, 0.09), 'm_bodywhite', name='noren_mark')

    # Hanging chochin lanterns + chains.
    for lx in (-1.65, 0.0, 1.65):
        cyl(parts, (lx, -1.55, 2.24), 0.21, 0.52, 'm_lamp', verts=12, name='lantern')
        cyl(parts, (lx, -1.55, 2.52), 0.13, 0.08, 'm_roof', verts=10, name='lantern_cap')
        cyl(parts, (lx, -1.55, 1.96), 0.13, 0.08, 'm_roof', verts=10, name='lantern_cap')
        box(parts, (lx, -1.55, 2.80), (0.035, 0.035, 0.55), 'm_metal', name='lantern_chain')

    # Roof neon sign board.
    box(parts, (0, -1.30, 3.58), (2.9, 0.08, 0.44), 'm_neon_board', name='roof_sign')
    box(parts, (0, -1.35, 3.58), (2.5, 0.04, 0.08), 'm_neon_pink', name='roof_sign_neon')
    box(parts, (-0.75, -1.35, 3.70), (0.9, 0.04, 0.06), 'm_neon_cyan', name='roof_sign_neon')
    box(parts, (0.65, -1.35, 3.46), (0.95, 0.04, 0.06), 'm_neon_amber', name='roof_sign_neon')

    return join_parts(parts, 'Hero_RamenStall')


# ---------------------------------------------------------------------------
# hero_vending
# ---------------------------------------------------------------------------
def build_vending():
    parts = []
    box(parts, (0, 0, 0.05), (1.18, 0.86, 0.10), 'm_metal', name='plinth')
    box(parts, (0, 0, 1.06), (1.10, 0.78, 1.92), 'm_bodywhite', name='cabinet')
    # Side accent stripes.
    for sx in (-0.556, 0.556):
        box(parts, (sx, 0, 1.30), (0.025, 0.66, 1.20), 'm_accentred', name='side_stripe')
        box(parts, (sx, 0, 0.62), (0.025, 0.70, 0.10), 'm_neon_cyan', name='side_neon')
    # Front display window with 3 rows x 4 glowing products.
    box(parts, (0, -0.405, 1.36), (0.94, 0.05, 1.08), 'm_metal', name='front_panel')
    box(parts, (-0.06, -0.435, 1.52), (0.78, 0.03, 0.68), 'm_neon_board', name='display_window')
    product_mats = ('m_neon_cyan', 'm_neon_amber', 'm_neon_pink', 'm_neon_green')
    for row in range(3):
        pz = 1.28 + row * 0.21
        box(parts, (-0.06, -0.452, pz - 0.105), (0.74, 0.03, 0.035), 'm_neon_cyan', name='shelf_glow')
        for col in range(4):
            px = -0.33 + col * 0.18
            pm = product_mats[(row * 2 + col) % len(product_mats)]
            box(parts, (px, -0.458, pz), (0.11, 0.045, 0.15), pm, name='product')
            box(parts, (px, -0.486, pz + 0.025), (0.08, 0.02, 0.04), 'm_bodywhite', name='product_label')
    # Coin / selection panel.
    box(parts, (0.31, -0.425, 0.88), (0.24, 0.05, 0.46), 'm_neon_board', name='coin_panel')
    box(parts, (0.31, -0.455, 1.00), (0.16, 0.03, 0.08), 'm_lamp', name='price_display')
    box(parts, (0.31, -0.455, 0.86), (0.04, 0.035, 0.10), 'm_metal', name='coin_slot')
    cyl(parts, (0.31, -0.46, 0.72), 0.045, 0.04, 'm_accentred', verts=10, rot=(math.pi / 2, 0, 0), name='coin_return')
    # Pickup slot.
    box(parts, (-0.06, -0.425, 0.42), (0.62, 0.05, 0.22), 'm_neon_board', name='pickup_slot')
    box(parts, (-0.06, -0.455, 0.46), (0.54, 0.03, 0.06), 'm_neon_amber', name='pickup_glow')
    # Roof sign.
    box(parts, (0, -0.10, 2.10), (1.14, 0.62, 0.22), 'm_accentred', name='roof_sign')
    box(parts, (0, -0.42, 2.10), (0.92, 0.04, 0.09), 'm_neon_cyan', name='roof_sign_neon')
    box(parts, (0, -0.42, 1.99), (0.60, 0.04, 0.05), 'm_neon_pink', name='roof_sign_neon')
    # Top vent grille.
    for k in range(4):
        box(parts, (-0.27 + k * 0.18, 0.16, 2.225), (0.10, 0.28, 0.025), 'm_metal', name='vent')

    return join_parts(parts, 'Hero_Vending')


ASSETS = (
    ('hero_pagoda', 'Hero_Pagoda', build_pagoda),
    ('hero_ramen_stall', 'Hero_RamenStall', build_ramen_stall),
    ('hero_vending', 'Hero_Vending', build_vending),
)


def main():
    started = time.time()
    manifest = {
        'version': 1,
        'generated_by': 'pipeline/art/blender_bespoke_assets.py',
        'blender_version': bpy.app.version_string,
        'assets': {},
    }
    for name, obj_name, builder in ASSETS:
        reset_scene()
        ob = builder()
        if ob.name != obj_name:
            ob.name = obj_name
        stats = mesh_stats(ob)
        fbx_path = export_fbx(ob, name + '.fbx')
        rel = os.path.relpath(fbx_path, WORKSPACE_ROOT).replace('\\', '/')
        manifest['assets'][name] = {
            'file': rel,
            'object': obj_name,
            'vertex_count': stats['vertices'],
            'triangle_count': stats['triangles'],
            'materials': stats['materials'],
            'bounds_m': stats['bounds_m'],
        }
        print('BESPOKE ART: %s -> %s (%d verts, %d tris, %d materials)'
              % (name, rel, stats['vertices'], stats['triangles'], len(stats['materials'])))

    manifest_path = os.path.join(EXPORT_DIR, 'bespoke_manifest.json')
    with open(manifest_path, 'w', encoding='utf-8') as fh:
        json.dump(manifest, fh, indent=2)
    print('BESPOKE ART: wrote %s in %.1fs' % (manifest_path, time.time() - started))


if __name__ == '__main__':
    main()
