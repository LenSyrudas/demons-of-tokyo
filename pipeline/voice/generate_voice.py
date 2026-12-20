"""Bespoke voice-over pipeline for Demons of Tokyo.

Reads pipeline/voice/voice_lines.json, renders every line offline with Windows
SAPI (System.Speech) via sapi_render.ps1, applies a category-specific DSP chain
(clean / dispatch / police radio / music radio), trims silence, normalises, and
writes 22.05 kHz mono 16-bit WAVs to audio/voice/<id>.wav plus
pipeline/voice/voice_manifest.json.

build_unreal.py's ensure_voice_audio() imports those WAVs as /Game/Audio/VO_*,
and ADemonGameMode plays them with matching subtitles (dispatch, fixer, police
wanted escalation, radio station idents).

Run:
    python pipeline/voice/generate_voice.py
    python pipeline/voice/generate_voice.py --only VO_Dispatch_Start
    python pipeline/voice/generate_voice.py --list

Requirements: Windows PowerShell with System.Speech (built into Windows 10/11)
and the desktop voices Microsoft David Desktop / Microsoft Zira Desktop.
"""
import argparse
import array
import importlib.util
import json
import math
import os
import random
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import wave

HERE = os.path.dirname(os.path.abspath(__file__))
WORKSPACE_ROOT = os.environ.get('SWARM_WORKSPACE_ROOT') or os.path.abspath(os.path.join(HERE, '..', '..'))
SCRIPT_PATH = os.path.join(HERE, 'voice_lines.json')
RENDER_PS1 = os.path.join(HERE, 'sapi_render.ps1')
OUT_DIR = os.path.join(WORKSPACE_ROOT, 'audio', 'voice')
MANIFEST_PATH = os.path.join(HERE, 'voice_manifest.json')
MODELS_DIR = os.path.join(HERE, 'models')
SR = 22050
PIPER_BASE_URL = 'https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/'
# Public-domain Piper voices (see each voice's MODEL_CARD in rhasspy/piper-voices).
PIPER_VOICES = {
    'ljspeech': ('ljspeech/high/en_US-ljspeech-high', 'en_US-ljspeech-high'),
    'norman': ('norman/medium/en_US-norman-medium', 'en_US-norman-medium'),
}
PIPER_LENGTH_SCALE = {0: 1.0, 1: 0.94, 2: 0.88}


# ---------------------------------------------------------------------------
# WAV + DSP helpers
# ---------------------------------------------------------------------------
def read_wav(path):
    with wave.open(path, 'rb') as wf:
        if wf.getnchannels() != 1 or wf.getsampwidth() != 2:
            raise ValueError('expected mono 16-bit WAV: %s' % path)
        sr = wf.getframerate()
        raw = wf.readframes(wf.getnframes())
    pcm = array.array('h')
    pcm.frombytes(raw)
    return sr, [v / 32768.0 for v in pcm]


def write_wav(path, samples, sr=SR):
    pcm = array.array('h')
    for s in samples:
        v = int(max(-1.0, min(1.0, s)) * 32767.0)
        pcm.append(v)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with wave.open(path, 'wb') as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


def highpass(x, sr, fc):
    a = math.exp(-2.0 * math.pi * fc / sr)
    y = [0.0] * len(x)
    prev_x = 0.0
    prev_y = 0.0
    for i, v in enumerate(x):
        prev_y = a * (prev_y + v - prev_x)
        prev_x = v
        y[i] = prev_y
    return y


def lowpass(x, sr, fc):
    a = 1.0 - math.exp(-2.0 * math.pi * fc / sr)
    y = [0.0] * len(x)
    prev = 0.0
    for i, v in enumerate(x):
        prev = prev + a * (v - prev)
        y[i] = prev
    return y


def trim_silence(x, threshold=0.012, pad_s=0.035, sr=SR):
    if not x:
        return x
    peak = max(abs(v) for v in x) or 1.0
    th = threshold * peak
    start = 0
    while start < len(x) and abs(x[start]) < th:
        start += 1
    end = len(x) - 1
    while end > start and abs(x[end]) < th:
        end -= 1
    pad = int(pad_s * sr)
    start = max(0, start - pad)
    end = min(len(x), end + pad + 1)
    return x[start:end]


