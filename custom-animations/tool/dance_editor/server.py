"""NFL 2K5 Dance Editor: a local web app for making and tuning celebration
dances and putting them straight into the game.

    python server.py [--root E:\\2K5Remade] [--port 8765] [--no-browser]

Started by "Dance Editor.cmd" in custom-animations. Serves the page in web\
on http://127.0.0.1:<port>/ (this PC only) and these calls:

  GET  /api/info              skeleton, menu rows, clip slots, videos, projects
  GET  /api/source?...        a dance as per-frame bone rotations + root path
         kind=json&path=build\\full\\x.json   a retarget/hand-keyed source JSON
         kind=installed&slot=NAME            the clip the game plays now (custom bank)
         kind=retail&slot=NAME               the disc's own clip in that slot
  GET  /api/project?name=N, POST /api/project      editor projects (projects\\*.k5dance)
  POST /api/install           bake -> build_clip.py (15 fps, stock 0x02 format,
                              8-byte trajectory, <= 25,472 bytes) -> install_same_name.py
                              (every custom clip already installed is kept) -> read back
                              -> menu row in <root>\\custom-animations\\celebrations.txt
  GET  /video/<n>             a reference video (HTTP Range, for seeking)

Nothing here writes the disc files: install_same_name.py builds the custom
bank in original\\VC_53450030.celebrations and the game reads that instead.
"""
import argparse
import dataclasses
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import threading
import time
import webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, unquote, urlparse

HERE = Path(__file__).resolve().parent
TOOL = HERE.parent
CA = TOOL.parent                               # ...\custom-animations
WEB = HERE / 'web'
PROJECTS = CA / 'projects'
OUT = CA / 'build' / 'editor'
sys.path.insert(0, str(TOOL))
import install_same_name as ISN  # noqa: E402

SKELETON = json.loads((TOOL / 'lib' / 'player_skeleton.json').read_text())
# packed channel c -> logical bone (pose_to_2k5.channel_logical); bones 16/21 are derived wrist twists
CH_BONE = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 22, 23, 24]
SLOT_BYTES = ISN.SLOT                          # 25,472
RATE = 15
# The rows the game shipped with before the rows file existed (src/nfl2k5_video_menu.c defaults).
DEFAULT_ROWS = [('Griddy', 'ANM_CELEBRATE_USER_R_27'), ('Slide', 'ANM_CELEBRATE_USER_L_27'),
                ('Stank', 'ANM_CELEBRATE_USER_R_26'), ('Slickback', 'ANM_CELEBRATE_USER_L_26'),
                ('Carnell Stomp', 'ANM_CELEBRATE_USER_L_25')]
# Editable sources the dances were built from (custom-animations\build).
SOURCE_JSON = {
    'ANM_CELEBRATE_USER_L_25': 'build/full/carnellstomp.json',
    'ANM_CELEBRATE_USER_R_27': 'build/full15/fortnite_emote_test.json',
    'ANM_CELEBRATE_USER_L_27': 'build/full15/slide.json',
    'ANM_CELEBRATE_USER_R_26': 'build/full15/stank.json',
    'ANM_CELEBRATE_USER_L_26': 'build/full15/slickback.json',
}
DEFAULT_VIDEO = {'ANM_CELEBRATE_USER_L_25': r'D:\dance-tutorial-slowed-down-ytmp4.savetube.vip.mp4'}
MAX_ROWS = 24                                  # src/nfl2k5_video_menu.c CUSTOM_MAX
FREE_RE = re.compile(r'^ANM_CELEBRATE_USER_([LR]_)?\d+$')
LABEL_RE = re.compile(r'^[A-Za-z0-9 .,!&\'()+\-]{1,31}$')


def log(*a):
    print(time.strftime('%H:%M:%S'), *a, flush=True)


