# ARM-PLC — Robot Arm dengan OpenPLC (ESP32-C3) + Web 3D

```
Browser (web 3D)  --HTTP-->  server.py (laptop)  --Modbus RTU / USB-->  ESP32-C3 (OpenPLC)
```

- Project OpenPLC : `../Robot_Arm_PLC/` (ladder 32 rung + 5 blok C/C++)
- Web             : folder ini (`server.py` + `index.html`, tanpa library tambahan)

## 1. Upload program PLC

1. OpenPLC Editor → **Open Project** → `Robot_Arm_PLC`.
2. Board **ESP32 Generic**, port `/dev/ttyUSB0`, **Modbus RTU aktif** (Serial, 115200, slave 1) — sudah diset.
3. **Pin Mapping biarkan kosong.** Pin diatur lewat variabel `pin_*` di tabel variabel.
4. Compile → Upload.

### Pin (ubah Initial Value di tabel variabel)

| Variabel | Default | Fungsi |
|---|---|---|
| `pin_base` | 13 | Servo base |
| `pin_shoulder` | 27 | Servo shoulder (lengan atas) |
| `pin_elbow` | 12 | Servo elbow (siku) |
| `pin_gripper` | 14 | Servo gripper |
| `pin_en` | -1 | L298N ENA. **-1 = ENA di-jumper** (motor kecepatan penuh). Isi nomor GPIO kalau jumper dilepas dan ENA disambung (PWM) |
| `pin_in1` | 16 | L298N IN1 |
| `pin_in2` | 17 | L298N IN2 |
| `conv_invert` | FALSE | TRUE kalau arah conveyor terbalik |

Pin aman ESP32 biasa (DevKit): 4, 13, 14, 16–19, 21–23, 25–27, 32, 33.
Hindari 1 & 3 (TX/RX USB → Modbus rusak), 6–11 (flash → crash), 34–39 (hanya input), 0/2/5/12/15 (strapping).

Kalau pakai ESP32-C3 Super Mini: pin aman 0, 1, 3, 4, 5, 6, 7, 10; hindari 12–17, 18–19, 2/8/9, 20–21.

## 2. Jalankan web

```bash
cd Robot_Arm_Web
python3 server.py --port /dev/ttyUSB0      # ESP32 biasa (CH340). ESP32-C3: --port /dev/ttyACM0
```
Buka **http://localhost:8080**. Debugger OpenPLC Editor harus ditutup (port serial hanya untuk satu program).

## 3. Fitur

- **Manual** : 4 slider sendi, kecepatan servo, conveyor **Start / Stop** (satu arah, kecepatan penuh karena ENA di-jumper), Home.
- **Program** : 7 slot step — *Ambil* (simpan pose slider ke step), *Coba* (gerak ke pose step),
  jumlah step, jeda, kecepatan & conveyor AUTO (Jalan/Mati), loop. **Play / Stop**.
- **Tersimpan otomatis** : pose step, jumlah step, jeda, kecepatan manual & AUTO, conveyor AUTO, loop
  disimpan server ke `program.json` dan **dipulihkan sendiri setiap ESP restart** (termasuk reset
  otomatis saat port serial dibuka). Penanda restart memakai HR 47 (`%MW15`, tidak dipakai program).
- **⚙ Atur (3D)** : balik arah & kalibrasi tiap sendi, skala gerak, putar model, panjang lengan,
  posisi/arah conveyor, jejak gripper. Tersimpan di browser.
- **E-STOP** selalu terlihat; **RESET** muncul saat E-STOP.
- **3D** : posisi aktual (oranye) + target (biru transparan), drag = putar, scroll = zoom.
  Pemetaan sudut → 3D bisa diubah di objek `VIEW3D` dalam `index.html`.

## 4. Peta Modbus

| Alamat | Variabel | Arah |
|---|---|---|
| Coil 0 | `btn_home` | web → PLC (pulse, PLC menghapus) |
| Coil 1 | `btn_play` | pulse |
| Coil 2 | `btn_stop` | pulse |
| Coil 3 | `btn_estop` | pulse |
| Coil 4 | `btn_reset` | pulse |
| Coil 5 | `loop_mode` | web ↔ PLC |
| HR 0–3 | `pos_base/shoulder/elbow/gripper` (%QW0–3) | PLC → web |
| HR 4 | `mode_code` 0 MANUAL, 1 AUTO, 2 ESTOP | PLC → web |
| HR 5 | `step_now` | PLC → web |
| HR 6 | `cycles` | PLC → web |
| HR 7 | `conv_now` | PLC → web |
| HR 8–31 | `p0_base … p5_gripper` (pose step 1–6, 4 sudut/step) | web → PLC |
| HR 43–46 | `p6_base … p6_gripper` (%MW11–14, pose step 7) | web → PLC |
| HR 32–35 | `cmd_base … cmd_gripper` (%MW0–3) | web ↔ PLC |
| HR 36 | `cmd_speed` | web → PLC |
| HR 37 | `cmd_conv` | web ↔ PLC |
| HR 38 | `step_count` | web → PLC |
| HR 39 | `step_wait` (ms) | web → PLC |
| HR 40 | `auto_speed` | web → PLC |
| HR 41 | `auto_conv` | web → PLC |
| HR 42 | `heartbeat` (ditulis server tiap 1 detik) | server → PLC |

Catatan: di firmware OpenPLC ESP32, `%QWn` = HR n dan `%MWn` = HR 32+n. HR 47 (`%MW15`) dipakai server sebagai penanda restart ESP.

## 5. Logika ladder (ringkas)

| Rung | Isi |
|---|---|
| 1–6 | State machine: E-STOP (latch), Reset, Play (permissive), Stop/selesai, status MANUAL |
| 7–9 | Home, tahan posisi saat keluar AUTO/E-STOP (+ conveyor 0), Stop conveyor manual |
| 10–14 | Sequencer (maks 7 step) + pemilih pose (Pick7) untuk mode AUTO |
| 15–19 | Pilih target & kecepatan (manual / auto), interlock conveyor saat E-STOP |
| 20–23 | 4 × ServoAxis (PWM 50 Hz, gerak halus) |
| 24 | Semua servo sampai target |
| 25–26 | Watchdog web + conveyor (interlock: tidak E-STOP **dan** web terhubung) |
| 27–29 | Status mode ke web |
| 30–32 | Hapus tombol pulse |

Keselamatan yang diterapkan:
- Reset E-STOP **tidak** menjalankan robot; kembali ke MANUAL dengan posisi ditahan dan conveyor 0.
- Play ditolak saat E-STOP (permissive).
- Conveyor berhenti otomatis kalau web/laptop putus > 3 detik (watchdog).
- E-STOP di sini adalah fungsi software; untuk mesin sungguhan tetap perlu rangkaian E-Stop hardware.
