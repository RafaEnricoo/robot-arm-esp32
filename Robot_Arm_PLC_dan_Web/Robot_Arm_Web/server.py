"""
Server web Robot Arm  <->  OpenPLC ESP32 (Modbus RTU lewat USB)

  Browser  --HTTP-->  server.py  --Modbus RTU-->  ESP32 (project Robot_Arm_PLC)

  Peta register (lihat README.md untuk detail):
    Coil 0..5    : btn_home, btn_play, btn_stop, btn_estop, btn_reset, loop_mode
    HR 0..7      : status   pos_base, pos_shoulder, pos_elbow, pos_gripper, mode_code, step_now, cycles, conv_now
    HR 8..31     : pose step 1..6 (4 sudut per step)
    HR 43..46    : pose step 7
    HR 32..42    : cmd_base..cmd_gripper, cmd_speed, cmd_conv, step_count, step_wait, auto_speed, auto_conv, heartbeat

  Konfigurasi program (pose step, jumlah step, jeda, kecepatan, conveyor AUTO, loop) disimpan
  ke program.json dan dipulihkan otomatis setiap ESP baru menyala / restart.

  Jalankan : python3 server.py              (opsi: --port /dev/ttyACM0 --web 8080)
  Buka     : http://localhost:8080
  Tanpa library tambahan, cukup Python 3 bawaan (Linux).
"""

import argparse
import json
import os
import select
import struct
import termios
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

HERE = Path(__file__).resolve().parent
HR_HEARTBEAT = 42
N_REGS = 47          # HR 0..46
WRITABLE = set(range(0, 42)) | set(range(43, 47))   # semua kecuali heartbeat (HR 42)
N_COILS = 6

# Konfigurasi yang disimpan ke file dan dipulihkan otomatis kalau ESP restart
SAVE_FILE = HERE / 'program.json'
PERSIST_REGS = set(range(8, 32)) | set(range(43, 47)) | {36, 38, 39, 40, 41}   # pose step 1-7, kecepatan manual, jumlah step, jeda, kecepatan & conveyor AUTO
PERSIST_COIL = 5                                          # loop_mode
MAGIC_REG, MAGIC = 47, 0x5A17                             # %MW15 (tidak dipakai program): penanda ESP belum restart


def crc16(data: bytes) -> bytes:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return struct.pack('<H', crc)


def s16(v):
    return v - 0x10000 if v >= 0x8000 else v


class ModbusRTU:
    def __init__(self, port, baud, slave):
        self.port, self.baud, self.slave = port, baud, slave
        self.fd = None
        self.lock = threading.Lock()

    def _open(self):
        fd = os.open(self.port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
        a = termios.tcgetattr(fd)
        a[0] = a[1] = a[3] = 0
        a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL   # tanpa HUPCL: ESP tidak di-reset saat port ditutup
        a[4] = a[5] = getattr(termios, f'B{self.baud}')
        termios.tcsetattr(fd, termios.TCSANOW, a)
        termios.tcflush(fd, termios.TCIOFLUSH)
        self.fd = fd

    def _close(self):
        if self.fd is not None:
            try:
                os.close(self.fd)
            except OSError:
                pass
        self.fd = None

    def _transact(self, pdu, resp_len):
        if self.fd is None:
            self._open()
        frame = bytes([self.slave]) + pdu
        frame += crc16(frame)
        termios.tcflush(self.fd, termios.TCIFLUSH)
        os.write(self.fd, frame)
        buf, end = b'', time.time() + 0.6
        while len(buf) < resp_len and time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.05)
            if r:
                try:
                    buf += os.read(self.fd, 512)
                except BlockingIOError:
                    pass
            if len(buf) >= 5 and buf[1] & 0x80:
                break
        if len(buf) < 5:
            raise TimeoutError('ESP tidak menjawab (cek Modbus RTU aktif & debugger editor ditutup)')
        if buf[1] & 0x80:
            raise IOError(f'Modbus exception kode {buf[2]}')
        buf = buf[:resp_len]
        if len(buf) < resp_len or crc16(buf[:-2]) != buf[-2:]:
            raise IOError('Balasan Modbus rusak (CRC)')
        return buf

    def call(self, pdu, resp_len):
        with self.lock:
            try:
                return self._transact(pdu, resp_len)
            except FileNotFoundError:
                self._close()
                raise IOError(f'ESP tidak tercolok ({self.port} tidak ada)')
            except OSError:
                self._close()
                raise

    def read_regs(self, addr, n):
        buf = self.call(struct.pack('>BHH', 3, addr, n), 5 + 2 * n)
        return list(struct.unpack(f'>{n}H', buf[3:3 + 2 * n]))

    def read_coils(self, addr, n):
        nb = (n + 7) // 8
        buf = self.call(struct.pack('>BHH', 1, addr, n), 5 + nb)
        bits = int.from_bytes(buf[3:3 + nb], 'little')
        return [bool(bits >> i & 1) for i in range(n)]

    def write_reg(self, addr, val):
        self.call(struct.pack('>BHH', 6, addr, val & 0xFFFF), 8)

    def write_regs(self, addr, vals):
        vals = [v & 0xFFFF for v in vals]
        pdu = struct.pack('>BHHB', 16, addr, len(vals), 2 * len(vals)) + struct.pack(f'>{len(vals)}H', *vals)
        self.call(pdu, 8)

    def write_coil(self, addr, on):
        self.call(struct.pack('>BHH', 5, addr, 0xFF00 if on else 0), 8)