# --------------------------------------------------------------------- celebration bank
class Bank:
    def __init__(self, root):
        self.root = root
        self.retail = root / 'original' / 'vc_53450030'
        self.custom = root / 'original' / 'VC_53450030.celebrations' / 'VC_53450030'
        index = (self.retail / '0').read_bytes()
        _, size, block = struct.unpack_from('<III', index, 0x0C + 36 * 4 + ISN.ENTRY * 12)
        if size != ISN.SLOTS * SLOT_BYTES:
            raise SystemExit('unexpected celebration bank size %#x' % size)
        before = sum(struct.unpack_from('<I', index, 0x0C + i * 4)[0] for i in range(3)) * 0x800
        self.start = block * 0x800 - before
        with open(self.retail / '3', 'rb') as f:
            self.names = []
            for s in range(ISN.SLOTS):
                f.seek(self.start + s * SLOT_BYTES)
                self.names.append(ISN.record_name(f.read(512)))
        xbe = (root / 'original' / 'default.xbe').read_bytes()
        # A clip no game code names: a user celebration whose name is nowhere in the XBE
        # (the 37 retail rows name theirs there). Crib / with-ball clips are left alone.
        self.free = {n for n in self.names if FREE_RE.match(n) and (n.encode('utf-16le') + b'\0\0') not in xbe}
        self.refused = None                     # slots a mod pack overlay reads part of (filled in the background)

    def slot(self, name):
        return self.names.index(name)

    def record(self, name, installed=True):
        path = self.custom / '3' if installed and (self.custom / '3').exists() else self.retail / '3'
        with open(path, 'rb') as f:
            f.seek(self.start + self.slot(name) * SLOT_BYTES)
            raw = f.read(SLOT_BYTES)
        n = struct.unpack_from('<I', raw, 4)[0] + 32
        return raw[:n], path

    def changed_slots(self):
        """Slots whose installed clip differs from the retail one (the custom clips in the game now)."""
        if not (self.custom / '3').exists():
            return []
        out = []
        with open(self.retail / '3', 'rb') as a, open(self.custom / '3', 'rb') as b:
            for s, name in enumerate(self.names):
                a.seek(self.start + s * SLOT_BYTES); b.seek(self.start + s * SLOT_BYTES)
                if a.read(SLOT_BYTES) != b.read(SLOT_BYTES):
                    out.append(name)
        return out

    def compute_refused(self):
        try:
            refs = ISN.pack_refs(self.root)
            bad = set()
            for s, name in enumerate(self.names):
                lo = self.start + s * SLOT_BYTES
                if any(r[0] < lo + SLOT_BYTES and r[1] > lo and not (r[0] <= lo and r[1] >= lo + SLOT_BYTES) for r in refs):
                    bad.add(name)
            self.refused = bad
            log('mod pack check: %d slot(s) a pack reads part of: %s' % (len(bad), ', '.join(sorted(bad & self.free)) or '-'))
        except Exception as exc:                # noqa: BLE001
            log('mod pack check failed:', exc)
            self.refused = set()


def decode_record(rec):
    """SMCD record -> (rate, per-frame 25 bone locals, root path cm). Uses the mod
    tools' parser and the title sampler's channel map (mirror flag honoured)."""
    sys.path.insert(0, str(TOOL / 'lib'))
    from k5anim import A  # noqa: E402
    clip = A.parse_archive_span(rec, 'editor')
    clip = dataclasses.replace(clip, family='player')
    root = clip.roots[0]
    if root.channels != 23:
        raise ValueError('not a 23-channel player clip (%d channels)' % root.channels)
    from k5anim import qm  # noqa: E402
    rots = A.native_rotations(clip)
    mirrored = 1 if root.flags & 4 else 0
    bones, path = [], []
    for k in range(root.frames):
        pose = []
        for logical in range(25):
            ch = qm.PLAYER_MAP[logical * 2 + mirrored]
            if ch < 0:
                pose.append([1.0, 0.0, 0.0, 0.0]); continue
            w, x, y, z = rots[k][ch]
            pose.append([w, x, -y, -z] if mirrored else [w, x, y, z])
        bones.append(pose)
        x, y, z = struct.unpack_from('<3h', clip.body, root.trajectory + root.stride * k)
        if root.flags & 4:
            x = -x
        path.append([x / 10.0, y / 10.0, z / 10.0])
    return root.rate, bones, path, {'flags': root.flags, 'frames': root.frames, 'channels': root.channels}


