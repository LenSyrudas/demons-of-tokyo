"""Bespoke animation authoring pipeline for Demons of Tokyo.

Reads the retargeted Quaternius UAL mocap library
(unreal_project/Content/Anim/demon_real_anims.bin) and authors a set of
original "Bespoke_*" clips by applying analytic, component-space additive
rotations to the 80-bone Rocketbox Bip01 pose data, then writes
unreal_project/Content/Anim/demon_bespoke_anims.bin.

At runtime FRealAvatarPose (DemonProceduralPose.cpp) loads the real mocap
library first and then merges this bespoke library on top, so clips named
Bespoke_* become available to NPCs and the player without touching the
upstream mocap data.

Run:
    python pipeline/animation/compile_bespoke_anims.py
    python pipeline/animation/compile_bespoke_anims.py --input <real.bin> --output <bespoke.bin>

Binary format (DRNA v1, little-endian, 30 fps):
    magic 'DRNA', u32 version, u32 fps, u32 clip_count
    per clip:
        u16 name_len + ascii name
        u32 frame_count, u8 loop, u32 bone_count
        bone_count * (u16 len + ascii bone name)
        per frame:
            f32 pelvis_dx, f32 pelvis_dy, f32 pelvis_dz   (normalised by pelvis height)
            bone_count * (f32 qx, f32 qy, f32 qz, f32 qw) (component-space delta from rest)

Quaternions are (x, y, z, w).  Additive rotations are applied in Unreal
component space (X forward, Y right, Z up): D' = E * D.
"""
import argparse
import json
import math
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT') or os.path.abspath(os.path.join(HERE, '..', '..'))
DEFAULT_INPUT = os.path.join(WORKSPACE_ROOT, 'unreal_project', 'Content', 'Anim', 'demon_real_anims.bin')
DEFAULT_OUTPUT = os.path.join(WORKSPACE_ROOT, 'unreal_project', 'Content', 'Anim', 'demon_bespoke_anims.bin')
MANIFEST_PATH = os.path.join(HERE, 'bespoke_anims.json')

FPS = 30


# ---------------------------------------------------------------------------
# Binary library I/O
# ---------------------------------------------------------------------------
def read_library(path):
    data = open(path, 'rb').read()
    if data[:4] != b'DRNA':
        raise ValueError('bad magic in %s' % path)
    off = 4

    def u8():
        nonlocal off
        v = data[off]
        off += 1
        return v

    def u16():
        nonlocal off
        v = struct.unpack_from('<H', data, off)[0]
        off += 2
        return v

    def u32():
        nonlocal off
        v = struct.unpack_from('<I', data, off)[0]
        off += 4
        return v

    def f32():
        nonlocal off
        v = struct.unpack_from('<f', data, off)[0]
        off += 4
        return v

    def s():
        nonlocal off
        n = u16()
        v = data[off:off + n].decode('ascii')
        off += n
        return v

    version, fps, count = struct.unpack_from('<III', data, off)
    off += 12
    if version != 1:
        raise ValueError('unsupported DRNA version %d' % version)
    clips = []
    for _ in range(count):
        name = s()
        frames = u32()
        loop = bool(u8())
        bone_count = u32()
        bones = [s() for _ in range(bone_count)]
        frame_data = []
        for _f in range(frames):
            pelvis = (f32(), f32(), f32())
            quats = [(f32(), f32(), f32(), f32()) for _b in range(bone_count)]
            frame_data.append((pelvis, quats))
        clips.append({
            'name': name,
            'frames': frames,
            'loop': loop,
            'bones': bones,
            'data': frame_data,
        })
    if off != len(data):
        raise ValueError('trailing bytes in %s: %d != %d' % (path, off, len(data)))
    return fps, clips


