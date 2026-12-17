# Robot Arm & Conveyor v2 — Arm Studio (ESP32, Arduino IDE)

Lengan robot 4 servo + conveyor motor DC + sensor IR, dikendalikan ESP32 dan dipantau lewat web **Arm Studio**
(tampilan 3D, kendali manual, program teach sampai 20 step, mode otomatis dengan sensor IR).

```
Browser  <--HTTP-->  jembatan.py (laptop)  <--kabel USB-->  ESP32 (servo + conveyor + sensor)
```

## 1. Wiring (sudah disesuaikan)

| Fungsi | GPIO ESP32 | Rentang sudut |
|---|---|---|
| Servo **Base** | 13 | 0–180° |
| Servo **Lengan Atas** | 27 | 0–180° |
| Servo **Siku** | 14 | 0–180° |
| Servo **Gripper** | 26 | 0–180° (buka 120, tutup 170) |
| L298N IN1 / IN2 | 16 / 17 | ENA tetap di-jumper, kecepatan lewat PWM |
| Sensor IR (OUT) | 25 | aktif LOW, VCC ke 3V3 |

Servo pakai catu 5 V terpisah (≥ 2 A) dan **GND disatukan** dengan ESP32.
Semua sendi bisa 0–180°. Kalau mau membatasi supaya servo tidak menabrak rangka, isi `JMIN` / `JMAX`. Pose Home/default (Base 90, Lengan Atas 160, Siku 45, Gripper 90) dan nilai buka/tutup gripper ada di bagian atas sketch (`DEFAULT_POSE`, `GRIP_BUKA`, `GRIP_TUTUP`).
Kalau conveyor berjalan berlawanan arah, ubah `CONV_INVERT` di sketch.

## 2. Upload

1. Arduino IDE → Boards Manager: **esp32 by Espressif Systems** (2.x atau 3.x). Tidak perlu library tambahan.
2. Buka `Robot_Arm_PLC_dan_Web_v2.ino`, Board **ESP32 Dev Module**, pilih port COM, lalu Upload.
3. **Tutup Serial Monitor** setelah upload (port USB hanya bisa dipakai satu program).

## 3. Menjalankan web

1. Klik dua kali `jalankan.bat` (butuh Python + `pip install pyserial`).
2. Buka **http://localhost:8080**.

Tidak ada ESP32 / hanya mau presentasi? Klik dua kali `simulasi.bat`: web berjalan dengan robot virtual.
Kalau koneksi bermasalah, jalankan `tes_usb.bat` untuk diagnosa.

## 4. Isi Arm Studio

| Menu | Fungsi |
|---|---|
| **Kendali** | Geser slider atau tombol ±1/±5 per sendi, kecepatan servo, Home, conveyor jalan/berhenti + kecepatan |
| **Program** | Daftar step (timeline). **Rekam** = isi step dengan pose sekarang, **Coba** = gerakkan robot ke step itu, tambah/hapus step |
| **Otomatis** | Mulai/Stop, sakelar sensor IR, alur fase yang sedang berjalan, jumlah kotak, pengaturan sensor |
| **Log** | Status ringkas dan riwayat kejadian |

Tombol **E-STOP** merah selalu ada (kiri bawah di laptop, kanan bawah di HP). Tombol ⚙ di tampilan 3D membuka
penyesuaian arah sendi 3D supaya sama dengan robot asli (tersimpan di browser).

## 5. Program bawaan

Saat pertama dinyalakan, ESP32 sudah berisi program pick & place 9 step dengan mode sensor aktif:

| Step | Base | Lengan Atas | Siku | Gripper | Gerakan |
|---|---|---|---|---|---|
| 1 | 90 | 180 | 0 | 120 | **siaga** / parkir |
| 2 | 90 | 180 | 20 | 120 | di atas kotak |
| 3 | 90 | 150 | 55 | 120 | turun ke kotak |
| 4 | 90 | 150 | 55 | 170 | capit |
| 5 | 90 | 180 | 0 | 170 | angkat |
| 6 | 150 | 180 | 0 | 170 | belok ke ujung awal conveyor |
| 7 | 150 | 150 | 15 | 170 | turun |
| 8 | 150 | 150 | 15 | 120 | lepas |
| 9 | 150 | 180 | 20 | 120 | naik, lalu kembali ke step 1 otomatis |

Sesuaikan lewat menu Program. Semua perubahan tersimpan otomatis di flash ESP32 (2 detik setelah perubahan terakhir).

## 6. Mode otomatis dengan sensor IR

Alur: lengan di posisi siaga → conveyor jalan → sensor melihat kotak → conveyor berhenti → step 2..N dijalankan →
sensor dicek (kotak harus sudah terangkat) → kembali ke siaga → conveyor jalan lagi. Kalau kotak masih terdeteksi,
lengan kembali ke siaga lalu mengulang (sebanyak "Coba ulang"); kalau tetap gagal, program berhenti dengan peringatan.

## Isi folder

```
Robot_Arm_PLC_dan_Web_v2/
  Robot_Arm_PLC_dan_Web_v2.ino   sketch ESP32
  jembatan.py + jalankan.bat     penghubung web <-> ESP32 lewat kabel USB
  tes_usb.bat                    diagnosa koneksi USB
  simulasi.py + simulasi.bat     web dengan robot virtual (tanpa ESP32)
  web_src/                       web Arm Studio (index.html + three.js)
  web_data.h, buat_web_h.py      untuk mode WiFi (opsional, USE_WIFI 1 + Partition Scheme Huge APP)
```