def json_source(path):
    doc = json.loads(path.read_text())
    rot, traj = doc['rotations_wxyz'], doc['trajectory_mm']
    bones = []
    for fr in rot:
        b = [[1.0, 0.0, 0.0, 0.0] for _ in range(25)]
        for c, q in enumerate(fr):
            b[CH_BONE[c]] = [float(v) for v in q]
        bones.append(b)
    out = {'rate_hz': float(doc['rate_hz']), 'frames': len(bones), 'bones_wxyz': bones,
           'root_cm': [[v / 10.0 for v in t[:3]] for t in traj]}
    if 'contacts' in doc:
        out['contacts'] = doc['contacts']
    if 'video_time_s' in doc:
        out['video_time_s'] = doc['video_time_s']
    return out


# --------------------------------------------------------------------- menu rows file
def rows_path(root):
    return root / 'custom-animations' / 'celebrations.txt'


def read_rows(root):
    p = rows_path(root)
    if not p.exists():
        return list(DEFAULT_ROWS), False
    rows = []
    for line in p.read_text(encoding='utf-8', errors='replace').splitlines():
        line = line.split('#', 1)[0].strip()
        if '=' not in line:
            continue
        label, slot = (s.strip() for s in line.rsplit('=', 1))
        if label and slot:
            rows.append((label, slot))
    return rows[:MAX_ROWS], True


def write_rows(root, rows):
    p = rows_path(root)
    p.parent.mkdir(parents=True, exist_ok=True)
    text = ['# NFL 2K5 custom celebrations: the rows after the 37 built-in ones in',
            '# Features > Celebrations. One row per line:  Menu name = clip slot',
            '# Read when the game starts (restart it after a change). The Dance Editor',
            '# (E:\\NFL2K5-PC\\custom-animations\\Dance Editor.cmd) writes this file.',
            '# Delete the file to get the game\'s built-in list back.', '']
    text += ['%s = %s' % r for r in rows]
    tmp = p.with_suffix('.tmp')
    tmp.write_text('\n'.join(text) + '\n', encoding='utf-8')
    tmp.replace(p)