class Bridge:
    """Membaca status ESP, mengirim heartbeat, dan menyimpan/memulihkan konfigurasi program."""

    def __init__(self, mb):
        self.mb = mb
        self.last_client = 0.0
        self.hb = 0
        self.save_lock = threading.Lock()
        self.saved = None
        try:
            self.saved = json.loads(SAVE_FILE.read_text())
        except (OSError, ValueError):
            pass
        threading.Thread(target=self._background, daemon=True).start()

    # ---------- simpan ke file ----------
    def _store(self):
        tmp = SAVE_FILE.with_suffix('.tmp')
        tmp.write_text(json.dumps(self.saved, indent=1))
        os.replace(tmp, SAVE_FILE)

    def _remember(self, addr, vals):
        keep = {str(addr + i): v for i, v in enumerate(vals) if addr + i in PERSIST_REGS}
        if not keep:
            return
        with self.save_lock:
            if self.saved is None:
                self.saved = {'regs': {}, 'loop': True}
            self.saved['regs'].update(keep)
            self._store()

    def write_regs(self, addr, vals):
        if len(vals) == 1:
            self.mb.write_reg(addr, vals[0])
        else:
            self.mb.write_regs(addr, vals)
        self._remember(addr, vals)

    def write_coil(self, coil, on):
        self.mb.write_coil(coil, on)
        if coil == PERSIST_COIL:
            with self.save_lock:
                if self.saved is None:
                    self.saved = {'regs': {}, 'loop': True}
                self.saved['loop'] = on
                self._store()

    # ---------- pulihkan ke ESP ----------
    def _snapshot(self):
        r = self.mb.read_regs(0, N_REGS)
        loop = self.mb.read_coils(0, N_COILS)[PERSIST_COIL]
        with self.save_lock:
            self.saved = {'regs': {str(a): s16(r[a]) for a in sorted(PERSIST_REGS)}, 'loop': loop}
            self._store()

    def _restore(self):
        regs = {int(k): int(v) for k, v in self.saved.get('regs', {}).items() if int(k) in PERSIST_REGS}
        run = []
        for a in sorted(regs):                        # tulis per blok register yang berurutan (FC16)
            if run and a != run[-1][0] + 1:
                self.mb.write_regs(run[0][0], [v for _, v in run]); run = []
            run.append((a, regs[a]))
        if run:
            self.mb.write_regs(run[0][0], [v for _, v in run])
        self.mb.write_coil(PERSIST_COIL, bool(self.saved.get('loop', True)))

    def _check_restart(self):
        if self.mb.read_regs(MAGIC_REG, 1)[0] == MAGIC:
            return
        if self.saved:
            self._restore()
            print(f'[{time.strftime("%H:%M:%S")}] ESP baru menyala/restart -> konfigurasi program dipulihkan dari {SAVE_FILE.name}', flush=True)
        else:
            self._snapshot()
            print(f'[{time.strftime("%H:%M:%S")}] Konfigurasi awal disimpan ke {SAVE_FILE.name}', flush=True)
        self.mb.write_reg(MAGIC_REG, MAGIC)

    def _background(self):
        n = 0
        while True:
            time.sleep(1)
            n += 1
            if time.time() - self.last_client < 3:
                self.hb = (self.hb + 1) % 30000
                try:
                    self.mb.write_reg(HR_HEARTBEAT, self.hb)
                except Exception:
                    pass
            if n % 2 == 0:
                try:
                    self._check_restart()
                except Exception:
                    pass                               # ESP belum tersambung, coba lagi nanti

    def state(self):
        self.last_client = time.time()
        r = [s16(v) for v in self.mb.read_regs(0, N_REGS)]
        c = self.mb.read_coils(0, N_COILS)
        return {
            'pos': r[0:4], 'mode': r[4], 'step': r[5], 'cycles': r[6], 'conv': r[7],
            'poses': [r[8 + 4 * k: 12 + 4 * k] for k in range(6)] + [r[43:47]],
            'cmd': r[32:36], 'speed': r[36], 'cmdConv': r[37], 'stepCount': r[38],
            'stepWait': r[39], 'autoSpeed': r[40], 'autoConv': r[41],
            'loop': c[5],
        }


