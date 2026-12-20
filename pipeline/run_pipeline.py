"""One-command runner for the Demons of Tokyo bespoke art/animation/voice pipeline.

Usage:
    python pipeline/run_pipeline.py                 # art -> anim -> voice -> verify
    python pipeline/run_pipeline.py --stage anim    # one stage (art|anim|voice|verify)
    python pipeline/run_pipeline.py --stages anim voice
    python pipeline/run_pipeline.py --stage art --skip-verify

Stage outputs:
    art    pipeline/art/export/*.fbx + bespoke_manifest.json   (Blender 5.1)
    anim   unreal_project/Content/Anim/demon_bespoke_anims.bin (pure Python)
    voice  audio/voice/VO_*.wav + voice_manifest.json          (Windows SAPI)
    verify pipeline/verify_pipeline.py                         (pure Python)

After the stages, rebuild the Unreal level with build_unreal.py so the FBX and
voice WAVs are imported and spawned; the animation binary is loaded directly
from Content/Anim by FRealAvatarPose at runtime.
"""
import argparse
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.environ.get('SWARM_WORKSPACE_ROOT') or os.path.abspath(os.path.join(HERE, '..'))
ART_SCRIPT = os.path.join(HERE, 'art', 'blender_bespoke_assets.py')
ANIM_SCRIPT = os.path.join(HERE, 'animation', 'compile_bespoke_anims.py')
VOICE_SCRIPT = os.path.join(HERE, 'voice', 'generate_voice.py')
VERIFY_SCRIPT = os.path.join(HERE, 'verify_pipeline.py')
DEFAULT_BLENDER = r'C:\Program Files\Blender Foundation\Blender 5.1\blender.exe'
STAGES = ('art', 'anim', 'voice', 'verify')


def find_blender():
    env = os.environ.get('BLENDER_EXE')
    if env and os.path.isfile(env):
        return env
    if os.path.isfile(DEFAULT_BLENDER):
        return DEFAULT_BLENDER
    return shutil.which('blender')


def run_stage(stage):
    env = dict(os.environ)
    env['SWARM_WORKSPACE_ROOT'] = ROOT
    if stage == 'art':
        blender = find_blender()
        if not blender:
            print('PIPELINE: Blender not found (set BLENDER_EXE); skipping art stage')
            return 0
        cmd = [blender, '--background', '--python', ART_SCRIPT]
    elif stage == 'anim':
        cmd = [sys.executable, ANIM_SCRIPT]
    elif stage == 'voice':
        cmd = [sys.executable, VOICE_SCRIPT]
    elif stage == 'verify':
        cmd = [sys.executable, VERIFY_SCRIPT]
    else:
        raise ValueError('unknown stage: %s' % stage)
    print('PIPELINE: running %s -> %s' % (stage, ' '.join(cmd)))
    proc = subprocess.run(cmd, env=env)
    if proc.returncode != 0:
        raise RuntimeError('pipeline stage %s failed with exit %d' % (stage, proc.returncode))
    return proc.returncode


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--stage', choices=STAGES, help='run a single stage')
    ap.add_argument('--stages', nargs='+', choices=STAGES, help='run these stages in order')
    ap.add_argument('--skip-verify', action='store_true', help='skip the verify stage in the default run')
    args = ap.parse_args()
    if args.stage:
        stages = [args.stage]
    elif args.stages:
        stages = args.stages
    else:
        stages = ['art', 'anim', 'voice'] + ([] if args.skip_verify else ['verify'])
    try:
        for stage in stages:
            run_stage(stage)
    except Exception as exc:
        print('PIPELINE FAILED: %s' % exc, file=sys.stderr)
        return 1
    print('PIPELINE: done (%s)' % ', '.join(stages))
    return 0


if __name__ == '__main__':
    sys.exit(main())
