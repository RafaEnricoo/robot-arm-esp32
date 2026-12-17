#!/usr/bin/env python3
"""Mode SIMULASI: web HMI jalan normal TANPA ESP32 (untuk rekam video / presentasi).

  python simulasi.py          lalu buka  http://localhost:8080

Program ini berpura-pura menjadi ESP32: servo virtual bergerak halus, conveyor dan
sensor IR disimulasikan (kotak datang sendiri tiap beberapa detik di mode sensor).
Pose step tersimpan di simulasi_data.json, jadi tidak hilang saat ditutup.
Tidak butuh pyserial.
"""
import argparse, json, os, pathlib, threading, time, webbrowser
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = pathlib.Path(__file__).resolve().parent
WEB = HERE / 'web_src'
DATA = HERE / 'simulasi_data_v2.json'

MAX_STEPS = 20
N_REGS = 116
DEFAULT_POSE = [90, 160, 45, 90]                   # Base, Lengan Atas, Siku, Gripper
JMIN = [0, 0, 0, 0]                              # samakan dengan JMIN/JMAX di sketch
JMAX = [180, 180, 180, 180]
PROG = [[90, 180, 0, 120], [90, 180, 20, 120], [90, 150, 55, 120], [90, 150, 55, 170], [90, 180, 0, 170], [150, 180, 0, 170], [150, 150, 15, 170], [150, 150, 15, 120], [150, 180, 20, 120]]
PH_IDLE, PH_REST, PH_WAIT, PH_APPROACH, PH_SETTLE, PH_PICK, PH_CHECK, PH_RETURN = range(8)
BOX_EVERY_S = 2.5          # jeda simulasi kotak datang setelah conveyor jalan


def pose_reg(st):
    return 8 + 4 * st if st < 6 else (43 if st == 6 else 64 + 4 * (st - 7))


def clampi(v, lo, hi):
    return lo if v < lo else hi if v > hi else v


def jclamp(k, v):
    return clampi(v, JMIN[k], JMAX[k])


def persistent(a):
    return (8 <= a <= 36) or (38 <= a <= 41) or (43 <= a <= 51) or (64 <= a < N_REGS)