# --------------------------------------------------------------------- app state
class App:
    def __init__(self, root):
        self.root = root
        self.bank = Bank(root)
        self.lock = threading.Lock()
        threading.Thread(target=self.bank.compute_refused, daemon=True).start()
        self.videos = self.find_videos()

    def find_videos(self):
        cands = [Path(r'D:\dance-tutorial-slowed-down-ytmp4.savetube.vip.mp4')]
        for d in (Path.home() / 'Downloads', CA / 'videos'):
            if d.is_dir():
                cands += sorted(p for p in d.iterdir() if p.suffix.lower() in ('.mp4', '.webm', '.m4v', '.mov'))
        seen, out = set(), []
        for p in cands:
            if p.is_file() and str(p).lower() not in seen:
                seen.add(str(p).lower()); out.append(p)
        return out

    def info(self):
        rows, from_file = read_rows(self.root)
        b = self.bank
        row_slots = {s for _, s in rows}
        installed = set(b.changed_slots())
        slots = []
        for n in sorted(b.free | row_slots):
            if n not in b.names:
                continue
            slots.append({'name': n, 'free': n in b.free, 'row': next((l for l, s in rows if s == n), None),
                          'installed': n in installed,
                          'refused': (n in b.refused) if b.refused is not None else None})
        dances = []
        for i, (label, slot) in enumerate(rows):
            src = SOURCE_JSON.get(slot)
            dances.append({'label': label, 'slot': slot, 'row': 37 + i + 1, 'installed': slot in installed,
                           'json': src if src and (CA / src).exists() else None,
                           'video': DEFAULT_VIDEO.get(slot)})
        projects = sorted(({'name': p.stem, 'modified': p.stat().st_mtime} for p in PROJECTS.glob('*.k5dance')),
                          key=lambda d: -d['modified']) if PROJECTS.is_dir() else []
        return {'root': str(self.root), 'skeleton': SKELETON['bones'], 'rate': RATE, 'slot_bytes': SLOT_BYTES,
                'rows': [{'label': l, 'slot': s} for l, s in rows], 'rows_file': str(rows_path(self.root)),
                'rows_file_exists': from_file, 'max_rows': MAX_ROWS, 'slots': slots, 'dances': dances,
                'retail_clips': [n for n in b.names if n.startswith('ANM_CELEBRATE')],
                'videos': [{'id': i, 'name': p.name, 'path': str(p)} for i, p in enumerate(self.videos)],
                'projects': projects, 'game_running': game_running()}

    def source(self, q):
        kind = q.get('kind', ['json'])[0]
        if kind == 'json':
            rel = q['path'][0]
            p = (CA / rel).resolve()
            if CA.resolve() not in p.parents or p.suffix.lower() != '.json':
                raise ValueError('source must be a .json under custom-animations')
            out = json_source(p)
            out['source'] = {'kind': 'json', 'path': rel}
            return out
        slot = q['slot'][0]
        if slot not in self.bank.names:
            raise ValueError('no clip slot named %s' % slot)
        rec, path = self.bank.record(slot, installed=(kind == 'installed'))
        rate, bones, rootp, meta = decode_record(rec)
        return {'rate_hz': float(rate), 'frames': len(bones), 'bones_wxyz': bones, 'root_cm': rootp,
                'source': {'kind': kind, 'slot': slot, 'file': str(path), 'bytes': len(rec), **meta}}

    # ----------------------------------------------------------------- install
    def install(self, req):
        slot, label = req['slot'], req.get('label', '').strip()
        b = self.bank
        rows, _ = read_rows(self.root)
        if slot not in b.names:
            raise ValueError('no clip slot named %s' % slot)
        if slot not in b.free and slot not in {s for _, s in rows}:
            raise ValueError('%s is a clip the game itself uses; pick a free slot' % slot)
        if b.refused and slot in b.refused:
            raise ValueError('a mod pack reads part of %s; pick another slot' % slot)
        if label and not LABEL_RE.match(label):
            raise ValueError('menu name: letters, digits, spaces and . , ! & \' ( ) + - only, up to 31 characters')
        rate = int(req.get('rate_hz', RATE))
        if rate != RATE:
            raise ValueError('the game plays celebration clips at 15 fps; got %d' % rate)
        rot, traj = req['rotations_wxyz'], req['trajectory_mm']
        if len(rot) < 2 or len(rot) != len(traj) or any(len(f) != 23 for f in rot):
            raise ValueError('bad baked animation (need frames x 23 channels and a root path)')
        with self.lock:
            OUT.mkdir(parents=True, exist_ok=True)
            keep = OUT / 'keep'
            keep.mkdir(exist_ok=True)
            src = OUT / (slot + '.json')
            clip = OUT / (slot + '.smcd')
            src.write_text(json.dumps({'schema': 'nfl2k5_full_retarget/v1', 'source': {'file': 'dance editor',
                                       'project': req.get('project')}, 'rate_hz': RATE, 'frames': len(rot),
                                       'rotations_wxyz': rot, 'trajectory_mm': traj}))
            steps = []
            r = run([sys.executable, str(TOOL / 'build_clip.py'), str(src), slot, str(clip), '--retail-traj'])
            steps.append(r)
            if r['code'] != 0:
                return {'ok': False, 'error': 'build_clip.py failed: ' + (r['err'] or r['out'])[-600:], 'steps': steps}
            rec = clip.read_bytes()
            if len(rec) > SLOT_BYTES:
                return {'ok': False, 'error': '%d bytes is over the %d-byte slot' % (len(rec), SLOT_BYTES), 'steps': steps}
            if rec[:4] != b'SMCD' or struct.unpack_from('<I', rec, 4)[0] + 32 != len(rec):
                return {'ok': False, 'error': 'build_clip.py wrote a bad record', 'steps': steps}
            # every custom clip in the game now stays (the installer starts from the retail bank)
            jobs = []
            for other in b.changed_slots():
                if other == slot:
                    continue
                orec, _ = b.record(other, installed=True)
                kp = keep / (other + '.smcd')
                kp.write_bytes(orec)
                jobs.append('%s=%s' % (kp, other))
            jobs.append('%s=%s' % (clip, slot))
            r = run([sys.executable, str(TOOL / 'install_same_name.py'), str(self.root)] + jobs)
            steps.append(r)
            if r['code'] != 0:
                err = (r['err'] or r['out'])[-800:]
                if 'PermissionError' in err or 'being used' in err or 'Access is denied' in err:
                    err = 'The game has the celebration bank open. Close NFL 2K5 and press Install again.\n' + err
                return {'ok': False, 'error': 'install_same_name.py failed: ' + err, 'steps': steps}
            back, path = b.record(slot, installed=True)
            if back != rec:
                return {'ok': False, 'error': 'read-back of %s does not match the built clip' % slot, 'steps': steps}
            # menu row
            changed_rows = False
            idx = next((i for i, (_, s) in enumerate(rows) if s == slot), None)
            if idx is None:
                if len(rows) >= MAX_ROWS:
                    return {'ok': False, 'error': 'installed, but the menu already has %d custom rows' % MAX_ROWS, 'steps': steps}
                rows.append((label or slot.replace('ANM_CELEBRATE_', '').title(), slot)); idx = len(rows) - 1
                changed_rows = True
            elif label and rows[idx][0] != label:
                rows[idx] = (label, slot); changed_rows = True
            if changed_rows or not rows_path(self.root).exists():
                write_rows(self.root, rows)
            frames = len(rot)
            log('installed %s (%d frames, %d bytes) row %d "%s"' % (slot, frames, len(rec), 37 + idx + 1, rows[idx][0]))
            return {'ok': True, 'slot': slot, 'label': rows[idx][0], 'row': 37 + idx + 1, 'frames': frames,
                    'seconds': (frames - 1) / RATE, 'bytes': len(rec), 'limit': SLOT_BYTES,
                    'sha256': hashlib.sha256(rec).hexdigest(), 'bank': str(path), 'kept': len(jobs) - 1,
                    'rows_changed': changed_rows, 'game_running': game_running(),
                    'clip': str(clip), 'steps': steps}

    def set_rows(self, req):
        rows = [(r['label'].strip(), r['slot']) for r in req['rows']]
        for label, slot in rows:
            if not LABEL_RE.match(label):
                raise ValueError('bad menu name %r' % label)
            if slot not in self.bank.names or not slot.startswith('ANM_CELEBRATE_'):
                raise ValueError('bad slot %r' % slot)
        if len(rows) > MAX_ROWS:
            raise ValueError('at most %d rows' % MAX_ROWS)
        write_rows(self.root, rows)
        return {'ok': True, 'rows': [{'label': l, 'slot': s} for l, s in rows]}


