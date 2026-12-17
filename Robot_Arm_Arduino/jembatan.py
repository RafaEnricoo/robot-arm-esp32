#!/usr/bin/env python3
"""Jembatan kabel USB: browser  <--HTTP-->  jembatan.py (laptop)  <--USB serial-->  ESP32

  python jembatan.py                 (port ESP32 dicari otomatis)
  python jembatan.py --port COM7     (atau tentukan sendiri)

Lalu buka  http://localhost:8080
Perlu pyserial:  pip install pyserial   (kalau sudah pernah menjalankan server_win.py, sudah ada)
Serial Monitor Arduino IDE harus ditutup (port hanya bisa dipakai satu program).
"""
import argparse, json, os, pathlib, sys, threading, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import serial
try:
    import serial.tools.list_ports as list_ports
except Exception:          # pragma: no cover
    list_ports = None

HERE = pathlib.Path(__file__).resolve().parent
WEB = HERE / 'web_src'


def find_port():
    if list_ports is None:
        return None
    cand = []
    for p in list_ports.comports():
        desc = f'{p.description} {p.manufacturer or ""} {p.hwid}'.lower()
        score = 2 if any(k in desc for k in ('ch340', 'ch910', 'cp210', 'silicon labs', 'ftdi', 'usb serial', 'usb-serial', 'uart')) else 0
        cand.append((score, p.device))
    cand.sort(reverse=True)
    return cand[0][1] if cand and cand[0][0] > 0 else None


class Link:
    """Satu baris perintah -> satu baris balasan JSON ke ESP32."""

    def __init__(self, port, baud, show_log=False):
        self.port, self.baud, self.show_log = port, baud, show_log
        self.ser = None
        self.lock = threading.Lock()

    def _open(self):
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = self.port, self.baud, 0.05
        s.dtr = False            # usahakan ESP tidak ter-reset saat port dibuka
        s.rts = False
        s.open()
        self.ser = s
        # Reset ESP32 secara terkendali (DTR tetap mati => boot normal, bukan mode download), lalu tunggu sketch menyala.
        # Driver USB Windows sering me-reset ESP32 sendiri saat port dibuka; ini membuat urutannya pasti.
        try:
            s.dtr = False
            s.rts = True
            time.sleep(0.12)
            s.rts = False
        except Exception:
            pass
        end = time.time() + 2.2
        while time.time() < end:
            chunk = s.readline()
            if chunk and self.show_log:
                text = chunk.decode('utf-8', 'replace').strip()
                if text:
                    print('  ESP32:', text.lstrip('# '), flush=True)
        s.reset_input_buffer()

    def _close(self):
        try:
            if self.ser is not None:
                self.ser.close()
        except Exception:
            pass
        self.ser = None

    def ask(self, line, timeout=1.2):
        with self.lock:
            try:
                if self.ser is None:
                    self._open()
                self.ser.reset_input_buffer()
                self.ser.write((line + '\n').encode())
                sent = time.time()
                end, buf = time.time() + timeout, b''
                while time.time() < end:
                    if time.time() - sent > 0.6:          # belum dijawab: kirim ulang (permintaan bisa hilang saat ESP32 booting)
                        self.ser.write((line + '\n').encode())
                        sent = time.time()
                    chunk = self.ser.readline()
                    if not chunk:
                        continue
                    buf += chunk
                    if not buf.endswith(b'\n'):
                        continue
                    text = buf.decode('utf-8', 'replace').strip()
                    buf = b''
                    if text.startswith('{'):
                        return text
                    if self.show_log and text:
                        print('  ESP32:', text.lstrip('# '), flush=True)
                raise TimeoutError('ESP32 tidak menjawab. Jalankan tes_usb.bat untuk diagnosa (sketch sudah ter-upload? port benar? board bukan ESP32 USB-native?)')
            except serial.SerialException as e:
                self._close()
                raise IOError(f'ESP32 tidak tercolok / port dipakai program lain ({self.port}): {e}')