def write_library(path, fps, clips):
    out = bytearray()
    out += b'DRNA'
    out += struct.pack('<III', 1, fps, len(clips))
    for clip in clips:
        name_b = clip['name'].encode('ascii')
        out += struct.pack('<H', len(name_b)) + name_b
        out += struct.pack('<IBI', len(clip['data']), 1 if clip['loop'] else 0, len(clip['bones']))
        for b in clip['bones']:
            bb = b.encode('ascii')
            out += struct.pack('<H', len(bb)) + bb
        for pelvis, quats in clip['data']:
            out += struct.pack('<3f', *pelvis)
            for q in quats:
                out += struct.pack('<4f', *q)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as fh:
        fh.write(out)
    return len(out)


# ---------------------------------------------------------------------------
# Quaternion helpers (x, y, z, w)
# ---------------------------------------------------------------------------
def q_axis_angle(ax, ay, az, angle):
    n = math.sqrt(ax * ax + ay * ay + az * az)
    if n < 1e-9 or abs(angle) < 1e-12:
        return (0.0, 0.0, 0.0, 1.0)
    s = math.sin(angle * 0.5) / n
    return (ax * s, ay * s, az * s, math.cos(angle * 0.5))


def q_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def q_norm(q):
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w)
    if n < 1e-12:
        return (0.0, 0.0, 0.0, 1.0)
    return (x / n, y / n, z / n, w / n)


def q_x(angle):
    return q_axis_angle(1.0, 0.0, 0.0, angle)


def q_y(angle):
    return q_axis_angle(0.0, 1.0, 0.0, angle)


def q_z(angle):
    return q_axis_angle(0.0, 0.0, 1.0, angle)


def smoothstep(edge0, edge1, x):
    if edge1 == edge0:
        return 0.0 if x < edge0 else 1.0
    t = max(0.0, min(1.0, (x - edge0) / (edge1 - edge0)))
    return t * t * (3.0 - 2.0 * t)


def pulse(t, center, half_width):
    """Smooth 0..1..0 bump centred at `center` (all in loop phase 0..1)."""
    d = abs(t - center)
    if d >= half_width:
        return 0.0
    return 0.5 + 0.5 * math.cos(math.pi * d / half_width)


# ---------------------------------------------------------------------------
# Bone groups on the 80-bone Rocketbox Bip01 skeleton
# ---------------------------------------------------------------------------
def arm_bones(side):
    prefix = 'Bip01-%s-' % side
    names = [prefix + 'UpperArm', prefix + 'Forearm', prefix + 'Hand']
    for finger in range(5):
        names.append(prefix + 'Finger%d' % finger)
        for seg in range(1, 3):
            names.append(prefix + 'Finger%d%d' % (finger, seg))
    return names


L_ARM = arm_bones('L')
R_ARM = arm_bones('R')
SPINE = ['Bip01-Spine', 'Bip01-Spine1', 'Bip01-Spine2']
HEAD = ['Bip01-Neck', 'Bip01-Head']


def apply_delta(quats, bone_names, bone_index, group, q_delta):
    """Left-multiply the component-space delta of every bone in `group`."""
    if q_delta == (0.0, 0.0, 0.0, 1.0):
        return
    for bone in group:
        idx = bone_index.get(bone)
        if idx is None:
            continue
        quats[idx] = q_norm(q_mul(q_delta, quats[idx]))


def make_clip(name, loop, frames, base, base_fps, bones, bone_index, author_fn, description):
    """Sample `base` cyclically for `frames` and let author_fn(t_phase, t_sec,
    pelvis, quats, add) add bespoke motion in place."""
    base_frames = base['frames']
    data = []
    for f in range(frames):
        t_sec = f / float(base_fps)
        phase = f / float(frames)
        src = base['data'][f % base_frames]
        pelvis = list(src[0])
        quats = list(src[1])

        def add(group, q_delta):
            apply_delta(quats, bones, bone_index, group, q_delta)

        author_fn(phase, t_sec, pelvis, add)
        data.append((tuple(pelvis), [q_norm(q) for q in quats]))
    return {
        'name': name,
        'frames': frames,
        'loop': loop,
        'bones': list(bones),
        'data': data,
        'description': description,
        'base': base['name'],
    }