def fade_edges(x, sr=SR, ms=8.0):
    n = max(1, int(sr * ms / 1000.0))
    n = min(n, len(x) // 2)
    for i in range(n):
        w = i / float(n)
        x[i] *= w
        x[-1 - i] *= w
    return x


def normalize(x, peak=0.90):
    m = max(abs(v) for v in x) if x else 0.0
    if m < 1e-9:
        return x
    k = peak / m
    return [v * k for v in x]


def process_category(samples, sr, category, seed):
    x = trim_silence(samples, sr=sr)
    rnd = random.Random(seed)
    if category == 'clean':
        x = highpass(x, sr, 90.0)
        x = lowpass(x, sr, 7600.0)
        peak = 0.92
    elif category == 'dispatch':
        x = highpass(x, sr, 160.0)
        x = lowpass(x, sr, 5200.0)
        x = [math.tanh(v * 1.25) for v in x]
        peak = 0.90
    elif category == 'police':
        x = highpass(x, sr, 280.0)
        x = lowpass(x, sr, 3200.0)
        x = [math.tanh(v * 2.0) for v in x]
        # Subtle squelch noise bed, kept very low so speech stays intelligible.
        x = [v + rnd.uniform(-1.0, 1.0) * 0.006 for v in x]
        x = lowpass(x, sr, 3100.0)
        peak = 0.88
    elif category == 'radio':
        x = highpass(x, sr, 180.0)
        x = lowpass(x, sr, 5600.0)
        x = [math.tanh(v * 1.35) for v in x]
        peak = 0.92
    else:
        x = highpass(x, sr, 90.0)
        peak = 0.92
    x = normalize(x, peak)
    x = fade_edges(x, sr)
    return x


# ---------------------------------------------------------------------------
# Rendering
# ---------------------------------------------------------------------------
def load_script():
    with open(SCRIPT_PATH, 'r', encoding='utf-8') as fh:
        return json.load(fh)


def piper_available():
    return (importlib.util.find_spec('piper') is not None or importlib.util.find_spec('piper_tts') is not None)


def ensure_piper_model(name):
    """Download a public-domain Piper voice ONNX + JSON into pipeline/voice/models."""
    if name not in PIPER_VOICES:
        raise RuntimeError('unknown Piper voice: %s' % name)
    rel, stem = PIPER_VOICES[name]
    os.makedirs(MODELS_DIR, exist_ok=True)
    onnx = os.path.join(MODELS_DIR, stem + '.onnx')
    cfg = os.path.join(MODELS_DIR, stem + '.onnx.json')
    for local, remote in ((onnx, rel + '.onnx'), (cfg, rel + '.onnx.json')):
        if not os.path.isfile(local) or os.path.getsize(local) < 1000:
            urllib.request.urlretrieve(PIPER_BASE_URL + remote, local)
    return onnx


def render_piper(lines, speakers, tmp_dir, jobs):
    """Render each line with Piper neural TTS (offline ONNX voices)."""
    needed = sorted({speakers[l['speaker']].get('piper_voice', 'norman') for l in lines})
    models = {name: ensure_piper_model(name) for name in needed}
    for line, job in zip(lines, jobs):
        spk = speakers[line['speaker']]
        model = models[spk.get('piper_voice', 'norman')]
        rate = spk.get('rate', 0)
        cmd = [sys.executable, '-m', 'piper', '-m', model, '-f', job['out'],
               '--length-scale', str(PIPER_LENGTH_SCALE.get(rate, 1.0))]
        proc = subprocess.run(cmd, input=line['text'], capture_output=True, text=True, encoding='utf-8')
        if proc.returncode != 0 or not os.path.isfile(job['out']):
            sys.stderr.write(proc.stdout + '\n' + proc.stderr + '\n')
            raise RuntimeError('Piper render failed for %s' % line['id'])
    return 'piper-neural (%s)' % ', '.join(sorted({PIPER_VOICES[n][1] for n in needed}))


def render_sapi(lines, speakers, tmp_dir, jobs):
    """Fallback: offline Windows SAPI (System.Speech) via sapi_render.ps1."""
    jobs_path = os.path.join(tmp_dir, 'jobs.json')
    with open(jobs_path, 'w', encoding='utf-8') as fh:
        json.dump(jobs, fh, indent=2)
    powershell = shutil.which('powershell') or shutil.which('pwsh')
    if not powershell:
        raise RuntimeError('PowerShell is required for the Windows SAPI voice renderer')
    cmd = [powershell, '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', RENDER_PS1, '-JobsJson', jobs_path]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write(proc.stdout + '\n' + proc.stderr + '\n')
        raise RuntimeError('SAPI render failed (exit %d)' % proc.returncode)
    return 'windows-sapi'


def render(only=None, keep_raw=False, verbose=True, provider='auto'):
    script = load_script()
    speakers = script['speakers']
    lines = script['lines']
    if only:
        lines = [l for l in lines if l['id'] in only]
    if not lines:
        print('VOICE: no matching lines')
        return []
    os.makedirs(OUT_DIR, exist_ok=True)
    tmp_dir = tempfile.mkdtemp(prefix='demon_voice_')
    jobs = []
    for line in lines:
        spk = speakers[line['speaker']]
        jobs.append({
            'id': line['id'],
            'voice': spk['voice'],
            'rate': spk.get('rate', 0),
            'text': line['text'],
            'out': os.path.join(tmp_dir, line['id'] + '.raw.wav').replace('\\', '/'),
        })

    use_piper = provider == 'piper' or (provider == 'auto' and piper_available())
    provider_label = 'windows-sapi'
    if use_piper:
        try:
            provider_label = render_piper(lines, speakers, tmp_dir, jobs)
        except Exception as exc:
            if provider == 'piper':
                raise
            print('VOICE: Piper unavailable (%s); falling back to SAPI' % exc)
            provider_label = render_sapi(lines, speakers, tmp_dir, jobs)
    else:
        provider_label = render_sapi(lines, speakers, tmp_dir, jobs)

    manifest = {
        'version': 1,
        'provider': provider_label,
        'sample_rate': SR,
        'script': 'pipeline/voice/voice_lines.json',
        'lines': [],
    }
    rendered = []
    for line, job in zip(lines, jobs):
        spk = speakers[line['speaker']]
        raw_path = job['out']
        if not os.path.isfile(raw_path):
            raise RuntimeError('SAPI produced no WAV for %s' % line['id'])
        sr, samples = read_wav(raw_path)
        if sr != SR:
            raise RuntimeError('unexpected sample rate %d for %s' % (sr, line['id']))
        processed = process_category(samples, sr, spk.get('category', 'clean'), line['id'])
        out_path = os.path.join(OUT_DIR, line['id'] + '.wav')
        write_wav(out_path, processed, sr)
        duration = len(processed) / float(sr)
        entry = {
            'id': line['id'],
            'speaker': line['speaker'],
            'category': spk.get('category', 'clean'),
            'voice': spk.get('piper_voice', spk['voice']) if provider_label.startswith('piper') else spk['voice'],
            'piper_voice': spk.get('piper_voice', ''),
            'rate': spk.get('rate', 0),
            'text': line['text'],
            'subtitle': line.get('subtitle', ''),
            'seconds': round(duration, 3),
            'file': os.path.relpath(out_path, WORKSPACE_ROOT).replace('\\', '/'),
        }
        manifest['lines'].append(entry)
        rendered.append(entry)
        if verbose:
            print('VOICE: %-22s %5.2fs  %-8s %s' % (entry['id'], duration, entry['category'], entry['text']))
    if not only:
        with open(MANIFEST_PATH, 'w', encoding='utf-8') as fh:
            json.dump(manifest, fh, indent=2)
        print('VOICE: wrote %s and %d WAVs' % (MANIFEST_PATH, len(rendered)))
    if keep_raw:
        print('VOICE: raw SAPI files kept in %s' % tmp_dir)
    else:
        shutil.rmtree(tmp_dir, ignore_errors=True)
    return rendered


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--only', nargs='*', help='render only these line IDs')
    ap.add_argument('--list', action='store_true', help='list scripted lines and exit')
    ap.add_argument('--keep-raw', action='store_true', help='keep raw renders in the temp folder')
    ap.add_argument('--provider', choices=['auto', 'piper', 'sapi'], default='auto',
                    help='auto: Piper neural TTS when installed, else Windows SAPI')
    args = ap.parse_args()
    script = load_script()
    if args.list:
        for line in script['lines']:
            print('%-22s %-8s %s' % (line['id'], line['speaker'], line['text']))
        return 0
    try:
        render(set(args.only) if args.only else None, keep_raw=args.keep_raw, provider=args.provider)
    except Exception as exc:
        print('VOICE FAILED: %s' % exc, file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
