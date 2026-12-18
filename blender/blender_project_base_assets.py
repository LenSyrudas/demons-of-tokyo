"""Procedural Blender scene builder for Demons of Tokyo.

Builds the terrain, scenic features (coast, river, island, mountains, hills),
chapter city districts (street grids, intersections with lane markings and
crosswalks, sidewalks, street lamps, trees, traffic lights, parked cars, a
central park plaza and an outer building ring), the highway ring/spokes and the
shinkansen line, a detailed building kit (towers, mid-rise, warehouses, temple,
houses, shops, apartments), detailed vehicles, rigged humanoid characters and
the task props for the 20.97152 x 20.97152 km world (UE_OLD_WORLD_MAX =
2,097,152 cm, Unreal's per-level world ceiling without Large World
Coordinates). Exports one FBX per FBX_MANIFEST entry into blender/fbx_export/
plus manifest.json (chapters, building placements, obstacles).

Blender units are metres; the terrain plane is 20,971 m and coordinates are
centred on the origin. CHAPTER_ZONES are declared in kilometres and converted
to metres here; build_unreal.py spawns the chapter actors from the same
kilometre table.
"""
import bpy
import bmesh
import os
import math
import json
import random
from mathutils import Vector

WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT', os.getcwd())
FBX_EXPORT_DIR = os.path.join(WORKSPACE_ROOT, 'blender', 'fbx_export')
os.makedirs(FBX_EXPORT_DIR, exist_ok=True)

# World is Unreal's per-level ceiling without Large World Coordinates:
# UE_OLD_WORLD_MAX = 2,097,152 cm = 20.97152 km across. Blender units are
# metres, so the terrain plane is 20,971 m and coordinates are centred on 0.
MAP_SIZE_KM = 20.97152
MAP_SIZE = 20971.0  # metres (20.97152 km across)

# Chapter zone centres in kilometres, centred on the origin. Must match
# build_unreal.CHAPTER_ZONES.
CHAPTER_ZONE_KM = [
    (0.0, 0.0, 'Neo-Kyoto'),
    (-2.5, 1.5, 'Yakuza_Territory'),
    (2.5, 1.5, 'Underground_Racing'),
    (-2.5, -1.5, 'Corporate_Espionage'),
    (2.5, -1.5, 'Coastal_Heist'),
    (0.0, 3.5, 'Mountain_Retreat'),
    (-3.5, 0.0, 'Cyber_District'),
    (3.5, 0.0, 'Final_Confrontation'),
]

# Shared FBX asset manifest (workspace-relative paths). Both Blender producers
# must declare exactly this manifest; build_unreal.py imports these files.
FBX_MANIFEST = {
    'characters': [
        'blender/fbx_export/player_character.fbx',
        'blender/fbx_export/npcs.fbx',
        'blender/fbx_export/npc_civilian.fbx',
        'blender/fbx_export/npc_yakuza.fbx',
        'blender/fbx_export/npc_racer.fbx',
        'blender/fbx_export/npc_boss.fbx',
    ],
    'city': ['blender/fbx_export/city_assets.fbx'],
    'buildings': [
        'blender/fbx_export/bld_tower.fbx',
        'blender/fbx_export/bld_midrise.fbx',
        'blender/fbx_export/bld_warehouse.fbx',
        'blender/fbx_export/bld_temple.fbx',
        'blender/fbx_export/bld_house.fbx',
        'blender/fbx_export/bld_shop.fbx',
        'blender/fbx_export/bld_apartment.fbx',
    ],
    'other': ['blender/fbx_export/task_1.fbx', 'blender/fbx_export/task_2.fbx', 'blender/fbx_export/task_5.fbx', 'blender/fbx_export/task_6.fbx', 'blender/fbx_export/task_7.fbx'],
    'terrain': ['blender/fbx_export/terrain.fbx', 'blender/fbx_export/terrain_features.fbx', 'blender/fbx_export/terrain_mountains.fbx'],
    'vehicles': ['blender/fbx_export/vehicles.fbx', 'blender/fbx_export/car_sedan.fbx', 'blender/fbx_export/car_sports.fbx', 'blender/fbx_export/car_truck.fbx', 'blender/fbx_export/car_police.fbx'],
}

# Building kit: type -> (fbx filename, footprint_x_m, footprint_y_m).
BUILDING_TYPES = {
    'tower': ('bld_tower.fbx', 28.0, 28.0),
    'midrise': ('bld_midrise.fbx', 22.0, 18.0),
    'warehouse': ('bld_warehouse.fbx', 30.0, 18.0),
    'temple': ('bld_temple.fbx', 24.0, 18.0),
    'house': ('bld_house.fbx', 12.0, 10.0),
    'shop': ('bld_shop.fbx', 16.0, 12.0),
    'apartment': ('bld_apartment.fbx', 18.0, 14.0),
}

# ---------------------------------------------------------------------------
# City layout constants (zone-local metres, centred on a chapter zone centre)
# ---------------------------------------------------------------------------
CITY_LINES_M = (-650.0, -520.0, -390.0, 390.0, 520.0, 650.0)
ROAD_HALF_M = 8.0
SIDEWALK_W_M = 3.5
CITY_EDGE_M = 665.0
CORRIDOR_HALF_M = ROAD_HALF_M + SIDEWALK_W_M      # 11.5 m road + sidewalk
PLAZA_HALF_M = 390.0 - CORRIDOR_HALF_M            # 378.5 m
BLOCK_MARGIN_M = 2.0
ZONE_RING_R0, ZONE_RING_R1 = 704.0, 716.0          # parkway around each city
OUTER_BUILDING_RADIUS_M = 950.0
FOUNTAIN = (-130.0, -30.0)
STATUE = (185.0, 55.0)

# Deterministic building pools per zone (towers downtown, warehouses at the
# docks/Yakuza yards, temples + houses in the mountain retreat...).
ZONE_CORNER_POOL = {
    1: ['tower', 'tower', 'midrise', 'midrise', 'apartment', 'apartment', 'shop', 'shop', 'house'],
    2: ['warehouse', 'warehouse', 'warehouse', 'apartment', 'shop', 'house', 'house'],
    3: ['midrise', 'midrise', 'apartment', 'shop', 'shop', 'warehouse', 'house'],
    4: ['tower', 'tower', 'midrise', 'midrise', 'apartment', 'shop', 'house'],
    5: ['warehouse', 'warehouse', 'midrise', 'shop', 'apartment', 'house', 'house'],
    6: ['house', 'house', 'shop', 'apartment', 'midrise', 'temple', 'shop'],
    7: ['tower', 'tower', 'tower', 'apartment', 'midrise', 'shop', 'midrise'],
    8: ['tower', 'tower', 'tower', 'midrise', 'midrise', 'apartment', 'shop'],
}
ZONE_STRIP_POOL = {
    1: ['shop', 'shop', 'midrise', 'apartment', 'tower', 'shop', 'tower'],
    2: ['shop', 'warehouse', 'house', 'apartment', 'shop', 'midrise'],
    3: ['shop', 'midrise', 'apartment', 'house', 'shop', 'tower'],
    4: ['shop', 'tower', 'midrise', 'apartment', 'shop', 'apartment'],
    5: ['shop', 'warehouse', 'apartment', 'house', 'shop', 'midrise'],
    6: ['shop', 'house', 'house', 'temple', 'midrise', 'shop'],
    7: ['shop', 'tower', 'apartment', 'midrise', 'tower', 'shop'],
    8: ['shop', 'tower', 'tower', 'midrise', 'apartment', 'shop'],
}
ZONE_RING_POOL = {
    1: ['warehouse', 'house', 'warehouse', 'shop', 'house', 'apartment', 'midrise'],
    2: ['warehouse', 'warehouse', 'house', 'house', 'shop', 'apartment', 'warehouse'],
    3: ['warehouse', 'house', 'shop', 'midrise', 'apartment', 'house'],
    4: ['warehouse', 'house', 'apartment', 'shop', 'house', 'midrise'],
    5: ['warehouse', 'warehouse', 'shop', 'house', 'apartment', 'warehouse'],
    6: ['house', 'house', 'shop', 'house', 'temple', 'shop', 'house'],
    7: ['warehouse', 'apartment', 'shop', 'house', 'midrise', 'apartment'],
    8: ['warehouse', 'apartment', 'shop', 'house', 'midrise', 'house'],
}

# Points that must stay free of buildings / props: known spawn markers (km
# offsets from any zone centre), the Vehicle_0 drive-test line and every
# mission target / race checkpoint from the generated chapters.json.
_MARKER_OFFSETS_KM = (
    (0.0, 0.0), (0.25, 0.25), (-0.25, 0.25), (0.25, -0.25), (-0.25, -0.25),
    (0.3, -0.3), (-0.3, 0.3), (0.1, 0.1), (-0.1, 0.15), (0.15, -0.1),
    (0.33, -0.3), (0.36, -0.3), (0.39, -0.3), (0.42, -0.3),
)


def _chapter_keep_clear_points():
    pts = []
    for zx, zy, _n in CHAPTER_ZONE_KM:
        for dx, dy in _MARKER_OFFSETS_KM:
            pts.append((round(zx + dx, 4), round(zy + dy, 4)))
    path = os.path.join(WORKSPACE_ROOT, 'unreal_project', 'Content', 'Data', 'chapters.json')
    if os.path.isfile(path):
        try:
            with open(path, encoding='utf-8') as fh:
                data = json.load(fh)
            for ch in data.get('chapters', []):
                for m in ch.get('missions', []):
                    t = m.get('target')
                    if isinstance(t, dict):
                        pts.append((round(float(t.get('x', 0.0)), 4), round(float(t.get('y', 0.0)), 4)))
                    for cp in m.get('checkpoints') or []:
                        if isinstance(cp, dict):
                            pts.append((round(float(cp.get('x', 0.0)), 4), round(float(cp.get('y', 0.0)), 4)))
        except Exception:
            pass
    return sorted(set(pts))


KEEP_CLEAR_KM = _chapter_keep_clear_points()

# Material palette (Principled BSDF base colours). build_unreal.py mirrors
# these names with engine materials so the colours are guaranteed at runtime.
MATERIAL_COLORS = {
    'M_Concrete': (0.42, 0.44, 0.48, 1.0),
    'M_Glass': (0.06, 0.14, 0.28, 1.0),
    'M_Roof': (0.16, 0.16, 0.18, 1.0),
    'M_Wood': (0.36, 0.22, 0.12, 1.0),
    'M_Metal': (0.36, 0.38, 0.42, 1.0),
    'M_Asphalt': (0.07, 0.07, 0.08, 1.0),
    'M_Sidewalk': (0.52, 0.52, 0.54, 1.0),
    'M_Water': (0.03, 0.16, 0.32, 1.0),
    'M_Grass': (0.12, 0.30, 0.12, 1.0),
    'M_Rock': (0.30, 0.28, 0.25, 1.0),
    'M_AccentRed': (0.70, 0.10, 0.08, 1.0),
    'M_AccentYellow': (0.85, 0.72, 0.10, 1.0),
    'M_AccentBlue': (0.10, 0.25, 0.80, 1.0),
    'M_AccentGreen': (0.10, 0.62, 0.20, 1.0),
    'M_BodyBlue': (0.10, 0.22, 0.55, 1.0),
    'M_BodyRed': (0.60, 0.08, 0.08, 1.0),
    'M_BodyWhite': (0.85, 0.85, 0.88, 1.0),
    'M_Tyre': (0.05, 0.05, 0.05, 1.0),
    'M_Headlight': (1.0, 0.95, 0.75, 1.0),
    'M_Skin': (0.72, 0.52, 0.38, 1.0),
    'M_ClothA': (0.25, 0.27, 0.30, 1.0),
    'M_ClothB': (0.45, 0.12, 0.12, 1.0),
    'M_ClothC': (0.12, 0.18, 0.32, 1.0),
    'M_ClothD': (0.06, 0.06, 0.07, 1.0),
    'M_Hair': (0.08, 0.06, 0.05, 1.0),
    'M_BossRobe': (0.22, 0.05, 0.28, 1.0),
    'M_RoadLine': (0.85, 0.85, 0.82, 1.0),
    'M_Leaves': (0.09, 0.24, 0.08, 1.0),
    'M_Trunk': (0.22, 0.14, 0.08, 1.0),
    'M_Lamp': (1.0, 0.93, 0.72, 1.0),
    'M_Pants': (0.10, 0.11, 0.14, 1.0),
    'M_Shoes': (0.04, 0.04, 0.05, 1.0),
    'M_EyeWhite': (0.92, 0.92, 0.90, 1.0),
    'M_EyeDark': (0.03, 0.03, 0.04, 1.0),
    'M_Lips': (0.55, 0.32, 0.28, 1.0),
    'M_Tie': (0.55, 0.08, 0.08, 1.0),
    'M_Suit': (0.10, 0.11, 0.13, 1.0),
}


def clear_scene():
    bpy.ops.object.select_all(action='SELECT')
    bpy.ops.object.delete(use_global=False)


def mat(name):
    """Return (creating if needed) a Blender material with a base colour."""
    m = bpy.data.materials.get(name)
    if m is None:
        m = bpy.data.materials.new(name)
    m.use_nodes = True
    bsdf = m.node_tree.nodes.get('Principled BSDF')
    if bsdf is not None:
        bsdf.inputs['Base Color'].default_value = MATERIAL_COLORS.get(name, (0.5, 0.5, 0.5, 1.0))
        bsdf.inputs['Roughness'].default_value = 0.75
    return m