# ---------------------------------------------------------------------------
# Bespoke clip authors
# ---------------------------------------------------------------------------
def author_victory(phase, t_sec, pelvis, add):
    """Both arms thrust overhead and pump twice; chest lifts, small bounce."""
    pump = math.sin(2.0 * math.pi * 2.0 * phase)
    left = q_x(-2.30 + 0.16 * pump)
    right = q_x(2.30 - 0.16 * pump)
    # Slight outward flare so the hands clear the head silhouette.
    left = q_mul(q_y(-0.18), left)
    right = q_mul(q_y(0.18), right)
    add(L_ARM, left)
    add(R_ARM, right)
    add(SPINE, q_x(-0.07 + 0.03 * pump))
    add(HEAD, q_x(-0.12 - 0.04 * pump))
    pelvis[2] += 0.018 * abs(math.sin(2.0 * math.pi * 2.0 * phase))


def author_dance(phase, t_sec, pelvis, add):
    """Club two-step: hip sway, counter-rotating torso, alternating arm pumps."""
    w = 2.0 * math.pi * phase
    sway = math.sin(w * 2.0)
    add(['Bip01-Pelvis'], q_z(0.26 * sway))
    add(SPINE, q_z(-0.22 * sway))
    add(HEAD, q_mul(q_z(0.10 * sway), q_x(0.08 * math.sin(w * 4.0))))
    left_arm = q_mul(q_y(-0.25), q_x(-1.35 + 0.55 * sway))
    right_arm = q_mul(q_y(0.25), q_x(1.35 + 0.55 * sway))
    add(L_ARM, left_arm)
    add(R_ARM, right_arm)
    # Forearms pump opposite to the upper arms for a more danced silhouette.
    add(['Bip01-L-Forearm', 'Bip01-L-Hand'], q_x(-0.35 - 0.25 * sway))
    add(['Bip01-R-Forearm', 'Bip01-R-Hand'], q_x(0.35 - 0.25 * sway))
    pelvis[1] += 0.022 * sway
    pelvis[2] += 0.026 * abs(math.sin(w * 2.0))


def author_bow(phase, t_sec, pelvis, add):
    """Respectful 45-degree bow: bend in, hold, rise back to the idle pose."""
    bend = smoothstep(0.12, 0.34, phase) * (1.0 - smoothstep(0.66, 0.90, phase))
    add(SPINE, q_y(0.78 * bend))
    add(HEAD, q_y(-0.22 * bend))
    add(L_ARM, q_mul(q_y(-0.10 * bend), q_x(-0.10 * bend)))
    add(R_ARM, q_mul(q_y(0.10 * bend), q_x(0.10 * bend)))
    pelvis[2] -= 0.012 * bend


def author_shopkeeper(phase, t_sec, pelvis, add):
    """Friendly shopkeeper: talks, waves with the right hand, bows once."""
    wave = math.sin(2.0 * math.pi * 5.0 * phase)
    raise_amt = 0.55 + 0.45 * smoothstep(0.05, 0.20, phase) * (1.0 - smoothstep(0.80, 0.95, phase))
    right_arm = q_mul(q_y(0.30), q_x(1.65 * raise_amt + 0.14 * wave))
    add(R_ARM, right_arm)
    add(['Bip01-R-Forearm', 'Bip01-R-Hand'], q_y(0.18 * wave))
    bow = pulse(phase, 0.62, 0.16)
    add(SPINE, q_y(0.34 * bow))
    add(HEAD, q_y(-0.14 * bow))
    add(HEAD, q_z(0.10 * math.sin(2.0 * math.pi * phase)))
    pelvis[2] += 0.006 * math.sin(2.0 * math.pi * 2.0 * phase)


def author_boss(phase, t_sec, pelvis, add):
    """Menacing boss idle on top of folded arms: slow torso scan, heavy nod."""
    w = 2.0 * math.pi * phase
    add(['Bip01-Pelvis'], q_z(0.09 * math.sin(w)))
    add(SPINE, q_z(0.10 * math.sin(w)))
    add(HEAD, q_mul(q_z(-0.18 * math.sin(w)), q_x(0.06 * math.sin(w * 2.0 + 0.6))))
    add(['Bip01-L-Clavicle'], q_x(-0.04 * math.sin(w * 2.0)))
    add(['Bip01-R-Clavicle'], q_x(0.04 * math.sin(w * 2.0)))
    pelvis[1] += 0.008 * math.sin(w)


