"""Tes cepat: apakah ESP32 menjawab Modbus RTU?  Pakai: python tes_port.py COM7"""
import struct, sys, time
import serial
from serial.tools import list_ports

def crc16(d):
    c = 0xFFFF
    for b in d:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return struct.pack('<H', c)

print('Port yang terdeteksi:')
for p in list_ports.comports():
    print(f'  {p.device}  -  {p.description}')

port = sys.argv[1] if len(sys.argv) > 1 else 'COM7'
req = bytes([1, 3, 0, 0, 0, 2]); req += crc16(req)
valid = False       # slave 1, baca HR 0..1

for baud in (115200, 9600):
    for dtr, rts in ((False, False), (True, True)):
        print(f'\n== {port} baud {baud} dtr={dtr} rts={rts}')
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = port, baud, 0.3
            s.dtr, s.rts = dtr, rts
            s.open()
        except Exception as e:
            print('  GAGAL buka port:', e)
            continue
        time.sleep(2.5)                                   # tunggu ESP selesai boot
        boot = s.read(300)
        if boot:
            print('  data masuk saat boot:', boot[:80])
        for i in range(3):
            s.reset_input_buffer()
            s.write(req)
            time.sleep(0.4)
            r = s.read(64)
            valid = len(r) >= 9 and r[0] == 1 and r[1] == 3 and crc16(r[:7]) == r[7:9]
            if valid:
                print(f'  percobaan {i+1}: balasan Modbus VALID:', r[:9].hex(' '))
                break
            print(f'  percobaan {i+1}: ', ('bukan Modbus: ' + repr(r[:60])) if r else '(tidak ada balasan)')
            r = b''
        s.close()
        if valid:
            print('\n>>> ESP MENJAWAB dengan pengaturan di atas. Modbus OK.')
            sys.exit(0)
print('\n>>> Tidak ada balasan Modbus yang valid. Kalau ada teks "esp_image: invalid segment", firmware belum ter-upload.')