def diagnose(port, bauds):
    """python jembatan.py --tes [--port COM7] : lihat apa yang dikirim ESP32 lewat kabel."""
    if list_ports is not None:
        print('Port yang terdeteksi:')
        for p in list_ports.comports():
            print(f'  {p.device:8} {p.description}')
    if not port:
        print('\nTulis port-nya: python jembatan.py --tes --port COM7')
        return
    for baud in bauds:
        print(f'\n=== {port} @ {baud} ===')
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = port, baud, 0.1
            s.dtr = False
            s.rts = False
            s.open()
        except Exception as e:
            print('GAGAL membuka port:', e)
            print('-> Port salah, kabel kurang bagus (kabel charge-only), atau dipakai program lain (tutup Serial Monitor / Arduino IDE / OpenPLC Editor).')
            return
        s.rts = True                                   # tekan EN (reset ESP32) lalu lepas
        time.sleep(0.15)
        s.rts = False
        raw, end = b'', time.time() + 3.0
        while time.time() < end:
            raw += s.read(512)
        text = raw.decode('utf-8', 'replace')
        print('Yang diterima setelah reset (3 detik):')
        print(('  ' + text.strip().replace('\n', '\n  ')[:900]) if text.strip() else '  (tidak ada apa-apa)')
        if text.count('\ufffd') > 20 and '# ' in text:
            print('\nCATATAN: teks aplikasi diterima rusak -> baud tidak cocok/tidak stabil. Samakan USB_BAUD di sketch dengan --baud (disarankan 115200) lalu upload ulang.')
        s.reset_input_buffer()
        s.write(b'GET /api/state\n')
        reply, end = b'', time.time() + 1.5
        while time.time() < end:
            reply += s.read(512)
        s.close()
        rtxt = reply.decode('utf-8', 'replace')
        if '{"ok":true' in rtxt:
            print(f'\nBERHASIL: ESP32 menjawab di baud {baud}. Jalankan:  python jembatan.py --port {port} --baud {baud}')
            return
        print('Balasan perintah state:', rtxt.strip()[:200] or '(kosong)')
        if 'waiting for download' in text.lower() or 'download' in text.lower() and 'boot:0x' in text:
            print('\nDIAGNOSA: ESP32 masuk MODE DOWNLOAD (GPIO0 tertahan LOW). Cabut-colok kabel USB lalu coba lagi; kalau tetap, lepas kabel dari pin GPIO0/BOOT.')
            return
        if 'invalid header' in text or 'flash read err' in text or 'No bootable' in text or ('rst:' in text and '# ' not in text and 'ets ' in text):
            print('\nDIAGNOSA: ESP32 menyala tapi flash-nya TIDAK berisi sketch yang valid -> sketch belum ter-upload.')
            return
    print('\nDIAGNOSA: ESP32 tidak mengirim apa pun yang dikenali.')
    print(' - Belum ter-upload / upload gagal: upload ulang dari Arduino IDE (cek ada tulisan "Hard resetting via RTS pin..." di akhir).')
    print(' - Baud tidak cocok: USB_BAUD di sketch = 115200, samakan dengan --baud.')
    print(' - Port salah / kabel hanya untuk charge / ada program lain yang memakai port.')


def make_handler(link):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, ctype, cache='no-cache'):
            try:
                self.send_response(code)
                self.send_header('Content-Type', ctype)
                self.send_header('Content-Length', str(len(body)))
                self.send_header('Cache-Control', cache)
                self.end_headers()
                self.wfile.write(body)
            except (ConnectionError, OSError):
                pass                                      # browser menutup koneksi (mis. halaman di-refresh)

        def _json_text(self, text):
            self._send(200, text.encode(), 'application/json')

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
                try:
                    self._json_text(link.ask('GET /api/state'))
                except Exception as e:
                    self._json_text(json.dumps({'ok': False, 'error': str(e)}))
            else:
                self.send_error(404)

        def do_POST(self):
            if self.path not in ('/api/regs', '/api/coil'):
                return self.send_error(404)
            try:
                n = int(self.headers.get('Content-Length', 0))
                body = self.rfile.read(n).decode().replace('\n', ' ').replace('\r', ' ')
                self._json_text(link.ask(f'POST {self.path} {body}'))
            except Exception as e:
                self._json_text(json.dumps({'ok': False, 'error': str(e)}))
    return H


def main():
    ap = argparse.ArgumentParser(description='Jembatan kabel USB untuk Robot Arm ESP32')
    ap.add_argument('--port', default=None, help='port serial ESP32, mis. COM7 (default: cari otomatis)')
    ap.add_argument('--baud', type=int, default=115200, help='harus sama dengan USB_BAUD di sketch (default 115200)')
    ap.add_argument('--web', type=int, default=8080, help='port web (default 8080)')
    ap.add_argument('--log', action='store_true', help='tampilkan pesan debug dari ESP32')
    ap.add_argument('--tes', action='store_true', help='diagnosa koneksi ke ESP32 lalu keluar')
    args = ap.parse_args()
    if args.tes:
        diagnose(args.port or find_port(), [args.baud, 115200] if args.baud != 115200 else [115200])
        return
    port = args.port or find_port()
    if not port:
        names = [p.device for p in list_ports.comports()] if list_ports else []
        print('Port ESP32 tidak ketemu. Colokkan kabel USB atau tulis sendiri: python jembatan.py --port COM7')
        print('Port yang terdeteksi:', ', '.join(names) or '(tidak ada)')
        sys.exit(1)
    link = Link(port, args.baud, args.log)
    srv = ThreadingHTTPServer(('0.0.0.0', args.web), make_handler(link))
    print('=' * 56)
    print(f' Web  : http://localhost:{args.web}')
    print(f' ESP32: {port} @ {args.baud}')
    print(' Tutup Serial Monitor Arduino IDE (port cuma bisa satu program).')
    print('=' * 56)
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    main()
