#!/usr/bin/env python3
"""Membuat web_data.h dari folder web_src (index.html + vendor/*.js), dikompres gzip.
Jalankan lagi setiap kali kamu mengubah web_src/index.html:   python buat_web_h.py
"""
import gzip, io, pathlib, sys

HERE = pathlib.Path(__file__).resolve().parent
SRC = HERE / 'web_src'
FILES = [
    ('WEB_INDEX', SRC / 'index.html'),
    ('WEB_THREE', SRC / 'vendor' / 'three.module.js'),
    ('WEB_ORBIT', SRC / 'vendor' / 'OrbitControls.js'),
    ('WEB_ROOM',  SRC / 'vendor' / 'RoomEnvironment.js'),
]

def gz(data: bytes) -> bytes:
    buf = io.BytesIO()
    with gzip.GzipFile(fileobj=buf, mode='wb', compresslevel=9, mtime=0) as f:
        f.write(data)
    return buf.getvalue()

out = ['// DIBUAT OTOMATIS oleh buat_web_h.py - jangan diedit tangan.',
       '#pragma once', '#include <Arduino.h>', '']
total = 0
for name, path in FILES:
    raw = path.read_bytes().replace(b'\r\n', b'\n')
    z = gz(raw)
    total += len(z)
    out.append(f'// {path.relative_to(SRC)}  {len(raw)} -> {len(z)} byte (gzip)')
    out.append(f'const size_t {name}_GZ_LEN = {len(z)};')
    out.append(f'const uint8_t {name}_GZ[] PROGMEM = {{')
    for i in range(0, len(z), 24):
        out.append('  ' + ','.join(f'0x{b:02x}' for b in z[i:i + 24]) + ',')
    out.append('};')
    out.append('')
(HERE / 'web_data.h').write_text('\n'.join(out), encoding='utf-8')
print(f'web_data.h dibuat. Total data web: {total/1024:.0f} KB (gzip)')