def author_finisher(phase, t_sec, pelvis, add):
    """Melee combo finisher: hard torso twist, forward lunge and arm drive."""
    swing = math.sin(math.pi * phase)
    add(SPINE, q_z(0.38 * swing))
    add(HEAD, q_z(-0.22 * swing))
    add(L_ARM, q_x(-0.28 * swing))
    add(R_ARM, q_x(-0.18 * swing))
    pelvis[0] += 0.045 * swing


CLIP_SPECS = (
    # name, loop, frames, base clip, author, description
    ('Bespoke_Victory_Loop', True, 75, 'Idle_Loop', author_victory,
     'Victory celebration: arms overhead pumping twice with a chest lift and bounce.'),
    ('Bespoke_Dance_Loop', True, 150, 'Idle_Loop', author_dance,
     'Night-market club two-step: hip sway, torso twist, alternating arm pumps.'),
    ('Bespoke_Bow', False, 75, 'Idle_Loop', author_bow,
     'Respectful bow: spine bends forward, holds, then returns to idle.'),
    ('Bespoke_Shopkeeper_Loop', True, 176, 'Idle_Talking_Loop', author_shopkeeper,
     'Shopkeeper idle: talks, raises and waves right hand, bows once per loop.'),
    ('Bespoke_Boss_Loop', True, 150, 'Idle_FoldArms_Loop', author_boss,
     'Boss folded-arms idle: slow torso scan, heavy head nod, shoulder roll.'),
    ('Bespoke_Finisher', False, 30, 'Punch_Cross', author_finisher,
     'Melee combo finisher: torso twist, forward lunge and heavy arm drive.'),
)


def compile_library(input_path, output_path, manifest_path=MANIFEST_PATH):
    fps, source_clips = read_library(input_path)
    by_name = {c['name']: c for c in source_clips}
    bones = by_name['Idle_Loop']['bones']
    bone_index = {b: i for i, b in enumerate(bones)}
    for required in ('Idle_Loop', 'Idle_Talking_Loop', 'Idle_FoldArms_Loop'):
        if required not in by_name:
            raise RuntimeError('source library is missing base clip %s' % required)
    bespoke = []
    manifest = {'version': 1, 'fps': fps, 'source': os.path.relpath(input_path, WORKSPACE_ROOT).replace('\\', '/'),
                'clips': []}
    for name, loop, frames, base_name, author, desc in CLIP_SPECS:
        base = by_name[base_name]
        clip = make_clip(name, loop, frames, base, fps, bones, bone_index, author, desc)
        bespoke.append(clip)
        manifest['clips'].append({
            'name': name,
            'loop': loop,
            'frames': frames,
            'seconds': round(frames / float(fps), 3),
            'base_clip': base_name,
            'description': desc,
        })
        print('BESPOKE ANIM: %-24s %3d frames %.2fs loop=%d base=%s'
              % (name, frames, frames / float(fps), 1 if loop else 0, base_name))
    size = write_library(output_path, fps, bespoke)
    if manifest_path:
        os.makedirs(os.path.dirname(manifest_path), exist_ok=True)
        with open(manifest_path, 'w', encoding='utf-8') as fh:
            json.dump(manifest, fh, indent=2)
    print('BESPOKE ANIM: wrote %s (%d clips, %d bytes)' % (output_path, len(bespoke), size))
    return manifest


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--input', default=DEFAULT_INPUT)
    ap.add_argument('--output', default=DEFAULT_OUTPUT)
    ap.add_argument('--manifest', default=MANIFEST_PATH)
    args = ap.parse_args()
    if not os.path.isfile(args.input):
        print('BESPOKE ANIM: source library missing: %s' % args.input, file=sys.stderr)
        return 1
    compile_library(args.input, args.output, args.manifest)
    return 0


if __name__ == '__main__':
    sys.exit(main())