def paint(ob, material):
    ob.data.materials.clear()
    ob.data.materials.append(mat(material))
    return ob


def add_cube(name, loc, scale):
    bpy.ops.mesh.primitive_cube_add(size=1, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    ob.scale = scale
    return ob


def add_cylinder(name, loc, radius, depth, vertices=16):
    bpy.ops.mesh.primitive_cylinder_add(vertices=vertices, radius=radius,
                                        depth=depth, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    return ob


def add_cone(name, loc, radius1, radius2, depth, vertices=8):
    bpy.ops.mesh.primitive_cone_add(vertices=vertices, radius1=radius1,
                                    radius2=radius2, depth=depth, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    return ob


def mcube(name, loc, size, material):
    return paint(add_cube(name, loc, size), material)


def mcyl(name, loc, radius, depth, material, vertices=16, rot=None):
    ob = paint(add_cylinder(name, loc, radius, depth, vertices), material)
    if rot is not None:
        ob.rotation_euler = rot
    return ob


def mcone(name, loc, r1, r2, depth, material, vertices=8):
    return paint(add_cone(name, loc, r1, r2, depth, vertices=vertices), material)


def _apply_xf(ob):
    """Bake rotation + scale into the mesh data (location kept)."""
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)


def join_at_origin(parts, name, origin=(0.0, 0.0, 0.0)):
    """Join mesh parts into one mesh object with its origin at `origin`."""
    bpy.ops.object.select_all(action='DESELECT')
    for ob in parts:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    joined = bpy.context.active_object
    joined.name = name
    bpy.ops.object.select_all(action='DESELECT')
    joined.select_set(True)
    bpy.context.view_layer.objects.active = joined
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    bpy.context.scene.cursor.location = origin
    bpy.ops.object.origin_set(type='ORIGIN_CURSOR')
    return joined


# ---------------------------------------------------------------------------
# Low-level mesh accumulator for city geometry (much faster than bpy ops and
# keeps each city chunk a single static mesh in Unreal).
# ---------------------------------------------------------------------------

class Geo:
    """Accumulates closed primitives and bakes them into one Blender mesh."""

    BOX_FACES = ((3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4),
                 (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))

    def __init__(self, name):
        self.name = name
        self.verts = []
        self.faces = []
        self.fmats = []
        self.mat_order = []
        self._mat_index = {}

    def _mat(self, matname):
        mi = self._mat_index.get(matname)
        if mi is None:
            mi = len(self.mat_order)
            self._mat_index[matname] = mi
            self.mat_order.append(matname)
        return mi

    def _add(self, verts, faces, matname):
        base = len(self.verts)
        mi = self._mat(matname)
        self.verts.extend(verts)
        self.faces.extend(tuple(base + i for i in f) for f in faces)
        self.fmats.extend([mi] * len(faces))

    def box(self, cx, cy, z0, z1, sx, sy, matname, rotz=0.0):
        hx, hy = sx * 0.5, sy * 0.5
        c, s = math.cos(rotz), math.sin(rotz)
        pts = []
        for z in (z0, z1):
            for dx, dy in ((-hx, -hy), (hx, -hy), (hx, hy), (-hx, hy)):
                pts.append((cx + dx * c - dy * s, cy + dx * s + dy * c, z))
        self._add(pts, self.BOX_FACES, matname)

    def arc_box(self, cx, cy, r0, r1, a0, a1, z0, z1, matname):
        pts = []
        for z in (z0, z1):
            for r, a in ((r0, a0), (r1, a0), (r1, a1), (r0, a1)):
                pts.append((cx + r * math.cos(a), cy + r * math.sin(a), z))
        self._add(pts, self.BOX_FACES, matname)

    def _ring(self, p0, p1, r0, r1, matname, seg):
        p0v, p1v = Vector(p0), Vector(p1)
        axis = p1v - p0v
        length = axis.length
        if length < 1e-6:
            return
        axis = axis / length
        ref = Vector((0.0, 0.0, 1.0)) if abs(axis.z) < 0.95 else Vector((1.0, 0.0, 0.0))
        u = axis.cross(ref)
        if u.length < 1e-6:
            u = Vector((1.0, 0.0, 0.0))
        u.normalize()
        v = axis.cross(u)
        verts = []
        for i in range(seg):
            a = 2.0 * math.pi * i / seg
            ca, sa = math.cos(a), math.sin(a)
            verts.append(tuple(p0v + u * (ca * r0) + v * (sa * r0)))
        for i in range(seg):
            a = 2.0 * math.pi * i / seg
            ca, sa = math.cos(a), math.sin(a)
            verts.append(tuple(p1v + u * (ca * r1) + v * (sa * r1)))
        faces = []
        for i in range(seg):
            j = (i + 1) % seg
            faces.append((i, j, seg + j, seg + i))
        faces.append(tuple(reversed(range(seg))))
        faces.append(tuple(range(seg, seg * 2)))
        self._add(verts, faces, matname)

    def cyl(self, cx, cy, z0, z1, r0, r1, matname, seg=8):
        self._ring((cx, cy, z0), (cx, cy, z1), r0, r1, matname, seg)

    def tube(self, p0, p1, r0, r1, matname, seg=6):
        self._ring(p0, p1, r0, r1, matname, seg)

    def ellipsoid(self, cx, cy, cz, rx, ry, rz, matname, seg=6, rings=3):
        rings = max(3, rings)
        verts = [(cx, cy, cz + rz)]
        for i in range(1, rings):
            phi = math.pi * i / rings
            z = cz + rz * math.cos(phi)
            rr = math.sin(phi)
            for j in range(seg):
                a = 2.0 * math.pi * j / seg
                verts.append((cx + rx * rr * math.cos(a),
                              cy + ry * rr * math.sin(a), z))
        verts.append((cx, cy, cz - rz))
        bottom = len(verts) - 1
        faces = []
        for j in range(seg):
            j2 = (j + 1) % seg
            faces.append((0, 1 + j, 1 + j2))
        for i in range(rings - 2):
            row0 = 1 + i * seg
            row1 = row0 + seg
            for j in range(seg):
                j2 = (j + 1) % seg
                faces.append((row0 + j, row1 + j, row1 + j2, row0 + j2))
        last = 1 + (rings - 2) * seg
        for j in range(seg):
            j2 = (j + 1) % seg
            faces.append((bottom, last + j2, last + j))
        self._add(verts, faces, matname)

    def build(self):
        me = bpy.data.meshes.new(self.name)
        me.from_pydata(self.verts, [], self.faces)
        me.update()
        for mname in self.mat_order:
            me.materials.append(mat(mname))
        for poly, mi in zip(me.polygons, self.fmats):
            poly.material_index = mi
        ob = bpy.data.objects.new(self.name, me)
        bpy.context.collection.objects.link(ob)
        bm = bmesh.new()
        bm.from_mesh(me)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bm.to_mesh(me)
        bm.free()
        me.update()
        return ob


class ZoneCanvas:
    """Distributes city primitives (zone-local metres) into 4x4 chunk meshes."""

    def __init__(self, zone, zx, zy):
        self.zone = zone
        self.zx = zx
        self.zy = zy
        self.geos = {}

    def _geo(self, x, y):
        ix = max(0, min(3, int((x + 690.0) / 345.0)))
        iy = max(0, min(3, int((y + 690.0) / 345.0)))
        key = (ix, iy)
        g = self.geos.get(key)
        if g is None:
            g = Geo('City_Z%d_X%d_Y%d' % (self.zone, ix, iy))
            self.geos[key] = g
        return g

    def box(self, cx, cy, z0, z1, sx, sy, matname, rotz=0.0):
        self._geo(cx, cy).box(cx, cy, z0, z1, sx, sy, matname, rotz)

    def cyl(self, cx, cy, z0, z1, r0, r1, matname, seg=8):
        self._geo(cx, cy).cyl(cx, cy, z0, z1, r0, r1, matname, seg)

    def arc(self, r0, r1, a0, a1, z0, z1, matname):
        am = 0.5 * (a0 + a1)
        rm = 0.5 * (r0 + r1)
        self._geo(rm * math.cos(am), rm * math.sin(am)).arc_box(
            0.0, 0.0, r0, r1, a0, a1, z0, z1, matname)

    def ellipsoid(self, cx, cy, cz, rx, ry, rz, matname, seg=6, rings=4):
        self._geo(cx, cy).ellipsoid(cx, cy, cz, rx, ry, rz, matname, seg, rings)

    def tube(self, p0, p1, r0, r1, matname, seg=6):
        mx = 0.5 * (p0[0] + p1[0])
        my = 0.5 * (p0[1] + p1[1])
        self._geo(mx, my).tube(p0, p1, r0, r1, matname, seg)

    def build(self):
        out = []
        for key in sorted(self.geos):
            g = self.geos[key]
            if not g.verts:
                continue
            ob = g.build()
            ob.location = (self.zx, self.zy, 0.0)
            out.append(ob)
        return out


# ---------------------------------------------------------------------------
# Terrain and scenic features
# ---------------------------------------------------------------------------

def build_terrain():
    """Flat drivable terrain plane (grass), 20,971 m, centred on the origin."""
    bpy.ops.mesh.primitive_plane_add(size=MAP_SIZE, location=(0, 0, 0))
    base = bpy.context.active_object
    base.name = 'Terrain_Base'
    paint(base, 'M_Grass')
    return base


def _hill_spots():
    """Scenic hill spots kept clear of every city, highway, river and coast."""
    rng = random.Random(77001)
    ring_r = MAP_SIZE * 0.28
    centers = [(zx * 1000.0, zy * 1000.0) for zx, zy, _n in CHAPTER_ZONE_KM]
    spokes = [(math.cos(math.pi * i / 3.0), math.sin(math.pi * i / 3.0)) for i in range(6)]

    def ok(x, y):
        if x > MAP_SIZE * 0.40 or x < -MAP_SIZE * 0.46 or abs(y) > MAP_SIZE * 0.46:
            return False
        for cxp, cyp in centers:
            if math.hypot(x - cxp, y - cyp) < 1450.0:
                return False
        if abs(y - 2530.0) < 170.0 or abs(y + 3400.0) < 130.0:
            return False
        if -1800.0 < x < 1800.0 and 4300.0 < y < 6800.0:
            return False
        r = math.hypot(x, y)
        if abs(r - ring_r) < 170.0:
            return False
        for ux, uy in spokes:
            t = x * ux + y * uy
            if 700.0 < t < ring_r:
                if abs(-x * uy + y * ux) < 260.0:
                    return False
        return True

    spots = []
    for gx in range(-9, 10):
        for gy in range(-9, 10):
            x = gx * 1050.0 + 300.0
            y = gy * 1050.0 + 150.0
            if not ok(x, y):
                continue
            if any(math.hypot(x - hx, y - hy) < 520.0 for hx, hy, _r, _h in spots):
                continue
            spots.append((x, y, rng.uniform(150.0, 270.0), rng.uniform(45.0, 88.0)))
            if len(spots) >= 30:
                return spots
    return spots


def build_terrain_features():
    """Decorative coast, river, island and scenic hills (kept away from the
    chapter city centres, which are built by the zone city generator)."""
    objs = []
    # Coast water strip along the +X edge + sand strip beside it.
    objs.append(mcube('Terrain_CoastWater', (MAP_SIZE * 0.465, 0, 3.0),
                      (MAP_SIZE * 0.07, MAP_SIZE, 6.0), 'M_Water'))
    objs.append(mcube('Terrain_CoastSand', (MAP_SIZE * 0.425, 0, 1.0),
                      (MAP_SIZE * 0.02, MAP_SIZE, 2.0), 'M_Sidewalk'))
    # River along the south side (far from every city grid).
    objs.append(mcube('Terrain_River', (0, -3400.0, 1.0), (MAP_SIZE, 70, 2.0), 'M_Water'))
    objs.append(mcube('Terrain_RiverBank', (0, -3344.0, 0.5), (MAP_SIZE, 12, 1.0), 'M_Sidewalk'))
    objs.append(mcyl('Terrain_Island', (-4194, -6291, 10), 1600, 20, 'M_Grass', vertices=24))
    for i, (hx, hy, radius, height) in enumerate(_hill_spots()):
        matname = 'M_Rock' if height > 78.0 else 'M_Grass'
        objs.append(mcone('Terrain_Hill_%02d' % i, (hx, hy, height * 0.5 - 0.5),
                          radius, radius * 0.08, height, matname, vertices=14))
    return objs


def build_mountains():
    """Mountain retreat peaks near chapter 6 (0, 3500 m) as separate objects
    (each becomes its own mesh with convex collision in Unreal)."""
    peaks = [
        (0, 5000, 250, 900, 750),
        (-800, 4700, 170, 650, 500),
        (800, 4700, 180, 700, 520),
        (0, 5900, 300, 1200, 900),
        (400, 5300, 140, 500, 380),
    ]
    objs = []
    for i, (mx, my, mz, radius, depth) in enumerate(peaks):
        objs.append(mcone('Mountain_%d' % i, (mx, my, mz), radius, 8, depth, 'M_Rock', vertices=12))
    return objs


# ---------------------------------------------------------------------------
# City generation
# ---------------------------------------------------------------------------

def _free_segments(lines, edge, corridor_half=CORRIDOR_HALF_M):
    """Free spans along an axis between the street corridors (road+sidewalk)."""
    segs = []
    start = -edge
    for line in lines:
        if line - corridor_half > start + 0.5:
            segs.append((start, line - corridor_half))
        start = line + corridor_half
    if edge > start + 0.5:
        segs.append((start, edge))
    return segs


def _tree(cv, x, y, base_z=0.14):
    cv.cyl(x, y, base_z, base_z + 2.5, 0.14, 0.09, 'M_Trunk', 6)
    cv.ellipsoid(x, y, base_z + 3.35, 1.75, 1.75, 1.5, 'M_Leaves', seg=6, rings=4)
    cv.ellipsoid(x + 0.55, y - 0.4, base_z + 4.15, 1.05, 1.05, 0.95, 'M_Leaves', seg=6, rings=3)


def _street_lamp(cv, x, y, side, along='x'):
    """Street light; `side` is the street-side sign, arm reaches toward road."""
    cv.cyl(x, y, 0.14, 0.8, 0.19, 0.15, 'M_Metal', 8)
    cv.cyl(x, y, 0.8, 8.55, 0.10, 0.08, 'M_Metal', 8)
    if along == 'x':
        cv.box(x, y - side * 1.15, 8.42, 8.54, 0.10, 2.3, 'M_Metal')
        cv.box(x, y - side * 2.35, 8.28, 8.44, 0.40, 1.0, 'M_Lamp')
    else:
        cv.box(x - side * 1.15, y, 8.42, 8.54, 2.3, 0.10, 'M_Metal')
        cv.box(x - side * 2.35, y, 8.28, 8.44, 1.0, 0.40, 'M_Lamp')


def _traffic_light(cv, x, y, arm_dx, arm_dy):
    cv.cyl(x, y, 0.14, 5.85, 0.11, 0.085, 'M_Metal', 8)
    length = 5.5
    ax, ay = arm_dx * length * 0.5, arm_dy * length * 0.5
    cv.box(x + ax, y + ay, 5.70, 5.82,
           5.5 if arm_dx else 0.12, 0.12 if arm_dx else 5.5, 'M_Metal')
    hx, hy = x + arm_dx * (length - 0.5), y + arm_dy * (length - 0.5)
    cv.box(hx, hy, 4.45, 5.62, 0.36, 0.36, 'M_Shoes')
    cv.box(hx, hy, 5.34, 5.52, 0.42, 0.42, 'M_AccentRed')
    cv.box(hx, hy, 5.03, 5.21, 0.42, 0.42, 'M_AccentYellow')
    cv.box(hx, hy, 4.72, 4.90, 0.42, 0.42, 'M_AccentGreen')


def _bench(cv, x, y, angle, z=0.12):
    th = angle + math.pi * 0.5
    cv.box(x, y, z, z + 0.45, 1.9, 0.55, 'M_Wood', rotz=th)
    c, s = math.cos(th), math.sin(th)
    cv.box(x - s * 0.33, y + c * 0.33, z + 0.45, z + 0.95, 1.9, 0.10, 'M_Wood', rotz=th)
    for lx in (-0.75, 0.75):
        cv.box(x + c * lx, y + s * lx, z, z + 0.45, 0.10, 0.48, 'M_Metal', rotz=th)


def _parked_car(cv, x, y, heading, body_mat):
    c, s = math.cos(heading), math.sin(heading)

    def P(f, side):
        return (x + f * c - side * s, y + f * s + side * c)

    cx, cy = P(0.0, 0.0)
    cv.box(cx, cy, 0.32, 0.95, 4.35, 1.78, body_mat, rotz=heading)
    cx, cy = P(-0.15, 0.0)
    cv.box(cx, cy, 0.95, 1.42, 2.15, 1.58, 'M_Glass', rotz=heading)
    cx, cy = P(-0.15, 0.0)
    cv.box(cx, cy, 1.42, 1.50, 1.60, 1.50, body_mat, rotz=heading)
    for side, matname in ((0.55, 'M_Headlight'), (-0.55, 'M_Headlight')):
        px, py = P(2.18, side)
        cv.box(px, py, 0.62, 0.80, 0.16, 0.36, matname, rotz=heading)
    for side in (0.55, -0.55):
        px, py = P(-2.18, side)
        cv.box(px, py, 0.62, 0.80, 0.16, 0.36, 'M_AccentRed', rotz=heading)
    for f in (1.38, -1.38):
        for side in (0.86, -0.86):
            w0 = P(f, side - 0.12)
            w1 = P(f, side + 0.12)
            cv.tube((w0[0], w0[1], 0.34), (w1[0], w1[1], 0.34), 0.33, 0.33, 'M_Tyre', 8)


def _paint_streets(cv):
    L = CITY_LINES_M
    RH = ROAD_HALF_M
    SW = SIDEWALK_W_M
    edge = CITY_EDGE_M
    free = _free_segments(L, edge)
    paint_z0, paint_z1 = 0.05, 0.066
    # asphalt roads
    for yL in L:
        cv.box(0.0, yL, 0.0, 0.05, edge * 2.0, RH * 2.0, 'M_Asphalt')
    for xL in L:
        cv.box(xL, 0.0, 0.0, 0.05, RH * 2.0, edge * 2.0, 'M_Asphalt')
    # sidewalks (block frontages + plaza frontage + outer edges)
    for yL in L:
        for side in (-1.0, 1.0):
            sy = yL + side * (RH + SW * 0.5)
            for a, b in free:
                cv.box((a + b) * 0.5, sy, 0.0, 0.10, b - a, SW, 'M_Sidewalk')
    for xL in L:
        for side in (-1.0, 1.0):
            sx = xL + side * (RH + SW * 0.5)
            for a, b in free:
                cv.box(sx, (a + b) * 0.5, 0.0, 0.10, SW, b - a, 'M_Sidewalk')
    # corner pads
    for xL in L:
        for yL in L:
            for sx in (-1.0, 1.0):
                for sy in (-1.0, 1.0):
                    cv.box(xL + sx * (RH + SW * 0.5), yL + sy * (RH + SW * 0.5),
                           0.0, 0.10, SW, SW, 'M_Sidewalk')
    # white edge lines + yellow centre dashes
    for yL in L:
        for a, b in free:
            if b - a < 6.0:
                continue
            for sgn in (-1.0, 1.0):
                cv.box((a + b) * 0.5, yL + sgn * (RH - 0.45), paint_z0, paint_z1,
                       b - a, 0.14, 'M_RoadLine')
        x = -edge + 3.0
        while x < edge - 6.0:
            if all(abs(x + 1.6 - xL) > 12.5 for xL in L):
                cv.box(x + 1.6, yL, paint_z0, paint_z1, 3.2, 0.22, 'M_AccentYellow')
            x += 12.0
    for xL in L:
        for a, b in free:
            if b - a < 6.0:
                continue
            for sgn in (-1.0, 1.0):
                cv.box(xL + sgn * (RH - 0.45), (a + b) * 0.5, paint_z0, paint_z1,
                       0.14, b - a, 'M_RoadLine')
        y = -edge + 3.0
        while y < edge - 6.0:
            if all(abs(y + 1.6 - yL) > 12.5 for yL in L):
                cv.box(xL, y + 1.6, paint_z0, paint_z1, 0.22, 3.2, 'M_AccentYellow')
            y += 12.0
    # stop lines + zebra crossings at every intersection
    for xL in L:
        for yL in L:
            for sgn in (-1.0, 1.0):
                cv.box(xL + sgn * 10.2, yL + sgn * 3.8, paint_z0, paint_z1, 0.45, 6.8, 'M_RoadLine')
                cv.box(xL - sgn * 3.8, yL + sgn * 10.2, paint_z0, paint_z1, 6.8, 0.45, 'M_RoadLine')
            for sgn in (-1.0, 1.0):
                xc = xL + sgn * 15.5
                for k in range(10):
                    cv.box(xc, yL - 6.75 + k * 1.5, paint_z0, paint_z1, 3.0, 0.55, 'M_RoadLine')
                yc = yL + sgn * 15.5
                for k in range(10):
                    cv.box(xL - 6.75 + k * 1.5, yc, paint_z0, paint_z1, 0.55, 3.0, 'M_RoadLine')


def _paint_block_slabs(cv):
    L = CITY_LINES_M
    for i in range(5):
        for j in range(5):
            if i == 2 and j == 2:
                continue   # central park plaza has its own paving
            x0, x1 = L[i] + CORRIDOR_HALF_M, L[i + 1] - CORRIDOR_HALF_M
            y0, y1 = L[j] + CORRIDOR_HALF_M, L[j + 1] - CORRIDOR_HALF_M
            cv.box((x0 + x1) * 0.5, (y0 + y1) * 0.5, 0.0, 0.08, x1 - x0, y1 - y0, 'M_Sidewalk')


def _paint_street_furniture(cv, zone):
    L = CITY_LINES_M
    RH = ROAD_HALF_M
    SW = SIDEWALK_W_M
    edge = CITY_EDGE_M
    free = _free_segments(L, edge)
    # street lamps + trees along horizontal streets
    for yL in L:
        for side in (-1.0, 1.0):
            ly = yL + side * (RH + SW * 0.5)
            for a, b in free:
                span = b - a
                if span < 18.0:
                    continue
                n = max(1, int(span // 58.0))
                for k in range(n):
                    x = a + (k + 0.5) * span / n
                    _street_lamp(cv, x, ly, side, 'x')
                if side > 0:
                    nt = max(1, int(span // 54.0))
                    for k in range(nt):
                        x = a + (k + 0.25) * span / nt
                        _tree(cv, x, ly)
    # street lamps + trees along vertical streets
    for xL in L:
        for side in (-1.0, 1.0):
            lx = xL + side * (RH + SW * 0.5)
            for a, b in free:
                span = b - a
                if span < 18.0:
                    continue
                n = max(1, int(span // 58.0))
                for k in range(n):
                    y = a + (k + 0.5) * span / n
                    _street_lamp(cv, lx, y, side, 'y')
                if side < 0:
                    nt = max(1, int(span // 54.0))
                    for k in range(nt):
                        y = a + (k + 0.25) * span / nt
                        _tree(cv, lx, y)
    # traffic lights at intersections
    for xL in L:
        for yL in L:
            _traffic_light(cv, xL + RH + SW * 0.5, yL + RH + SW * 0.5, -1.0, 0.0)
            _traffic_light(cv, xL - RH - SW * 0.5, yL - RH - SW * 0.5, 0.0, 1.0)


def _paint_ring_road(cv):
    R0, R1 = ZONE_RING_R0, ZONE_RING_R1
    segs = 48
    for k in range(segs):
        a0 = 2.0 * math.pi * k / segs
        a1 = 2.0 * math.pi * (k + 1) / segs
        cv.arc(R0, R1, a0, a1, 0.0, 0.05, 'M_Asphalt')
        cv.arc(R0 - 3.5, R0, a0, a1, 0.0, 0.10, 'M_Sidewalk')
        cv.arc(R1, R1 + 3.5, a0, a1, 0.0, 0.10, 'M_Sidewalk')
        cv.arc(709.9, 710.1, a0, a1, 0.05, 0.065, 'M_AccentYellow')
        for r_line in (704.8, 715.2):
            cv.arc(r_line - 0.08, r_line + 0.08, a0, a1, 0.05, 0.065, 'M_RoadLine')
        am = 0.5 * (a0 + a1)
        if k % 2 == 0:
            lx, ly = 718.6 * math.cos(am), 718.6 * math.sin(am)
            cv.cyl(lx, ly, 0.10, 8.4, 0.10, 0.08, 'M_Metal', 8)
            ax, ay = 716.3 * math.cos(am), 716.3 * math.sin(am)
            cv.box(ax, ay, 8.30, 8.42, 2.3, 0.10, 'M_Metal', rotz=am)
            hx, hy = 715.2 * math.cos(am), 715.2 * math.sin(am)
            cv.box(hx, hy, 8.16, 8.32, 0.95, 0.36, 'M_Lamp', rotz=am)
        elif k % 2 == 1:
            tx, ty = 719.2 * math.cos(am), 719.2 * math.sin(am)
            _tree(cv, tx, ty, base_z=0.10)


def _paint_parked_cars(cv, zone):
    L = CITY_LINES_M
    RH = ROAD_HALF_M
    edge = CITY_EDGE_M
    free = _free_segments(L, edge)
    rng = random.Random(4000 + zone * 31)
    car_mats = ('M_BodyBlue', 'M_BodyRed', 'M_BodyWhite', 'M_Metal', 'M_ClothD',
                'M_BodyBlue', 'M_BodyWhite', 'M_BodyRed')
    candidates = [seg for seg in free if seg[1] - seg[0] > 30.0]
    for n in range(16):
        horiz = rng.random() < 0.5
        line = rng.choice(L)
        side = rng.choice((-1.0, 1.0))
        a, b = rng.choice(candidates)
        t = rng.uniform(a + 8.0, b - 8.0)
        if horiz:
            px, py = t, line + side * (RH - 1.25)
            heading = 0.0 if side > 0 else math.pi
        else:
            px, py = line + side * (RH - 1.25), t
            heading = math.pi / 2.0 if side > 0 else -math.pi / 2.0
        _parked_car(cv, px, py, heading, car_mats[(n + zone) % len(car_mats)])


def _plaza_clear_points(zone):
    zx, zy, _n = CHAPTER_ZONE_KM[zone - 1]
    pts = []
    for px_km, py_km in KEEP_CLEAR_KM:
        lx, ly = (px_km - zx) * 1000.0, (py_km - zy) * 1000.0
        if abs(lx) <= 395.0 and abs(ly) <= 395.0:
            pts.append((lx, ly))
    return pts


def _paint_plaza(cv, zone):
    P = PLAZA_HALF_M
    pts = _plaza_clear_points(zone)

    def clear_of(x, y, r):
        for px, py in pts:
            if (x - px) ** 2 + (y - py) ** 2 < (r + 2.0) ** 2:
                return False
        return True

    # paving tiles
    tiles = 19
    step = (2.0 * P) / tiles
    for i in range(tiles):
        for j in range(tiles):
            cv.box(-P + (i + 0.5) * step, -P + (j + 0.5) * step,
                   0.0, 0.12, step + 0.03, step + 0.03, 'M_Sidewalk')
    # crossing paths
    cv.box(0.0, 0.0, 0.12, 0.15, 2.0 * P, 7.0, 'M_Asphalt')
    cv.box(0.0, 0.0, 0.12, 0.15, 7.0, 2.0 * P, 'M_Asphalt')
    # lawns
    fx, fy = FOUNTAIN
    sx_, sy_ = STATUE
    accepted_lawns = []
    lawns = [(-190.0, 230.0, 80.0, 52.0), (190.0, 230.0, 80.0, 52.0),
             (-190.0, -230.0, 80.0, 52.0), (190.0, -230.0, 80.0, 52.0),
             (-285.0, 60.0, 52.0, 90.0), (285.0, -60.0, 52.0, 90.0),
             (0.0, -300.0, 120.0, 40.0)]
    for (lcx, lcy, lw, ld) in lawns:
        ok = True
        for px, py in pts:
            if abs(px - lcx) < lw * 0.5 + 6.0 and abs(py - lcy) < ld * 0.5 + 6.0:
                ok = False
                break
        if ok and abs(lcx - fx) < lw * 0.5 + 18.0 and abs(lcy - fy) < ld * 0.5 + 18.0:
            ok = False
        if ok and abs(lcx - sx_) < lw * 0.5 + 8.0 and abs(lcy - sy_) < ld * 0.5 + 8.0:
            ok = False
        if not ok:
            continue
        accepted_lawns.append((lcx, lcy, lw, ld))
        cv.box(lcx, lcy, 0.12, 0.17, lw, ld, 'M_Grass')
        rngt = random.Random(int(lcx * 7 + lcy * 13 + zone * 3))
        nt = max(3, int(lw * ld / 260.0))
        for _k in range(nt):
            tx = lcx + rngt.uniform(-lw * 0.5 + 3.0, lw * 0.5 - 3.0)
            ty = lcy + rngt.uniform(-ld * 0.5 + 3.0, ld * 0.5 - 3.0)
            _tree(cv, tx, ty, base_z=0.17)

    def in_lawn(x, y, margin=0.0):
        for lcx, lcy, lw, ld in accepted_lawns:
            if abs(x - lcx) < lw * 0.5 + margin and abs(y - lcy) < ld * 0.5 + margin:
                return True
        return False

    # fountain (rim ring + water basin + pedestal + bowl + jet)
    for k in range(20):
        a = 2.0 * math.pi * k / 20
        cv.box(fx + 13.2 * math.cos(a), fy + 13.2 * math.sin(a), 0.12, 0.88,
               1.5, 4.3, 'M_Concrete', rotz=a)
    cv.cyl(fx, fy, 0.12, 0.70, 12.9, 12.9, 'M_Water', 20)
    cv.cyl(fx, fy, 0.60, 3.30, 1.4, 0.8, 'M_Concrete', 12)
    cv.cyl(fx, fy, 3.25, 3.55, 2.6, 2.6, 'M_Concrete', 14)
    cv.cyl(fx, fy, 3.55, 3.60, 2.35, 2.35, 'M_Water', 14)
    cv.cyl(fx, fy, 3.55, 5.8, 0.16, 0.03, 'M_Water', 6)
    # benches around the fountain
    for k in range(8):
        a = 2.0 * math.pi * (k + 0.5) / 8
        bx, by = fx + 19.5 * math.cos(a), fy + 19.5 * math.sin(a)
        if not clear_of(bx, by, 2.5):
            continue
        _bench(cv, bx, by, a + math.pi)
    # statue / monument
    cv.box(sx_, sy_, 0.12, 1.4, 6.0, 6.0, 'M_Concrete')
    cv.box(sx_, sy_, 1.4, 2.8, 4.2, 4.2, 'M_Concrete')
    cv.ellipsoid(sx_, sy_, 4.4, 0.85, 0.85, 1.5, 'M_Metal', seg=8, rings=5)
    cv.ellipsoid(sx_, sy_, 6.2, 0.48, 0.48, 0.55, 'M_Metal', seg=8, rings=5)
    cv.tube((sx_ - 0.65, sy_, 5.3), (sx_ - 1.35, sy_, 4.2), 0.20, 0.15, 'M_Metal', 8)
    cv.tube((sx_ + 0.65, sy_, 5.3), (sx_ + 1.25, sy_, 6.7), 0.20, 0.15, 'M_Metal', 8)
    # ring lamp posts
    for ring_r, count in ((95.0, 16), (190.0, 24), (285.0, 32)):
        for k in range(count):
            a = 2.0 * math.pi * (k + 0.5) / count
            px, py = ring_r * math.cos(a), ring_r * math.sin(a)
            if not clear_of(px, py, 3.5) or in_lawn(px, py, 1.0):
                continue
            cv.cyl(px, py, 0.12, 0.7, 0.20, 0.16, 'M_Metal', 8)
            cv.cyl(px, py, 0.7, 5.6, 0.09, 0.07, 'M_Metal', 8)
            cv.ellipsoid(px, py, 5.95, 0.36, 0.36, 0.42, 'M_Lamp', seg=8, rings=5)
    # vending machines near the plaza edges
    for (vx, vy, vrot) in ((-366.0, -120.0, 0.0), (-366.0, -118.4, 0.0),
                           (366.0, 120.0, 180.0), (366.0, 121.6, 180.0),
                           (110.0, 366.0, 90.0), (-110.0, -366.0, 270.0)):
        if not clear_of(vx, vy, 2.0):
            continue
        cv._geo(vx, vy).box(vx, vy, 0.12, 2.05, 1.0, 0.85, 'M_BodyWhite', rotz=math.radians(vrot))
        cv._geo(vx, vy).box(vx, vy, 0.55, 1.85, 1.04, 0.88, 'M_AccentBlue', rotz=math.radians(vrot))
    # park trees on the paving
    rngp = random.Random(9000 + zone)
    placed_trees = []
    tries = 0
    while len(placed_trees) < 34 and tries < 600:
        tries += 1
        tx = rngp.uniform(-365.0, 365.0)
        ty = rngp.uniform(-365.0, 365.0)
        if abs(tx) < 10.0 or abs(ty) < 10.0:
            continue
        if not clear_of(tx, ty, 7.5):
            continue
        if math.hypot(tx - fx, ty - fy) < 17.0 or math.hypot(tx - sx_, ty - sy_) < 9.0:
            continue
        if in_lawn(tx, ty, 2.0):
            continue
        if any((tx - ox) ** 2 + (ty - oy) ** 2 < 4.5 ** 2 for ox, oy in placed_trees):
            continue
        _tree(cv, tx, ty, base_z=0.12)
        placed_trees.append((tx, ty))


def _paint_zone_city(cv, zone):
    _paint_streets(cv)
    _paint_block_slabs(cv)
    _paint_street_furniture(cv, zone)
    _paint_parked_cars(cv, zone)
    _paint_plaza(cv, zone)
    _paint_ring_road(cv)


def _spoke_segments(ux, uy, ring_r):
    """Spoke highway spans between the origin city and the highway ring, with
    gaps around every chapter city so no highway cuts through a district."""
    blocked = []
    for zx_km, zy_km, _n in CHAPTER_ZONE_KM:
        cxp, cyp = zx_km * 1000.0, zy_km * 1000.0
        proj = cxp * ux + cyp * uy
        perp = abs(-cxp * uy + cyp * ux)
        if perp < 830.0:
            blocked.append((proj - 830.0, proj + 830.0))
    segs = []
    t = 760.0
    end = ring_r - 16.0
    for b0, b1 in sorted(blocked):
        if b1 <= t or b0 >= end:
            continue
        if b0 > t:
            segs.append((t, min(b0, end)))
        t = max(t, b1)
        if t >= end:
            break
    if t < end:
        segs.append((t, end))
    return segs


def _build_highways():
    objs = []
    ring_r = MAP_SIZE * 0.28
    # --- ring highway (3 lanes each way)
    g = Geo('Highway_Ring')
    segs = 36
    arc = 2.0 * math.pi / segs
    dashes = max(1, int(ring_r * arc / 12.0))
    for i in range(segs):
        a0, a1 = arc * i, arc * (i + 1)
        g.arc_box(0.0, 0.0, ring_r - 15.0, ring_r + 15.0, a0, a1, 0.0, 0.12, 'M_Asphalt')
        g.arc_box(0.0, 0.0, ring_r - 18.5, ring_r - 15.0, a0, a1, 0.0, 0.22, 'M_Sidewalk')
        g.arc_box(0.0, 0.0, ring_r + 15.0, ring_r + 18.5, a0, a1, 0.0, 0.22, 'M_Sidewalk')
        for lat in (-13.8, -5.2, 5.2, 13.8):
            g.arc_box(0.0, 0.0, ring_r + lat - 0.12, ring_r + lat + 0.12, a0, a1,
                      0.12, 0.135, 'M_RoadLine')
        for k in range(dashes):
            b0 = a0 + (a1 - a0) * (k + 0.25) / dashes
            b1 = a0 + (a1 - a0) * (k + 0.65) / dashes
            g.arc_box(0.0, 0.0, ring_r - 0.14, ring_r + 0.14, b0, b1, 0.12, 0.135, 'M_AccentYellow')
    objs.append(g.build())
    # --- six spoke highways (broken around cities)
    g = Geo('Highway_Spokes')
    for i in range(6):
        a = math.pi * i / 3.0
        ux, uy = math.cos(a), math.sin(a)
        px, py = -uy, ux
        for (t0, t1) in _spoke_segments(ux, uy, ring_r):
            length = t1 - t0
            if length < 8.0:
                continue
            cx, cy = 0.5 * (t0 + t1) * ux, 0.5 * (t0 + t1) * uy
            g.box(cx, cy, 0.0, 0.09, length, 24.0, 'M_Asphalt', rotz=a)
            for off in (-11.4, 11.4):
                g.box(cx + px * off, cy + py * off, 0.09, 0.105, length, 0.24, 'M_RoadLine', rotz=a)
            n = max(1, int(length / 14.0))
            for k in range(n):
                t = t0 + (k + 0.35) * length / n
                if t - t0 < 12.0 or t1 - t < 12.0:
                    continue
                g.box(t * ux, t * uy, 0.09, 0.105, 3.5, 0.22, 'M_AccentYellow', rotz=a)
    objs.append(g.build())
    # --- elevated shinkansen line north of the central zones
    g = Geo('Shinkansen')
    y = 2530.0
    half = MAP_SIZE * 0.5
    g.box(0.0, y, 7.5, 10.5, MAP_SIZE, 22.0, 'M_Concrete')
    for off in (-10.6, 10.6):
        g.box(0.0, y + off, 10.5, 11.4, MAP_SIZE, 0.5, 'M_Concrete')
    for off in (-1.2, 1.2):
        g.box(0.0, y + off, 10.5, 10.7, MAP_SIZE, 0.3, 'M_Metal')
    n = int(MAP_SIZE / 180.0)
    for k in range(n + 1):
        x = -half + k * (MAP_SIZE / n)
        g.box(x, y, 0.0, 7.5, 4.0, 6.0, 'M_Concrete')
    objs.append(g.build())
    return objs


def build_city_assets():
    objs = []
    for zone_idx, (zx_km, zy_km, _name) in enumerate(CHAPTER_ZONE_KM, 1):
        cv = ZoneCanvas(zone_idx, zx_km * 1000.0, zy_km * 1000.0)
        _paint_zone_city(cv, zone_idx)
        objs.extend(cv.build())
    objs.extend(_build_highways())
    return objs


# ---------------------------------------------------------------------------
# Building kit
# ---------------------------------------------------------------------------

def build_tower():
    p = []
    p.append(mcube('Tower_Podium', (0, 0, 6), (28, 28, 12), 'M_Concrete'))
    p.append(mcube('Tower_PodiumGlassF', (0, 14.05, 6), (24, 0.15, 4), 'M_Glass'))
    p.append(mcube('Tower_PodiumGlassB', (0, -14.05, 6), (24, 0.15, 4), 'M_Glass'))
    p.append(mcube('Tower_PodiumGlassL', (-14.05, 0, 6), (0.15, 24, 4), 'M_Glass'))
    p.append(mcube('Tower_PodiumGlassR', (14.05, 0, 6), (0.15, 24, 4), 'M_Glass'))
    p.append(mcube('Tower_EntranceCanopy', (0, -14.6, 4.2), (12, 2.4, 0.4), 'M_Metal'))
    p.append(mcube('Tower_EntranceSign', (0, -14.76, 4.0), (7.0, 0.25, 0.35), 'M_AccentYellow'))
    p.append(mcube('Tower_Shaft', (0, 0, 60), (20, 20, 96), 'M_Concrete'))
    for i, (fx, fy) in enumerate(((-10.1, -10.1), (10.1, -10.1), (10.1, 10.1), (-10.1, 10.1))):
        p.append(mcube('Tower_Fin_%d' % i, (fx, fy, 60), (1.0, 1.0, 96), 'M_Concrete'))
    for i, z in enumerate((14, 28, 42, 56, 70, 84, 98)):
        p.append(mcube('Tower_Band_%d' % i, (0, 0, z), (20.3, 20.3, 7), 'M_Glass'))
    p.append(mcube('Tower_NeonBand', (0, 0, 103.0), (20.6, 20.6, 2.2), 'M_AccentBlue'))
    p.append(mcube('Tower_Crown', (0, 0, 108.5), (14, 14, 5), 'M_Glass'))
    p.append(mcube('Tower_Roof', (0, 0, 111.2), (20, 20, 1.4), 'M_Roof'))
    p.append(mcube('Tower_RoofUnitA', (5, -4, 113.2), (5, 5, 2.6), 'M_Metal'))
    p.append(mcube('Tower_RoofUnitB', (-5.5, 4.5, 113.0), (4, 4, 2.2), 'M_Metal'))
    p.append(mcyl('Tower_Antenna', (0, 0, 119), 0.35, 14, 'M_Metal', vertices=8))
    p.append(mcyl('Tower_Antenna2', (5, 5, 115.5), 0.18, 8, 'M_Metal', vertices=6))
    return join_at_origin(p, 'Bld_Tower')


def build_midrise():
    p = []
    p.append(mcube('Midrise_Body', (0, 0, 13), (22, 18, 26), 'M_Concrete'))
    for i, z in enumerate((5, 13, 21)):
        p.append(mcube('Midrise_Glass_%d' % i, (0, 0, z), (22.2, 18.2, 2.2), 'M_Glass'))
    for i, z in enumerate((6.5, 14.5, 22.5)):
        p.append(mcube('Midrise_Ledge_%d' % i, (0, 0, z), (22.5, 18.5, 0.45), 'M_Concrete'))
    p.append(mcube('Midrise_Shopfront', (0, -9.05, 2.0), (18, 0.25, 3.0), 'M_Glass'))
    p.append(mcube('Midrise_Awning', (0, -9.7, 3.75), (19, 1.4, 0.16), 'M_AccentRed'))
    p.append(mcube('Midrise_Entrance', (0, -9.15, 2), (5, 0.2, 4), 'M_Glass'))
    p.append(mcube('Midrise_Roof', (0, 0, 26.5), (22, 18, 1), 'M_Roof'))
    p.append(mcube('Midrise_Unit', (5, 3, 28), (5, 4, 3), 'M_Metal'))
    p.append(mcube('Midrise_Billboard', (-3, -3.5, 30.5), (9, 0.5, 5), 'M_AccentBlue'))
    p.append(mcube('Midrise_BillboardFrame', (-3, -3.2, 30.5), (9.6, 0.35, 5.6), 'M_Metal'))
    p.append(mcube('Midrise_BillboardPost', (-7.2, -3.2, 28.6), (0.4, 0.4, 3.2), 'M_Metal'))
    p.append(mcube('Midrise_BillboardPost2', (1.2, -3.2, 28.6), (0.4, 0.4, 3.2), 'M_Metal'))
    return join_at_origin(p, 'Bld_Midrise')


def build_warehouse():
    p = []
    p.append(mcube('Warehouse_Body', (0, 0, 4), (30, 18, 8), 'M_Concrete'))
    p.append(mcube('Warehouse_Roof', (0, 0, 8.4), (31, 19, 0.8), 'M_Roof'))
    for i, x in enumerate(range(-12, 13, 4)):
        p.append(mcube('Warehouse_Rib_%d' % i, (x, 0, 8.95), (0.6, 19, 0.3), 'M_Roof'))
    p.append(mcube('Warehouse_Door', (0, -9.05, 2.6), (6, 0.2, 5.2), 'M_AccentYellow'))
    p.append(mcube('Warehouse_RollerA', (-8, -9.05, 3.0), (5.0, 0.2, 5.6), 'M_Metal'))
    p.append(mcube('Warehouse_RollerB', (8, -9.05, 3.0), (5.0, 0.2, 5.6), 'M_Metal'))
    p.append(mcube('Warehouse_WindowF', (0, -9.05, 6.4), (26, 0.15, 1.2), 'M_Glass'))
    p.append(mcube('Warehouse_WindowB', (0, 9.05, 6), (26, 0.15, 1.2), 'M_Glass'))
    p.append(mcube('Warehouse_WindowL', (-15.05, 0, 6), (0.15, 14, 1.2), 'M_Glass'))
    p.append(mcube('Warehouse_WindowR', (15.05, 0, 6), (0.15, 14, 1.2), 'M_Glass'))
    for i, (px, py) in enumerate(((-15.1, -9.1), (15.1, -9.1), (-15.1, 9.1), (15.1, 9.1))):
        p.append(mcube('Warehouse_Pilaster_%d' % i, (px, py, 4), (0.8, 0.8, 8), 'M_Concrete'))
    for i, x in enumerate((-8, 2, 10)):
        p.append(mcyl('Warehouse_Vent_%d' % i, (x, 3, 9.4), 0.8, 1.6, 'M_Metal', vertices=10))
    p.append(mcube('Warehouse_Duct', (-2, 6, 9.1), (14, 1.2, 0.8), 'M_Metal'))
    return join_at_origin(p, 'Bld_Warehouse')


def build_temple():
    p = []
    p.append(mcube('Temple_Platform', (0, 0, 0.75), (24, 18, 1.5), 'M_Concrete'))
    p.append(mcube('Temple_Step1', (0, -9.0, 0.9), (9, 1.4, 0.5), 'M_Concrete'))
    p.append(mcube('Temple_Step2', (0, -9.9, 0.45), (9, 1.4, 0.5), 'M_Concrete'))
    p.append(mcube('Temple_Hall', (0, 0, 4.5), (16, 12, 6), 'M_Wood'))
    for i, (px, py) in enumerate(((-7.4, -5.4), (7.4, -5.4), (-7.4, 5.4), (7.4, 5.4))):
        p.append(mcyl('Temple_Pillar_%d' % i, (px, py, 4.5), 0.45, 6, 'M_Wood', vertices=10))
    p.append(mcube('Temple_Roof1', (0, 0, 7.8), (20, 16, 1.2), 'M_Roof'))
    p.append(mcube('Temple_Wall2', (0, 0, 9.4), (12, 8, 2.4), 'M_Wood'))
    p.append(mcube('Temple_Roof2', (0, 0, 11), (15, 11, 1.2), 'M_Roof'))
    p.append(mcube('Temple_Ridge', (0, 0, 11.9), (10, 0.6, 0.6), 'M_Roof'))
    p.append(mcyl('Temple_ToriiPostL', (-4, -12, 5), 0.5, 10, 'M_AccentRed', vertices=10))
    p.append(mcyl('Temple_ToriiPostR', (4, -12, 5), 0.5, 10, 'M_AccentRed', vertices=10))
    p.append(mcube('Temple_ToriiTop', (0, -12, 10.2), (11, 0.9, 0.9), 'M_AccentRed'))
    p.append(mcube('Temple_ToriiMid', (0, -12, 8), (9, 0.6, 0.6), 'M_AccentRed'))
    for side, nm in ((-1, 'L'), (1, 'R')):
        lx = side * 9.5
        p.append(mcube('Temple_LanternBase' + nm, (lx, -10.0, 0.5), (1.0, 1.0, 1.0), 'M_Sidewalk'))
        p.append(mcyl('Temple_LanternPost' + nm, (lx, -10.0, 1.6), 0.18, 1.4, 'M_Sidewalk', vertices=8))
        p.append(mcube('Temple_LanternBox' + nm, (lx, -10.0, 2.55), (0.85, 0.85, 0.65), 'M_Lamp'))
        p.append(mcone('Temple_LanternCap' + nm, (lx, -10.0, 3.05), 0.75, 0.12, 0.4, 'M_Roof', vertices=4))
    return join_at_origin(p, 'Bld_Temple')


def build_house():
    p = []
    p.append(mcube('House_Body', (0, 0, 3), (12, 10, 6), 'M_Concrete'))
    p.append(mcone('House_RoofPyramid', (0, 0, 8), 8.6, 0.4, 4, 'M_Roof', vertices=4))
    p.append(mcube('House_Door', (0, -5.05, 1.1), (1.6, 0.2, 2.2), 'M_Wood'))
    p.append(mcube('House_Step', (0, -5.4, 0.12), (2.4, 0.8, 0.24), 'M_Sidewalk'))
    p.append(mcube('House_WindowFL', (-3.5, -5.05, 3.6), (1.8, 0.15, 1.5), 'M_Glass'))
    p.append(mcube('House_WindowFR', (3.5, -5.05, 3.6), (1.8, 0.15, 1.5), 'M_Glass'))
    p.append(mcube('House_WindowL', (-6.05, 0, 3.6), (0.15, 2.6, 1.5), 'M_Glass'))
    p.append(mcube('House_WindowR', (6.05, 0, 3.6), (0.15, 2.6, 1.5), 'M_Glass'))
    p.append(mcube('House_SillFL', (-3.5, -5.15, 2.8), (2.1, 0.3, 0.15), 'M_Sidewalk'))
    p.append(mcube('House_SillFR', (3.5, -5.15, 2.8), (2.1, 0.3, 0.15), 'M_Sidewalk'))
    p.append(mcube('House_Chimney', (3.6, 2.0, 8.6), (0.9, 0.9, 2.6), 'M_Concrete'))
    p.append(mcube('House_AC', (-6.35, 2.6, 5.4), (0.5, 1.0, 0.8), 'M_Metal'))
    p.append(mcube('House_FenceL', (-3.4, -6.0, 0.6), (4.0, 0.15, 1.2), 'M_Wood'))
    p.append(mcube('House_FenceR', (3.4, -6.0, 0.6), (4.0, 0.15, 1.2), 'M_Wood'))
    return join_at_origin(p, 'Bld_House')


def build_shop():
    p = []
    p.append(mcube('Shop_Body', (0, 0, 2.5), (16, 12, 5), 'M_Concrete'))
    p.append(mcube('Shop_RoofBand', (0, 0, 5.2), (16.4, 12.4, 0.5), 'M_Roof'))
    p.append(mcube('Shop_FrontGlass', (-2, -6.05, 2.2), (11, 0.15, 2.6), 'M_Glass'))
    for i, mx in enumerate((-6.0, -2.0, 2.0)):
        p.append(mcube('Shop_Mullion_%d' % i, (mx, -6.14, 2.2), (0.18, 0.12, 2.6), 'M_Roof'))
    p.append(mcube('Shop_Door', (5.5, -6.05, 1.2), (1.8, 0.2, 2.4), 'M_Glass'))
    p.append(mcube('Shop_Sign', (0, -6.18, 4.45), (10, 0.2, 0.9), 'M_AccentYellow'))
    p.append(mcube('Shop_SideWindowL', (-8.05, 0, 2.4), (0.15, 8, 1.6), 'M_Glass'))
    p.append(mcube('Shop_SideWindowR', (8.05, 0, 2.4), (0.15, 8, 1.6), 'M_Glass'))
    p.append(mcube('Shop_Awning', (0, -6.6, 3.7), (13, 1.0, 0.15), 'M_AccentRed'))
    p.append(mcube('Shop_BladeSign', (8.6, -6.7, 5.6), (0.22, 1.5, 3.2), 'M_AccentRed'))
    p.append(mcube('Shop_BladeSign2', (8.6, -6.7, 7.6), (0.22, 1.5, 0.9), 'M_AccentYellow'))
    p.append(mcube('Shop_RoofAC', (-4.5, 2.5, 5.9), (2.4, 2.0, 1.4), 'M_Metal'))
    p.append(mcube('Shop_BackDoor', (-5.5, 6.05, 1.2), (1.4, 0.2, 2.4), 'M_Wood'))
    p.append(mcube('Shop_Step', (0, -6.5, 0.08), (15, 0.9, 0.16), 'M_Sidewalk'))
    return join_at_origin(p, 'Bld_Shop')


def build_apartment():
    p = []
    p.append(mcube('Apartment_Body', (0, 0, 15), (18, 14, 30), 'M_Concrete'))
    for i, z in enumerate((3.0, 6.0, 9.0, 12.0, 15.0, 18.0, 21.0, 24.0, 27.0)):
        p.append(mcube('Apartment_Glass_%d' % i, (0, 0, z), (18.2, 14.2, 1.5), 'M_Glass'))
    for i, z in enumerate((4.5, 10.5, 16.5, 22.5)):
        p.append(mcube('Apartment_Balcony_%d' % i, (0, -7.35, z), (17, 0.8, 0.28), 'M_Roof'))
        p.append(mcube('Apartment_Rail_%d' % i, (0, -7.7, z + 0.55), (17, 0.08, 0.95), 'M_Metal'))
        for k, bx in enumerate((-7.6, 0.0, 7.6)):
            p.append(mcube('Apartment_Post_%d_%d' % (i, k), (bx, -7.7, z + 0.55), (0.12, 0.12, 0.95), 'M_Metal'))
    p.append(mcube('Apartment_StairCore', (-8.9, 0, 15), (1.4, 3.2, 30.2), 'M_Concrete'))
    p.append(mcube('Apartment_Roof', (0, 0, 30.4), (18.4, 14.4, 0.8), 'M_Roof'))
    p.append(mcube('Apartment_RoofUnit', (4, 3, 31.6), (4, 3, 2.4), 'M_Metal'))
    p.append(mcyl('Apartment_WaterTank', (-4.5, 3.5, 32.8), 1.8, 3.2, 'M_Metal', vertices=12))
    p.append(mcube('Apartment_Entrance', (0, -7.05, 1.4), (2.2, 0.2, 2.8), 'M_Glass'))
    p.append(mcube('Apartment_Canopy', (0, -7.9, 3.0), (4.2, 1.5, 0.25), 'M_Metal'))
    for i, (ax, az) in enumerate(((-5.5, 7.6), (2.5, 13.6), (5.5, 19.6), (-2.5, 25.6), (-5.5, 25.6))):
        p.append(mcube('Apartment_AC_%d' % i, (ax, -7.35, az), (1.1, 0.5, 0.7), 'M_Metal'))
    return join_at_origin(p, 'Bld_Apartment')


BUILDING_BUILDERS = {
    'tower': build_tower,
    'midrise': build_midrise,
    'warehouse': build_warehouse,
    'temple': build_temple,
    'house': build_house,
    'shop': build_shop,
    'apartment': build_apartment,
}


# ---------------------------------------------------------------------------
# Vehicles
# ---------------------------------------------------------------------------

def _wheels(prefix, xs, y, r, w):
    out = []
    for i, wx in enumerate(xs):
        for s, sy in enumerate((y, -y)):
            out.append(mcyl('%s_Wheel_%d_%d' % (prefix, i, s), (wx, sy, r), r, w, 'M_Tyre',
                            rot=(math.pi / 2, 0, 0)))
    return out


def build_car_sedan():
    p = [
        mcube('Sedan_Chassis', (0, 0, 0.62), (4.4, 1.8, 0.55), 'M_BodyBlue'),
        mcube('Sedan_Cabin', (0.1, 0, 1.08), (2.3, 1.62, 0.5), 'M_Glass'),
        mcube('Sedan_Roof', (0.1, 0, 1.36), (2.0, 1.5, 0.1), 'M_BodyBlue'),
        mcube('Sedan_HeadL', (2.2, 0.55, 0.72), (0.08, 0.35, 0.16), 'M_Headlight'),
        mcube('Sedan_HeadR', (2.2, -0.55, 0.72), (0.08, 0.35, 0.16), 'M_Headlight'),
        mcube('Sedan_TailL', (-2.2, 0.55, 0.72), (0.08, 0.35, 0.14), 'M_AccentRed'),
        mcube('Sedan_TailR', (-2.2, -0.55, 0.72), (0.08, 0.35, 0.14), 'M_AccentRed'),
    ]
    p += _wheels('Sedan', (-1.4, 1.4), 0.84, 0.34, 0.26)
    return join_at_origin(p, 'Car_Sedan')


def build_car_sports():
    p = [
        mcube('Sports_Body', (0, 0, 0.5), (4.3, 1.9, 0.42), 'M_BodyRed'),
        mcube('Sports_Cabin', (-0.1, 0, 0.86), (1.9, 1.45, 0.36), 'M_Glass'),
        mcube('Sports_Roof', (-0.1, 0, 1.07), (1.4, 1.35, 0.08), 'M_BodyRed'),
        mcube('Sports_Spoiler', (2.0, 0, 0.95), (0.35, 1.8, 0.07), 'M_Metal'),
        mcube('Sports_HeadL', (2.15, 0.55, 0.58), (0.08, 0.35, 0.12), 'M_Headlight'),
        mcube('Sports_HeadR', (2.15, -0.55, 0.58), (0.08, 0.35, 0.12), 'M_Headlight'),
    ]
    p += _wheels('Sports', (-1.35, 1.35), 0.86, 0.33, 0.28)
    return join_at_origin(p, 'Car_Sports')


def build_car_truck():
    p = [
        mcube('Truck_Chassis', (0, 0, 0.95), (6.6, 2.3, 0.5), 'M_Metal'),
        mcube('Truck_Cab', (-2.3, 0, 1.9), (2.0, 2.2, 1.9), 'M_BodyBlue'),
        mcube('Truck_Windshield', (-3.31, 0, 2.2), (0.06, 1.9, 0.8), 'M_Glass'),
        mcube('Truck_Box', (1.2, 0, 2.1), (4.0, 2.35, 2.6), 'M_BodyWhite'),
        mcube('Truck_HeadL', (-3.31, 0.7, 0.95), (0.06, 0.3, 0.16), 'M_Headlight'),
        mcube('Truck_HeadR', (-3.31, -0.7, 0.95), (0.06, 0.3, 0.16), 'M_Headlight'),
    ]
    p += _wheels('Truck', (-2.2, 2.2), 1.08, 0.46, 0.32)
    return join_at_origin(p, 'Car_Truck')


def build_car_police():
    p = [
        mcube('Police_Body', (0, 0, 0.62), (4.5, 1.85, 0.55), 'M_BodyWhite'),
        mcube('Police_Cabin', (0.1, 0, 1.08), (2.3, 1.65, 0.5), 'M_Glass'),
        mcube('Police_Roof', (0.1, 0, 1.36), (2.0, 1.5, 0.1), 'M_BodyWhite'),
        mcube('Police_LightBarR', (0.1, 0.25, 1.5), (0.5, 0.7, 0.14), 'M_AccentRed'),
        mcube('Police_LightBarB', (0.1, -0.25, 1.5), (0.5, 0.7, 0.14), 'M_AccentBlue'),
        mcube('Police_StripeL', (0.1, 0.93, 0.62), (1.6, 0.04, 0.3), 'M_AccentBlue'),
        mcube('Police_StripeR', (0.1, -0.93, 0.62), (1.6, 0.04, 0.3), 'M_AccentBlue'),
        mcube('Police_HeadL', (2.25, 0.55, 0.72), (0.08, 0.35, 0.16), 'M_Headlight'),
        mcube('Police_HeadR', (2.25, -0.55, 0.72), (0.08, 0.35, 0.16), 'M_Headlight'),
    ]
    p += _wheels('Police', (-1.4, 1.4), 0.84, 0.34, 0.26)
    return join_at_origin(p, 'Car_Police')


CAR_BUILDERS = (
    ('car_sedan.fbx', build_car_sedan),
    ('car_sports.fbx', build_car_sports),
    ('car_truck.fbx', build_car_truck),
    ('car_police.fbx', build_car_police),
)


# ---------------------------------------------------------------------------
# Characters: an anatomically proportioned low-poly human (facing -Y in
# Blender, which becomes +X forward in Unreal) with a 17-bone rig.
# ---------------------------------------------------------------------------

HUMAN_BONES = (
    # name, parent, head, tail (metres, character faces -Y)
    ('root', None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.12)),
    ('pelvis', 'root', (0.0, 0.0, 0.94), (0.0, 0.0, 1.04)),
    ('spine', 'pelvis', (0.0, 0.0, 1.04), (0.0, 0.0, 1.26)),
    ('chest', 'spine', (0.0, 0.0, 1.26), (0.0, 0.0, 1.50)),
    ('neck', 'chest', (0.0, 0.0, 1.50), (0.0, 0.0, 1.60)),
    ('head', 'neck', (0.0, 0.0, 1.60), (0.0, 0.0, 1.82)),
    ('upperarm_L', 'chest', (-0.235, 0.0, 1.44), (-0.258, 0.0, 1.16)),
    ('forearm_L', 'upperarm_L', (-0.258, 0.0, 1.16), (-0.264, -0.015, 0.90)),
    ('hand_L', 'forearm_L', (-0.264, -0.015, 0.90), (-0.268, -0.03, 0.79)),
    ('upperarm_R', 'chest', (0.235, 0.0, 1.44), (0.258, 0.0, 1.16)),
    ('forearm_R', 'upperarm_R', (0.258, 0.0, 1.16), (0.264, -0.015, 0.90)),
    ('hand_R', 'forearm_R', (0.264, -0.015, 0.90), (0.268, -0.03, 0.79)),
    ('thigh_L', 'pelvis', (-0.095, 0.0, 0.94), (-0.10, 0.0, 0.52)),
    ('shin_L', 'thigh_L', (-0.10, 0.0, 0.52), (-0.105, 0.01, 0.10)),
    ('foot_L', 'shin_L', (-0.105, 0.01, 0.10), (-0.105, -0.16, 0.045)),
    ('thigh_R', 'pelvis', (0.095, 0.0, 0.94), (0.10, 0.0, 0.52)),
    ('shin_R', 'thigh_R', (0.10, 0.0, 0.52), (0.105, 0.01, 0.10)),
    ('foot_R', 'shin_R', (0.105, 0.01, 0.10), (0.105, -0.16, 0.045)),
)

CHARACTER_VARIANTS = {
    'player': dict(pants='M_Pants', hair='M_Hair', hood=True, stripe='M_AccentBlue'),
    'civilian': dict(pants='M_Pants', hair='M_Hair', shirt='M_EyeWhite'),
    'yakuza': dict(pants='M_Suit', hair='M_Hair', tie='M_Tie', hat=True, shades=True),
    'racer': dict(pants='M_Pants', hair='M_Hair', stripe='M_BodyWhite'),
    'boss': dict(pants='M_ClothD', hair='M_Hair', robe='M_BossRobe'),
}


def h_sphere(name, loc, radii, material, segs=12, rings=8):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segs, ring_count=rings, radius=1.0, location=loc)
    ob = bpy.context.active_object
    ob.name = name
    ob.scale = radii
    paint(ob, material)
    _apply_xf(ob)
    return ob


def h_tube(name, p0, p1, r0, r1, material, segs=10):
    p0v, p1v = Vector(p0), Vector(p1)
    d = p1v - p0v
    length = d.length
    mid = (p0v + p1v) * 0.5
    bpy.ops.mesh.primitive_cone_add(vertices=segs, radius1=r0, radius2=r1,
                                    depth=length, location=tuple(mid))
    ob = bpy.context.active_object
    ob.name = name
    ob.rotation_mode = 'QUATERNION'
    ob.rotation_quaternion = Vector((0.0, 0.0, 1.0)).rotation_difference(d.normalized())
    paint(ob, material)
    _apply_xf(ob)
    return ob


def h_box(name, loc, size, material):
    ob = mcube(name, loc, size, material)
    _apply_xf(ob)
    return ob


def h_loft(name, rings, material, x=0.0, seg=14):
    """Closed lofted tube from elliptical rings [(z, rx, ry, cy), ...] bottom-up."""
    verts = []
    faces = []
    for (z, rx, ry, cy) in rings:
        for j in range(seg):
            a = 2.0 * math.pi * j / seg
            verts.append((x + rx * math.cos(a), cy + ry * math.sin(a), z))
    for i in range(len(rings) - 1):
        r0 = i * seg
        r1 = r0 + seg
        for j in range(seg):
            j2 = (j + 1) % seg
            faces.append((r0 + j, r0 + j2, r1 + j2, r1 + j))
    faces.append(tuple(reversed(range(seg))))
    top = (len(rings) - 1) * seg
    faces.append(tuple(range(top, top + seg)))
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.update()
    ob = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(ob)
    me.materials.append(mat(material))
    bm = bmesh.new()
    bm.from_mesh(me)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(me)
    bm.free()
    me.update()
    return ob


def humanoid_bone_parts(prefix, cloth, x=0.0, hat=False, robe=None,
                        pants='M_Pants', hair='M_Hair', shirt='M_EyeWhite',
                        tie=None, shades=False, hood=False, stripe=None):
    """Parts paired with the bone each part is rigidly skinned to."""
    parts = []

    def add(ob, bone):
        parts.append((ob, bone))

    def X(v):
        return x + v

    top = robe or cloth
    # pelvis / hips (trousers) with a flattened belt and buckle
    add(h_loft(prefix + '_Hips', [
        (0.84, 0.150, 0.100, 0.0), (0.92, 0.172, 0.114, 0.0),
        (1.00, 0.170, 0.112, 0.0), (1.05, 0.160, 0.104, 0.0),
    ], pants, x=x), 'pelvis')
    add(h_sphere(prefix + '_Belt', (X(0.0), 0.0, 1.005), (0.176, 0.118, 0.026), 'M_Shoes', 16, 6), 'pelvis')
    add(h_box(prefix + '_Buckle', (X(0.0), -0.118, 1.005), (0.05, 0.012, 0.036), 'M_Metal'), 'pelvis')
    # torso: lofted waist (spine) + jacket chest (chest bone)
    add(h_loft(prefix + '_Waist', [
        (0.99, 0.160, 0.104, 0.0), (1.07, 0.150, 0.098, 0.0),
        (1.17, 0.158, 0.102, 0.0), (1.25, 0.170, 0.108, 0.0),
    ], top, x=x), 'spine')
    add(h_loft(prefix + '_Chest', [
        (1.21, 0.168, 0.106, 0.0), (1.30, 0.182, 0.114, 0.0),
        (1.39, 0.198, 0.122, 0.0), (1.46, 0.208, 0.122, 0.0),
        (1.505, 0.185, 0.104, 0.0), (1.535, 0.085, 0.070, 0.0),
    ], top, x=x), 'chest')
    add(h_tube(prefix + '_Collar', (X(0.0), 0.0, 1.495), (X(0.0), 0.0, 1.545), 0.096, 0.080, top, 14), 'chest')
    if robe is None:
        add(h_box(prefix + '_Shirt', (X(0.0), -0.118, 1.425), (0.062, 0.022, 0.19), shirt), 'chest')
        if tie is not None:
            add(h_box(prefix + '_Tie', (X(0.0), -0.131, 1.34), (0.036, 0.016, 0.22), tie), 'chest')
        if stripe is not None:
            add(h_box(prefix + '_StripeL', (X(-0.112), -0.115, 1.37), (0.045, 0.022, 0.22), stripe), 'chest')
            add(h_box(prefix + '_StripeR', (X(0.112), -0.115, 1.37), (0.045, 0.022, 0.22), stripe), 'chest')
    if robe is not None:
        add(h_loft(prefix + '_RobeLower', [
            (0.05, 0.34, 0.27, 0.0), (0.55, 0.30, 0.24, 0.0),
            (1.00, 0.24, 0.19, 0.0), (1.12, 0.21, 0.16, 0.0),
        ], robe, x=x, seg=16), 'pelvis')
        add(h_sphere(prefix + '_Sash', (X(0.0), 0.0, 1.11), (0.20, 0.14, 0.05), 'M_AccentRed', 16, 6), 'spine')
    if hood:
        add(h_sphere(prefix + '_Hood', (X(0.0), 0.10, 1.47), (0.13, 0.08, 0.08), cloth, 10, 6), 'chest')
    # neck & head
    add(h_tube(prefix + '_Neck', (X(0.0), 0.0, 1.49), (X(0.0), 0.0, 1.62), 0.056, 0.05, 'M_Skin', 10), 'neck')
    add(h_sphere(prefix + '_Skull', (X(0.0), 0.0, 1.71), (0.095, 0.105, 0.115), 'M_Skin', 14, 10), 'head')
    add(h_sphere(prefix + '_Jaw', (X(0.0), -0.012, 1.638), (0.076, 0.088, 0.068), 'M_Skin', 12, 8), 'head')
    add(h_sphere(prefix + '_EarL', (X(-0.096), 0.008, 1.70), (0.016, 0.028, 0.038), 'M_Skin', 8, 6), 'head')
    add(h_sphere(prefix + '_EarR', (X(0.096), 0.008, 1.70), (0.016, 0.028, 0.038), 'M_Skin', 8, 6), 'head')
    nose = mcone(prefix + '_Nose', (X(0.0), -0.105, 1.688), 0.020, 0.006, 0.052, 'M_Skin', vertices=6)
    nose.rotation_euler = (math.pi / 2.0, 0.0, 0.0)
    _apply_xf(nose)
    add(nose, 'head')
    for side, nm in ((-1.0, 'L'), (1.0, 'R')):
        ex = X(side * 0.037)
        add(h_sphere(prefix + '_EyeWhite' + nm, (ex, -0.094, 1.727), (0.016, 0.010, 0.014), 'M_EyeWhite', 8, 6), 'head')
        add(h_sphere(prefix + '_Pupil' + nm, (ex, -0.103, 1.727), (0.0075, 0.006, 0.008), 'M_EyeDark', 6, 5), 'head')
        if not shades:
            add(h_box(prefix + '_Brow' + nm, (ex, -0.100, 1.749), (0.040, 0.012, 0.009), hair), 'head')
    add(h_box(prefix + '_Mouth', (X(0.0), -0.093, 1.652), (0.048, 0.014, 0.010), 'M_Lips'), 'head')
    if shades:
        add(h_box(prefix + '_Shades', (X(0.0), -0.101, 1.727), (0.118, 0.020, 0.030), 'M_EyeDark'), 'head')
        add(h_box(prefix + '_ShadesL', (X(-0.070), -0.085, 1.73), (0.012, 0.06, 0.014), 'M_EyeDark'), 'head')
        add(h_box(prefix + '_ShadesR', (X(0.070), -0.085, 1.73), (0.012, 0.06, 0.014), 'M_EyeDark'), 'head')
    # hair
    add(h_sphere(prefix + '_Hair', (X(0.0), 0.014, 1.752), (0.100, 0.106, 0.102), hair, 14, 8), 'head')
    add(h_box(prefix + '_Fringe', (X(0.0), -0.086, 1.787), (0.135, 0.024, 0.036), hair), 'head')
    add(h_sphere(prefix + '_HairBack', (X(0.0), 0.052, 1.69), (0.086, 0.06, 0.095), hair, 10, 6), 'head')
    if hat:
        add(h_tube(prefix + '_HatBrim', (X(0.0), 0.0, 1.79), (X(0.0), 0.0, 1.815), 0.155, 0.155, 'M_ClothD', 14), 'head')
        add(h_tube(prefix + '_HatCrown', (X(0.0), 0.0, 1.815), (X(0.0), 0.0, 1.925), 0.10, 0.092, 'M_ClothD', 14), 'head')
        add(h_tube(prefix + '_HatBand', (X(0.0), 0.0, 1.82), (X(0.0), 0.0, 1.845), 0.102, 0.101, 'M_AccentRed', 14), 'head')
    # arms
    for side, nm in ((-1.0, 'L'), (1.0, 'R')):
        sh = (X(side * 0.235), 0.0, 1.44)
        el = (X(side * 0.258), 0.0, 1.16)
        wr = (X(side * 0.264), -0.015, 0.90)
        if robe is not None:
            add(h_sphere(prefix + '_Shoulder' + nm, sh, (0.085, 0.09, 0.08), top, 10, 6), 'upperarm_' + nm)
            add(h_tube(prefix + '_UpperArm' + nm, sh, el, 0.105, 0.10, top, 10), 'upperarm_' + nm)
            add(h_sphere(prefix + '_Elbow' + nm, el, (0.098, 0.098, 0.098), top, 10, 6), 'forearm_' + nm)
            add(h_tube(prefix + '_Forearm' + nm, el, wr, 0.10, 0.13, top, 10), 'forearm_' + nm)
        else:
            add(h_sphere(prefix + '_Shoulder' + nm, sh, (0.068, 0.072, 0.066), top, 10, 6), 'upperarm_' + nm)
            add(h_tube(prefix + '_UpperArm' + nm, sh, el, 0.064, 0.052, top, 10), 'upperarm_' + nm)
            add(h_sphere(prefix + '_Elbow' + nm, el, (0.050, 0.050, 0.050), top, 10, 6), 'forearm_' + nm)
            add(h_tube(prefix + '_Forearm' + nm, el, wr, 0.049, 0.038, top, 10), 'forearm_' + nm)
        add(h_tube(prefix + '_Cuff' + nm, (X(side * 0.263), -0.012, 0.935), (X(side * 0.265), -0.016, 0.895),
                   0.044, 0.042, 'M_EyeWhite' if tie else top, 10), 'forearm_' + nm)
        add(h_sphere(prefix + '_Hand' + nm, (X(side * 0.266), -0.028, 0.850), (0.030, 0.044, 0.060), 'M_Skin', 10, 6), 'hand_' + nm)
        add(h_sphere(prefix + '_Thumb' + nm, (X(side * 0.240), -0.048, 0.874), (0.015, 0.026, 0.036), 'M_Skin', 8, 5), 'hand_' + nm)
    # legs
    for side, nm in ((-1.0, 'L'), (1.0, 'R')):
        hip = (X(side * 0.095), 0.0, 0.90)
        knee = (X(side * 0.10), 0.0, 0.52)
        ankle = (X(side * 0.105), 0.01, 0.10)
        add(h_tube(prefix + '_Thigh' + nm, hip, knee, 0.088, 0.064, pants, 10), 'thigh_' + nm)
        add(h_sphere(prefix + '_Knee' + nm, knee, (0.062, 0.065, 0.062), pants, 10, 6), 'shin_' + nm)
        add(h_tube(prefix + '_Shin' + nm, knee, ankle, 0.060, 0.042, pants, 10), 'shin_' + nm)
        add(h_tube(prefix + '_AnkleCuff' + nm, (X(side * 0.104), 0.01, 0.09), (X(side * 0.104), 0.01, 0.17),
                   0.048, 0.052, pants, 10), 'shin_' + nm)
        add(h_sphere(prefix + '_Shoe' + nm, (X(side * 0.105), -0.06, 0.052), (0.050, 0.130, 0.050), 'M_Shoes', 12, 6), 'foot_' + nm)
        add(h_box(prefix + '_Sole' + nm, (X(side * 0.105), -0.055, 0.013), (0.094, 0.245, 0.026), 'M_Shoes'), 'foot_' + nm)
    return parts


def build_humanoid(prefix, cloth, x=0.0, **variant):
    """Static (unrigged) humanoid; origin at the feet."""
    parts = humanoid_bone_parts(prefix, cloth, x, **variant)
    return join_at_origin([p for p, _bone in parts], prefix, origin=(x, 0.0, 0.0))


def build_armature(name, x=0.0):
    """17-bone humanoid armature (pelvis, spine, chest, neck, head, arms, legs)."""
    arm_data = bpy.data.armatures.new(name)
    arm = bpy.data.objects.new(name, arm_data)
    bpy.context.collection.objects.link(arm)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    eb = arm_data.edit_bones
    created = {}
    for bname, parent, head, tail in HUMAN_BONES:
        b = eb.new(bname)
        b.head = (x + head[0], head[1], head[2])
        b.tail = (x + tail[0], tail[1], tail[2])
        if parent is not None and parent in created:
            b.parent = created[parent]
        created[bname] = b
    bpy.ops.object.mode_set(mode='OBJECT')
    for pb in arm.pose.bones:
        pb.rotation_mode = 'XYZ'
    return arm


def build_rigged_humanoid(prefix, cloth, x=0.0, **variant):
    """Humanoid mesh with rigid vertex groups + armature modifier."""
    parts = humanoid_bone_parts(prefix, cloth, x, **variant)
    for ob, bone in parts:
        vg = ob.vertex_groups.new(name=bone)
        vg.add(list(range(len(ob.data.vertices))), 1.0, 'REPLACE')
    mesh_obj = join_at_origin([p for p, _bone in parts], prefix, origin=(x, 0.0, 0.0))
    # Constant armature name: the armature node becomes the FBX bone-tree root,
    # so every rigged character must share it to bind to one UE skeleton.
    arm = build_armature('HumanoidRig', x)
    mod = mesh_obj.modifiers.new('Armature', 'ARMATURE')
    mod.object = arm
    mesh_obj.parent = arm
    return mesh_obj, arm


def _swing_axis(arm, bone_name):
    """Pick the pose euler axis/sign that swings a bone's tail forward.
    Blender -Y is the character's front (Unreal +X after FBX import)."""
    pb = arm.pose.bones[bone_name]
    rest_tail = arm.matrix_world @ pb.bone.tail_local
    best = ('X', 1.0, 0.0)
    for axis, idx in (('X', 0), ('Z', 2)):
        pb.rotation_euler = (0.0, 0.0, 0.0)
        e = [0.0, 0.0, 0.0]
        e[idx] = 0.5
        pb.rotation_euler = e
        bpy.context.view_layer.update()
        tail = arm.matrix_world @ pb.tail
        score = -(tail.y - rest_tail.y)   # forward = -Y
        if abs(score) > abs(best[2]):
            best = (axis, 1.0 if score > 0 else -1.0, score)
    pb.rotation_euler = (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()
    return best[0], best[1]


def _make_action(arm, name, keys):
    """Create an action from {bone: [(frame, radians), ...]} (positive = forward)."""
    arm.animation_data_create()
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    arm.animation_data.action = act
    axes = {bone: _swing_axis(arm, bone) for bone in keys}
    for bone, frame_angles in keys.items():
        pb = arm.pose.bones[bone]
        axis, sign = axes[bone]
        idx = {'X': 0, 'Y': 1, 'Z': 2}[axis]
        for frame, angle in frame_angles:
            e = [0.0, 0.0, 0.0]
            e[idx] = sign * angle
            pb.rotation_euler = e
            pb.keyframe_insert(data_path='rotation_euler', frame=frame)
    for pb in arm.pose.bones:
        pb.rotation_euler = (0.0, 0.0, 0.0)
    arm.animation_data.action = None
    return act


def build_actions(arm):
    """Idle / Walk / Run / Aim actions for the 17-bone humanoid rig."""
    r = math.radians
    _make_action(arm, 'Idle', {
        'spine': [(1, r(1)), (21, r(2)), (41, r(1))],
        'chest': [(1, r(-1)), (21, r(1)), (41, r(-1))],
        'head': [(1, 0.0), (21, r(-2)), (41, 0.0)],
        'upperarm_L': [(1, r(3)), (21, r(5)), (41, r(3))],
        'upperarm_R': [(1, r(3)), (21, r(5)), (41, r(3))],
        'forearm_L': [(1, r(8)), (21, r(11)), (41, r(8))],
        'forearm_R': [(1, r(8)), (21, r(11)), (41, r(8))],
    })
    _make_action(arm, 'Walk', {
        'spine': [(1, r(3)), (13, r(3)), (25, r(3))],
        'thigh_L': [(1, r(28)), (13, r(-28)), (25, r(28))],
        'thigh_R': [(1, r(-28)), (13, r(28)), (25, r(-28))],
        'shin_L': [(1, r(-6)), (7, r(-4)), (13, r(-38)), (19, r(-12)), (25, r(-6))],
        'shin_R': [(1, r(-38)), (7, r(-12)), (13, r(-6)), (19, r(-4)), (25, r(-38))],
        'upperarm_L': [(1, r(-22)), (13, r(22)), (25, r(-22))],
        'upperarm_R': [(1, r(22)), (13, r(-22)), (25, r(22))],
        'forearm_L': [(1, r(14)), (13, r(28)), (25, r(14))],
        'forearm_R': [(1, r(28)), (13, r(14)), (25, r(28))],
    })
    _make_action(arm, 'Run', {
        'spine': [(1, r(9)), (9, r(9)), (17, r(9))],
        'chest': [(1, r(4)), (9, r(4)), (17, r(4))],
        'thigh_L': [(1, r(48)), (9, r(-42)), (17, r(48))],
        'thigh_R': [(1, r(-42)), (9, r(48)), (17, r(-42))],
        'shin_L': [(1, r(-12)), (5, r(-8)), (9, r(-70)), (13, r(-20)), (17, r(-12))],
        'shin_R': [(1, r(-70)), (5, r(-20)), (9, r(-12)), (13, r(-8)), (17, r(-70))],
        'upperarm_L': [(1, r(-42)), (9, r(42)), (17, r(-42))],
        'upperarm_R': [(1, r(42)), (9, r(-42)), (17, r(42))],
        'forearm_L': [(1, r(50)), (9, r(70)), (17, r(50))],
        'forearm_R': [(1, r(70)), (9, r(50)), (17, r(70))],
        'head': [(1, r(-6)), (17, r(-6))],
    })
    _make_action(arm, 'Aim', {
        'upperarm_R': [(1, r(72)), (21, r(72))],
        'forearm_R': [(1, r(12)), (21, r(12))],
        'upperarm_L': [(1, r(55)), (21, r(55))],
        'forearm_L': [(1, r(35)), (21, r(35))],
        'spine': [(1, r(-3)), (21, r(-3))],
        'head': [(1, r(2)), (21, r(2))],
    })


def export_skeletal_fbx(arm, mesh_obj, filename, with_anim=True):
    """Export an armature + skinned mesh (optionally with all actions)."""
    filepath = os.path.join(FBX_EXPORT_DIR, filename)
    bpy.ops.object.select_all(action='DESELECT')
    arm.select_set(True)
    mesh_obj.select_set(True)
    bpy.context.view_layer.objects.active = arm
    kwargs = dict(
        filepath=filepath,
        use_selection=True,
        apply_scale_options='FBX_SCALE_ALL',
        use_mesh_modifiers=True,
        object_types={'ARMATURE', 'MESH'},
        add_leaf_bones=False,
        bake_anim=with_anim,
        bake_anim_use_nla_strips=False,
        bake_anim_use_all_actions=False,
    )
    if with_anim:
        kwargs['bake_anim_use_all_actions'] = True
    bpy.ops.export_scene.fbx(**kwargs)
    print('Exported skeletal %s (%s)' % (filepath, 'with actions' if with_anim else 'no anim'))


def build_characters():
    """Static humanoids for the marker actors (npcs.fbx)."""
    specs = (
        ('NPC_Civilian', 'M_ClothA', 0.0, 'civilian'),
        ('NPC_Yakuza', 'M_ClothD', 3.0, 'yakuza'),
        ('NPC_Racer', 'M_ClothB', 6.0, 'racer'),
        ('NPC_Boss', 'M_ClothD', 9.0, 'boss'),
    )
    return [build_humanoid(prefix, cloth, x, **CHARACTER_VARIANTS[variant])
            for prefix, cloth, x, variant in specs]


def build_task_assets():
    """Small props for the numbered task tasks (task_1 .. task_7)."""
    out = {}
    for n in (1, 2, 5, 6, 7):
        out[n] = [
            mcube('Task%d_Collectible' % n, (n * 4.0, 0, 0.5), (1, 1, 1), 'M_AccentYellow'),
            mcube('Task%d_Marker' % n, (n * 4.0, 3, 2), (0.4, 0.4, 4), 'M_AccentBlue'),
        ]
    return out


# ---------------------------------------------------------------------------
# Layout, obstacles, manifest
# ---------------------------------------------------------------------------

def _placed_extents(btype, rot):
    """Axis-aligned half extents of a building footprint at rotation `rot`."""
    _fbx, sx, sy = BUILDING_TYPES[btype]
    th = math.radians(float(rot))
    c, s = abs(math.cos(th)), abs(math.sin(th))
    return (sx * 0.5) * c + (sy * 0.5) * s, (sx * 0.5) * s + (sy * 0.5) * c


def _is_keep_clear(cx_m, cy_m, hx_m, hy_m, margin=4.0):
    for px_km, py_km in KEEP_CLEAR_KM:
        px, py = px_km * 1000.0, py_km * 1000.0
        if abs(px - cx_m) <= hx_m + margin and abs(py - cy_m) <= hy_m + margin:
            return True
    return False


_PLACEMENTS_CACHE = None


def _generate_placements():
    """Deterministic dense city layout: 4x4 corner blocks + plaza frontage
    rows around every chapter plaza, plus an outer ring of buildings."""
    out = []
    lines = list(CITY_LINES_M)
    seed_base = 20261216
    for zone_idx, (zx_km, zy_km, _name) in enumerate(CHAPTER_ZONE_KM, 1):
        rng = random.Random(seed_base + zone_idx * 1013)
        zx, zy = zx_km * 1000.0, zy_km * 1000.0
        corner_pool = ZONE_CORNER_POOL[zone_idx]
        strip_pool = ZONE_STRIP_POOL[zone_idx]
        ring_pool = ZONE_RING_POOL[zone_idx]
        zone_items = []

        def add(btype, x, y, rot):
            hx, hy = _placed_extents(btype, rot)
            if _is_keep_clear(x, y, hx, hy, 4.0):
                return False
            zone_items.append({
                'zone': zone_idx, 'type': btype, 'index': len(zone_items),
                'x': round(x, 1), 'y': round(y, 1),
                'rot': round(float(rot) % 360.0, 1),
            })
            return True

        n_cells = len(lines) - 1
        for i in range(n_cells):
            for j in range(n_cells):
                if i == 2 and j == 2:
                    continue   # central plaza
                x0, x1 = lines[i] + CORRIDOR_HALF_M, lines[i + 1] - CORRIDOR_HALF_M
                y0, y1 = lines[j] + CORRIDOR_HALF_M, lines[j + 1] - CORRIDOR_HALF_M
                if i == 2:
                    # horizontal strip -> row of buildings facing the plaza
                    north = y0 > 0
                    rot = 0.0 if north else 180.0
                    cursor = x0 + BLOCK_MARGIN_M
                    while True:
                        btype = rng.choice(strip_pool)
                        hx, hy = _placed_extents(btype, rot)
                        w = hx * 2.0
                        if cursor + w > x1 - BLOCK_MARGIN_M:
                            break
                        px = cursor + hx
                        py = (y0 + BLOCK_MARGIN_M + hy) if north else (y1 - BLOCK_MARGIN_M - hy)
                        add(btype, zx + px, zy + py, rot)
                        cursor += w + rng.uniform(3.0, 13.0)
                elif j == 2:
                    # vertical strip -> row of buildings facing the plaza
                    east = x0 > 0
                    rot = 270.0 if east else 90.0
                    cursor = y0 + BLOCK_MARGIN_M
                    while True:
                        btype = rng.choice(strip_pool)
                        hx, hy = _placed_extents(btype, rot)
                        w = hy * 2.0
                        if cursor + w > y1 - BLOCK_MARGIN_M:
                            break
                        py = cursor + hy
                        px = (x0 + BLOCK_MARGIN_M + hx) if east else (x1 - BLOCK_MARGIN_M - hx)
                        add(btype, zx + px, zy + py, rot)
                        cursor += w + rng.uniform(3.0, 13.0)
                else:
                    # corner block: 4 corner buildings + optional centre building
                    corners = (
                        ('BL', (0.0, 270.0)), ('BR', (0.0, 90.0)),
                        ('TL', (270.0, 180.0)), ('TR', (90.0, 180.0)),
                    )
                    for cname, rots in corners:
                        btype = rng.choice(corner_pool)
                        rot = rng.choice(rots)
                        hx, hy = _placed_extents(btype, rot)
                        px = (x0 + BLOCK_MARGIN_M + hx) if cname in ('BL', 'TL') else (x1 - BLOCK_MARGIN_M - hx)
                        py = (y0 + BLOCK_MARGIN_M + hy) if cname in ('BL', 'BR') else (y1 - BLOCK_MARGIN_M - hy)
                        add(btype, zx + px, zy + py, rot)
                    if rng.random() < 0.55:
                        btype = rng.choice(corner_pool)
                        rot = rng.choice((0.0, 90.0, 180.0, 270.0))
                        add(btype, zx + (x0 + x1) * 0.5, zy + (y0 + y1) * 0.5, rot)

        # outer ring of buildings around the city (outside the parkway)
        for k in range(16):
            ang = 2.0 * math.pi * (k + 0.5) / 16.0 + rng.uniform(-0.05, 0.05)
            btype = rng.choice(ring_pool)
            _fbx, sx, sy = BUILDING_TYPES[btype]
            r = OUTER_BUILDING_RADIUS_M + math.hypot(sx, sy) * 0.5
            px, py = zx + r * math.cos(ang), zy + r * math.sin(ang)
            add(btype, px, py, math.degrees(ang) - 90.0)

        out.extend(zone_items)
    return out


def building_placements():
    global _PLACEMENTS_CACHE
    if _PLACEMENTS_CACHE is None:
        _PLACEMENTS_CACHE = _generate_placements()
    return _PLACEMENTS_CACHE


def building_obstacles_km():
    """XY footprints (km) of every placed building for C++ pathfinding."""
    boxes = []
    for p in building_placements():
        hx_m, hy_m = _placed_extents(p['type'], p.get('rot', 0.0))
        cx, cy = p['x'] / 1000.0, p['y'] / 1000.0
        hx, hy = hx_m / 1000.0, hy_m / 1000.0
        boxes.append({
            'name': 'Building_%d_%d_%s' % (p['zone'], p['index'], p['type']),
            'min': {'x': round(cx - hx, 4), 'y': round(cy - hy, 4)},
            'max': {'x': round(cx + hx, 4), 'y': round(cy + hy, 4)},
        })
    return boxes


def build_manifest():
    placements = building_placements()
    return {
        'map_size_km': MAP_SIZE_KM,
        'map_dimensions': '%s x %s km' % (MAP_SIZE_KM, MAP_SIZE_KM),
        'chapters': [
            {'id': i + 1, 'name': name, 'zone': {'x': zx, 'y': zy}}
            for i, (zx, zy, name) in enumerate(CHAPTER_ZONE_KM)
        ],
        'assets': FBX_MANIFEST,
        'building_types': {
            k: {'fbx': v[0], 'size_x_m': v[1], 'size_y_m': v[2]}
            for k, v in BUILDING_TYPES.items()
        },
        'building_placements': placements,
        'obstacles': building_obstacles_km(),
    }


def write_manifest():
    path = os.path.join(FBX_EXPORT_DIR, 'manifest.json')
    payload = build_manifest()
    with open(path, 'w', encoding='utf-8') as fh:
        json.dump(payload, fh, indent=2)
    print('Wrote %s (%d buildings, %d obstacles)'
          % (path, len(payload['building_placements']), len(payload['obstacles'])))


def export_fbx(objs, filename):
    """Export the given objects to <FBX_EXPORT_DIR>/<filename>."""
    filepath = os.path.join(FBX_EXPORT_DIR, filename)
    bpy.ops.object.select_all(action='DESELECT')
    for ob in objs:
        ob.select_set(True)
    bpy.context.view_layer.objects.active = objs[0] if objs else None
    bpy.ops.export_scene.fbx(
        filepath=filepath,
        use_selection=True,
        apply_scale_options='FBX_SCALE_ALL',
        use_mesh_modifiers=True,
        object_types={'MESH'},
    )
    print('Exported %s (%d objects)' % (filepath, len(objs)))


def main():
    clear_scene()
    export_fbx([build_terrain()], 'terrain.fbx')

    clear_scene()
    export_fbx([join_at_origin(build_terrain_features(), 'Terrain_Features')], 'terrain_features.fbx')

    clear_scene()
    export_fbx(build_mountains(), 'terrain_mountains.fbx')

    clear_scene()
    city_objs = build_city_assets()
    export_fbx(city_objs, 'city_assets.fbx')
    print('City assets: %d objects (%d buildings placed)'
          % (len(city_objs), len(building_placements())))

    for btype, (fname, _sx, _sy) in BUILDING_TYPES.items():
        clear_scene()
        export_fbx([BUILDING_BUILDERS[btype]()], fname)

    clear_scene()
    car_objs = [fn() for _fname, fn in CAR_BUILDERS]
    export_fbx(car_objs, 'vehicles.fbx')
    for ob, (fname, _fn) in zip(car_objs, CAR_BUILDERS):
        export_fbx([ob], fname)

    clear_scene()
    export_fbx(build_characters(), 'npcs.fbx')

    clear_scene()
    mesh_obj, arm = build_rigged_humanoid('Player_Character', 'M_ClothC', **CHARACTER_VARIANTS['player'])
    build_actions(arm)
    export_skeletal_fbx(arm, mesh_obj, 'player_character.fbx', with_anim=True)

    # Rigged NPC variants (no actions exported; they bind to the player's
    # skeleton + animations at import time via USkeletalMesh::SetSkeleton).
    npc_rig_specs = (
        ('npc_civilian.fbx', 'NPC_Civilian_Rigged', 'M_ClothA', 'civilian'),
        ('npc_yakuza.fbx', 'NPC_Yakuza_Rigged', 'M_Suit', 'yakuza'),
        ('npc_racer.fbx', 'NPC_Racer_Rigged', 'M_ClothB', 'racer'),
        ('npc_boss.fbx', 'NPC_Boss_Rigged', 'M_ClothD', 'boss'),
    )
    for fname, prefix, cloth, variant in npc_rig_specs:
        clear_scene()
        mesh_obj, arm = build_rigged_humanoid(prefix, cloth, **CHARACTER_VARIANTS[variant])
        export_skeletal_fbx(arm, mesh_obj, fname, with_anim=False)

    for n in (1, 2, 5, 6, 7):
        clear_scene()
        export_fbx(build_task_assets()[n], 'task_%d.fbx' % n)

    clear_scene()
    write_manifest()
    print('Blender base asset build complete: %d manifest entries'
          % sum(len(v) for v in FBX_MANIFEST.values()))


if __name__ == '__main__':
    main()