class Sim:
    def __init__(self):
        self.lock = threading.Lock()
        self.R = [0] * N_REGS
        self.loop = True
        self.cur = [float(x) for x in DEFAULT_POSE]
        self.estop = False
        self.auto = False
        self.pulse = set()
        self.phase = PH_IDLE
        self.t0 = time.time()
        self.retries = 0
        self.ir = False
        self.seq = dict(prev=False, step=0, cycles=0, waiting=False, finished=False, fresh=False, t0=0.0)
        self.reached = False
        self.conv = 0
        self.dirty_at = None
        self._defaults()
        self._load()

    # ---------- penyimpanan ----------
    def _defaults(self):
        R = self.R
        for k in range(4):
            R[k] = DEFAULT_POSE[k]
            R[32 + k] = DEFAULT_POSE[k]
            for s in range(MAX_STEPS):
                R[pose_reg(s) + k] = DEFAULT_POSE[k]
        for st, pose in enumerate(PROG):
            for k in range(4):
                R[pose_reg(st) + k] = pose[k]
        R[36], R[38], R[39], R[40], R[41] = 45, len(PROG), 300, 35, 0
        R[47], R[48], R[49], R[50], R[51] = 50, 1, 0, 60, 2

    def _load(self):
        try:
            d = json.loads(DATA.read_text())
            for a, v in enumerate(d.get('regs', [])):
                if a < N_REGS and persistent(a):
                    self.R[a] = int(v)
            self.loop = bool(d.get('loop', True))
            print('Pengaturan simulasi dimuat dari', DATA.name)
        except Exception:
            pass

    def _save(self):
        try:
            DATA.write_text(json.dumps({'regs': self.R, 'loop': self.loop}))
        except Exception as e:
            print('Gagal menyimpan:', e)

    def touch(self):
        self.dirty_at = time.time()

    # ---------- API ----------
    def state(self):
        with self.lock:
            R = self.R
            poses = [[R[pose_reg(s) + k] for k in range(4)] for s in range(MAX_STEPS)]
            return json.dumps({
                'ok': True, 'pos': R[0:4], 'mode': R[4], 'step': R[5], 'cycles': R[6], 'conv': R[7],
                'poses': poses, 'cmd': R[32:36], 'speed': R[36], 'cmdConv': R[37], 'stepCount': R[38],
                'stepWait': R[39], 'autoSpeed': R[40], 'autoConv': R[41], 'loop': self.loop,
                'convSpeed': R[47], 'sensor': R[48], 'irDelay': R[49], 'arrive': R[50], 'retryMax': R[51],
                'phase': R[52], 'fault': R[53], 'boxes': R[54], 'ir': R[55], 'retryNow': R[56],
                'maxSteps': MAX_STEPS, 'lim': [[JMIN[k], JMAX[k]] for k in range(4)], 'pins': [13, 14, 27, 26]})

    def regs(self, body):
        try:
            addr = int(body['addr']); vals = [int(float(v)) for v in body['values']][:24]
        except Exception:
            return {'ok': False, 'error': 'addr/values?'}
        with self.lock:
            for i in range(len(vals)):
                a = addr + i
                if not ((8 <= a <= 41) or (43 <= a <= 51) or (64 <= a < N_REGS)):
                    return {'ok': False, 'error': 'alamat register di luar batas'}
            for i, v in enumerate(vals):
                a = addr + i
                if 8 <= a <= 35: v = jclamp((a - 8) % 4, v)
                elif 43 <= a <= 46: v = jclamp(a - 43, v)
                elif a >= 64: v = jclamp((a - 64) % 4, v)
                elif a in (36, 40): v = clampi(v, 5, 360)
                elif a in (37, 41): v = clampi(v, -100, 100)
                elif a == 38: v = clampi(v, 0, MAX_STEPS)
                elif a == 39: v = clampi(v, 0, 30000)
                elif a == 47: v = clampi(v, 10, 100)
                elif a == 48: v = 1 if v else 0
                elif a == 49: v = clampi(v, 0, 5000)
                elif a == 50: v = clampi(v, 0, 600)
                elif a == 51: v = clampi(v, 0, 5)
                self.R[a] = v
            self.touch()
        return {'ok': True}

    def coil(self, body):
        try:
            c = int(body['coil']); v = bool(body.get('value', False))
        except Exception:
            return {'ok': False, 'error': 'coil?'}
        if not 0 <= c <= 5:
            return {'ok': False, 'error': 'nomor coil di luar batas'}
        with self.lock:
            if c == 5:
                self.loop = v; self.touch()
            elif v:
                self.pulse.add(c)
        return {'ok': True}

    # ---------- logika (salinan sederhana dari sketch ESP32) ----------
    def set_phase(self, p, now):
        self.phase = p; self.t0 = now
        if p in (PH_REST, PH_RETURN):
            self.reached = False

    def sequencer(self, run, count, wait_ms, repeat, start, now):
        q = self.seq
        n = min(count, MAX_STEPS)
        if run and not q['prev']:
            q.update(step=start, cycles=0, waiting=False, finished=(n <= start), fresh=True)
        q['prev'] = run
        if not run:
            q['waiting'] = False; q['finished'] = False; return
        if q['finished']: return
        if q['fresh']:
            q['fresh'] = False; return
        if not q['waiting']:
            if self.reached:
                q['waiting'] = True; q['t0'] = now
            return
        if (now - q['t0']) * 1000 < max(0, wait_ms): return
        nxt = q['step'] + 1
        if nxt >= n:
            q['cycles'] += 1
            if not repeat:
                q['finished'] = True; q['waiting'] = False; return
            nxt = start
        q['step'] = nxt; q['waiting'] = False; q['fresh'] = True

    def scan(self, dt):
        now = time.time()
        with self.lock:
            R, P = self.R, self.pulse
            sensor = bool(R[48])
            if 3 in P: self.estop = True
            if 4 in P:
                self.estop = False; R[53] = 0
            if 1 in P and not self.estop and not self.auto:
                R[53] = 0
                if sensor and R[38] < 2:
                    R[53] = 3
                elif R[38] >= 1:
                    self.auto = True; self.retries = 0; self.retry_pending = False
                    if sensor:
                        self.ir = False; self.set_phase(PH_REST, now)
            if 2 in P or self.estop: self.auto = False
            if self.auto and not sensor and self.seq['finished']: self.auto = False

            if self.auto and sensor:
                ph, el = self.phase, now - self.t0
                if ph == PH_REST and self.reached: self.set_phase(PH_WAIT, now)
                elif ph == PH_WAIT:
                    if el > BOX_EVERY_S: self.ir = True          # kotak (simulasi) sampai di sensor
                    if self.ir: self.set_phase(PH_APPROACH, now)
                elif ph == PH_APPROACH and el * 1000 >= R[49]: self.set_phase(PH_SETTLE, now)
                elif ph == PH_SETTLE and el >= 0.4: self.set_phase(PH_PICK, now)
                elif ph == PH_CHECK and not self.ir:
                    R[54] += 1; self.retries = 0; self.retry_pending = False
                    print(f'# [OK] kotak ke-{R[54]} dipindahkan')
                    self.set_phase(PH_RETURN, now)
                elif ph == PH_RETURN and self.reached:
                    self.set_phase(PH_PICK if self.retry_pending else PH_WAIT, now)

            if not self.auto: self.phase = PH_IDLE
            manual = not self.auto and not self.estop
            if self.prev_auto and not self.auto:
                for k in range(4): R[32 + k] = int(self.cur[k] + 0.5)
                R[37] = 0; self.touch()
            self.prev_auto = self.auto
            if 0 in P and manual:
                for k in range(4): R[32 + k] = DEFAULT_POSE[k]
                self.touch()
            if 2 in P and manual: R[37] = 0
            P.clear()

            seq_run = self.auto and (not sensor or self.phase == PH_PICK)
            self.sequencer(seq_run, R[38], R[39], False if sensor else self.loop, 1 if sensor else 0, now)
            if self.auto and sensor and self.phase == PH_PICK:
                if self.seq['step'] >= 4: self.ir = False        # kotak terangkat dari depan sensor
                if self.seq['finished']: self.set_phase(PH_CHECK, now)

            if sensor:
                ps = self.seq['step'] if self.phase in (PH_PICK, PH_CHECK) else 0
            else:
                ps = self.seq['step']
            st = clampi(ps, 0, MAX_STEPS - 1)
            tgt = [jclamp(k, R[pose_reg(st) + k] if self.auto else R[32 + k]) for k in range(4)]
            spd = R[40] if self.auto else R[36]

            cspd = clampi(R[47], 10, 100)
            if self.auto and sensor:
                cmd = cspd if self.phase in (PH_WAIT, PH_APPROACH) or (self.phase == PH_RETURN and not self.retry_pending) else 0
            else:
                v = R[41] if self.auto else R[37]
                cmd = cspd if v > 0 else (-cspd if v < 0 else 0)
            if self.estop: cmd = 0
            self.conv = cmd

            allr = True
            for k in range(4):
                if not self.estop:
                    d = tgt[k] - self.cur[k]; step = spd * dt
                    self.cur[k] = tgt[k] if abs(d) <= step else self.cur[k] + (step if d > 0 else -step)
                allr &= abs(tgt[k] - self.cur[k]) < 0.5
            self.reached = allr

            for k in range(4): R[k] = int(self.cur[k] + 0.5)
            R[4] = 2 if self.estop else (1 if self.auto else 0)
            R[5] = self.seq['step']; R[6] = self.seq['cycles']; R[7] = self.conv
            R[52] = self.phase; R[55] = 1 if self.ir else 0; R[56] = self.retries

            if self.dirty_at and now - self.dirty_at > 2:
                self.dirty_at = None; self._save()

    prev_auto = False
    retry_pending = False

    def run(self):
        last = time.time()
        while True:
            time.sleep(0.02)
            now = time.time()
            self.scan(min(0.1, now - last)); last = now