def run(cmd):
    p = subprocess.run(cmd, capture_output=True, text=True, cwd=str(CA.parent))
    log('$', ' '.join(Path(c).name if i < 2 else c for i, c in enumerate(cmd))[:300], '->', p.returncode)
    return {'cmd': ' '.join(cmd), 'code': p.returncode, 'out': p.stdout[-4000:], 'err': p.stderr[-4000:]}


def game_running():
    try:
        out = subprocess.run(['tasklist', '/FI', 'IMAGENAME eq NFL2K5.exe', '/NH'], capture_output=True, text=True,
                             timeout=10).stdout
        return 'NFL2K5.exe' in out
    except Exception:                           # noqa: BLE001
        return False


def safe_name(name):
    name = re.sub(r'[^A-Za-z0-9 _.\-]', '', name or '').strip()[:60]
    if not name:
        raise ValueError('project name needed')
    return name


# --------------------------------------------------------------------- HTTP
TYPES = {'.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8',
         '.json': 'application/json', '.png': 'image/png', '.svg': 'image/svg+xml', '.mp4': 'video/mp4',
         '.webm': 'video/webm', '.m4v': 'video/mp4', '.mov': 'video/quicktime'}


class Handler(BaseHTTPRequestHandler):
    app: App = None
    protocol_version = 'HTTP/1.1'

    def log_message(self, fmt, *args):
        if '/video/' not in self.path:
            log(self.address_string(), fmt % args)

    def send_json(self, obj, code=200):
        data = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header('Content-Type', 'application/json')
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def body(self):
        n = int(self.headers.get('Content-Length', 0))
        return json.loads(self.rfile.read(n) or b'{}')

    def do_GET(self):
        u = urlparse(self.path)
        q = parse_qs(u.query)
        try:
            if u.path == '/api/info':
                return self.send_json(self.app.info())
            if u.path == '/api/source':
                return self.send_json(self.app.source(q))
            if u.path == '/api/project':
                p = PROJECTS / (safe_name(q['name'][0]) + '.k5dance')
                return self.send_json(json.loads(p.read_text()))
            if u.path.startswith('/video/'):
                return self.video(int(u.path.rsplit('/', 1)[1]))
            return self.static(u.path)
        except (BrokenPipeError, ConnectionResetError, ConnectionAbortedError):
            pass
        except Exception as exc:                # noqa: BLE001
            log('error', u.path, repr(exc))
            try:
                self.send_json({'ok': False, 'error': str(exc)}, 400)
            except Exception:                   # noqa: BLE001
                pass

    def do_POST(self):
        u = urlparse(self.path)
        try:
            if u.path == '/api/install':
                return self.send_json(self.app.install(self.body()))
            if u.path == '/api/project':
                req = self.body()
                PROJECTS.mkdir(parents=True, exist_ok=True)
                p = PROJECTS / (safe_name(req['name']) + '.k5dance')
                tmp = p.with_suffix('.tmp')
                tmp.write_text(json.dumps(req['project']), encoding='utf-8')
                tmp.replace(p)
                log('saved', p)
                return self.send_json({'ok': True, 'path': str(p)})
            if u.path == '/api/rows':
                return self.send_json(self.app.set_rows(self.body()))
            self.send_json({'ok': False, 'error': 'unknown call'}, 404)
        except Exception as exc:                # noqa: BLE001
            log('error', u.path, repr(exc))
            self.send_json({'ok': False, 'error': str(exc)}, 400)

    def static(self, path):
        path = unquote(path)
        if path == '/':
            path = '/index.html'
        p = (WEB / path.lstrip('/')).resolve()
        if WEB.resolve() not in p.parents or not p.is_file():
            return self.send_json({'ok': False, 'error': 'not found'}, 404)
        data = p.read_bytes()
        self.send_response(200)
        self.send_header('Content-Type', TYPES.get(p.suffix.lower(), 'application/octet-stream'))
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-cache')
        self.end_headers()
        self.wfile.write(data)

    def video(self, i):
        p = self.app.videos[i]
        size = p.stat().st_size
        rng = self.headers.get('Range')
        start, end = 0, size - 1
        if rng and rng.startswith('bytes='):
            a, _, z = rng[6:].partition('-')
            start = int(a) if a else max(0, size - int(z))
            end = int(z) if a and z else size - 1
            end = min(end, size - 1)
            self.send_response(206)
            self.send_header('Content-Range', 'bytes %d-%d/%d' % (start, end, size))
        else:
            self.send_response(200)
        self.send_header('Content-Type', TYPES.get(p.suffix.lower(), 'video/mp4'))
        self.send_header('Accept-Ranges', 'bytes')
        self.send_header('Content-Length', str(end - start + 1))
        self.end_headers()
        with open(p, 'rb') as f:
            f.seek(start)
            left = end - start + 1
            while left > 0:
                chunk = f.read(min(1 << 16, left))
                if not chunk:
                    break
                self.wfile.write(chunk)
                left -= len(chunk)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--root', default=os.environ.get('NFL2K5_DANCE_ROOT', r'E:\2K5Remade'))
    ap.add_argument('--port', type=int, default=8765)
    ap.add_argument('--no-browser', action='store_true')
    a = ap.parse_args()
    root = Path(a.root)
    if not (root / 'original' / 'vc_53450030' / '3').exists():
        raise SystemExit('No game at %s (needs original\\vc_53450030). Use --root.' % root)
    Handler.app = App(root)
    srv = None
    for port in range(a.port, a.port + 20):
        try:
            srv = ThreadingHTTPServer(('127.0.0.1', port), Handler)
            break
        except OSError:
            continue
    if srv is None:
        raise SystemExit('no free port')
    url = 'http://127.0.0.1:%d/' % srv.server_address[1]
    log('NFL 2K5 Dance Editor on', url, '(game folder %s)' % root)
    log('Leave this window open while you use the editor; close it to stop.')
    if not a.no_browser:
        threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