def make_handler(bridge):
    class Handler(BaseHTTPRequestHandler):
        def _send(self, code, body, ctype):
            self.send_response(code)
            self.send_header('Content-Type', ctype)
            self.send_header('Content-Length', str(len(body)))
            self.send_header('Cache-Control', 'no-cache')
            self.end_headers()
            self.wfile.write(body)

        def _json(self, obj):
            self._send(200, json.dumps(obj).encode(), 'application/json')

        def do_GET(self):
            if self.path == '/':
                self._send(200, (HERE / 'index.html').read_bytes(), 'text/html; charset=utf-8')
            elif self.path.startswith('/vendor/'):     # library 3D (three.js), hanya file yang ada di folder vendor
                name = self.path[len('/vendor/'):]
                if name in os.listdir(HERE / 'vendor'):
                    self._send(200, (HERE / 'vendor' / name).read_bytes(), 'application/javascript')
                else:
                    self.send_error(404)
            elif self.path == '/api/state':
                try:
                    self._json({'ok': True, **bridge.state()})
                except Exception as e:
                    self._json({'ok': False, 'error': str(e)})
            else:
                self.send_error(404)

        def do_POST(self):
            try:
                n = int(self.headers.get('Content-Length', 0))
                req = json.loads(self.rfile.read(n) or b'{}')
                if self.path == '/api/regs':          # {"addr": 32, "values": [90, 45]}
                    addr, vals = int(req['addr']), [int(v) for v in req['values']]
                    if not vals or any(addr + i not in WRITABLE for i in range(len(vals))):   # heartbeat tidak boleh ditulis dari web
                        raise ValueError('alamat register di luar batas')
                    bridge.write_regs(addr, vals)
                elif self.path == '/api/coil':        # {"coil": 0, "value": true}
                    coil = int(req['coil'])
                    if not 0 <= coil < N_COILS:
                        raise ValueError('nomor coil di luar batas')
                    bridge.write_coil(coil, bool(req['value']))
                else:
                    return self.send_error(404)
                self._json({'ok': True})
            except Exception as e:
                self._json({'ok': False, 'error': str(e)})

        def log_message(self, *a):
            pass
    return Handler


def main():
    ap = argparse.ArgumentParser(description='Server web Robot Arm (Modbus RTU)')
    ap.add_argument('--port', default='/dev/ttyACM0', help='port serial ESP (default /dev/ttyACM0)')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--slave', type=int, default=1)
    ap.add_argument('--web', type=int, default=8080, help='port web (default 8080)')
    args = ap.parse_args()

    bridge = Bridge(ModbusRTU(args.port, args.baud, args.slave))
    srv = ThreadingHTTPServer(('0.0.0.0', args.web), make_handler(bridge))
    print('=' * 56)
    print(f' Web    : http://localhost:{args.web}')
    print(f' Modbus : {args.port} @ {args.baud}, slave {args.slave}')
    print(' Tutup debugger OpenPLC Editor dulu (port serial cuma bisa satu program).')
    print('=' * 56)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