def make_handler(sim):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a): pass

        def _send(self, code, body, ctype, cache='no-cache'):
            try:
                self.send_response(code)
                self.send_header('Content-Type', ctype)
                self.send_header('Content-Length', str(len(body)))
                self.send_header('Cache-Control', cache)
                self.end_headers(); self.wfile.write(body)
            except (ConnectionError, OSError):
                pass

        def do_GET(self):
            if self.path in ('/', '/index.html'):
                self._send(200, (WEB / 'index.html').read_bytes(), 'text/html; charset=utf-8')
            elif self.path.startswith('/vendor/'):
                name = self.path[len('/vendor/'):]
                if name in os.listdir(WEB / 'vendor'):
                    self._send(200, (WEB / 'vendor' / name).read_bytes(), 'application/javascript', 'public, max-age=86400')
                else:
                    self.send_error(404)
            elif self.path == '/api/state':
                self._send(200, sim.state().encode(), 'application/json')
            else:
                self.send_error(404)

        def do_POST(self):
            if self.path not in ('/api/regs', '/api/coil'):
                return self.send_error(404)
            try:
                body = json.loads(self.rfile.read(int(self.headers.get('Content-Length', 0))) or b'{}')
                r = sim.regs(body) if self.path == '/api/regs' else sim.coil(body)
            except Exception as e:
                r = {'ok': False, 'error': str(e)}
            self._send(200, json.dumps(r).encode(), 'application/json')
    return H


def main():
    ap = argparse.ArgumentParser(description='Simulasi ESP32 untuk web HMI Robot Arm')
    ap.add_argument('--web', type=int, default=8080, help='port web (default 8080)')
    ap.add_argument('--no-browser', action='store_true', help='jangan buka browser otomatis')
    args = ap.parse_args()
    sim = Sim()
    threading.Thread(target=sim.run, daemon=True).start()
    srv = ThreadingHTTPServer(('0.0.0.0', args.web), make_handler(sim))
    print('=' * 56)
    print(f' MODE SIMULASI (tanpa ESP32)   Web: http://localhost:{args.web}')
    print(' Tutup jendela ini untuk berhenti.')
    print('=' * 56)
    if not args.no_browser:
        threading.Timer(1.0, lambda: webbrowser.open(f'http://localhost:{args.web}')).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
