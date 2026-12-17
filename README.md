<div align="center">

# 🦾 Robot Arm ESP32 — Pick & Place dengan Conveyor, Sensor IR, dan Web 3D

**Lengan robot 4 servo + conveyor motor DC + sensor IR, dikendalikan ESP32 dan dipantau lewat web 3D real-time.**<br>
Tiga pendekatan dalam satu repo: **OpenPLC (ladder)**, **Arduino IDE**, dan **Arm Studio**.

[![ESP32](https://img.shields.io/badge/ESP32-Arduino%20Core%202.x%20%7C%203.x-E7352C?logo=espressif&logoColor=white)](https://github.com/espressif/arduino-esp32)
[![OpenPLC](https://img.shields.io/badge/OpenPLC-Ladder%20%2B%20C%2B%2B%20blocks-1f6feb)](https://autonomylogic.com/)
[![Three.js](https://img.shields.io/badge/Three.js-r160-000000?logo=threedotjs&logoColor=white)](https://threejs.org/)
[![Python](https://img.shields.io/badge/Python-3.x-3776AB?logo=python&logoColor=white)](https://www.python.org/)
[![Modbus](https://img.shields.io/badge/Protocol-Modbus%20RTU%20%7C%20HTTP%20JSON-0aa)](#-peta-register)

[▶️ Tonton demo di YouTube](https://youtu.be/wunMNd3YmKE) · [Mulai cepat](#-mulai-cepat) · [Arsitektur](#-arsitektur) · [Simulator](#-simulator-tanpa-hardware)

<a href="https://youtu.be/wunMNd3YmKE"><img src="docs/img/hero.png" alt="Web 3D ARM-PLC: kendali manual, lengan menjangkau conveyor" width="100%"></a>

</div>

---

## 📌 Ringkasan

Proyek mata kuliah **Otomasi Industri** (Politeknik Negeri Semarang). Lengan robot mengambil kotak dari conveyor
secara otomatis: kotak berjalan ke kiri → **sensor IR** mendeteksi → conveyor berhenti → lengan **mengambil dan
memindahkan** kotak ke sisi kanan → conveyor jalan lagi. Semua bisa dikendalikan dan diprogram dari **browser**,
lengkap dengan **visualisasi 3D** yang mengikuti posisi servo asli.

| | Versi | Otak kendali | Fitur utama | Folder |
|---|---|---|---|---|
| ⭐ | **Arduino** *(terbaru, dipakai di video)* | Sketch ESP32 (Arduino IDE) | 20 step, mode sensor IR, hitung kotak, coba-ulang otomatis, akselerasi servo halus, simpan di flash | [`Robot_Arm_Arduino/`](Robot_Arm_Arduino) |
| 🏭 | **OpenPLC** | Ladder diagram + blok C/C++ (OpenPLC Editor) | 7 step, Modbus RTU, program dipulihkan otomatis saat ESP restart | [`Robot_Arm_PLC_dan_Web/`](Robot_Arm_PLC_dan_Web) |
| 🎨 | **Arm Studio (v2)** | Sketch ESP32 (Arduino IDE) | UI alternatif bertema terang, program pick & place 9 step bawaan, batas sudut per sendi | [`Robot_Arm_PLC_dan_Web_v2/`](Robot_Arm_PLC_dan_Web_v2) |

> Versi **Arduino** dan **OpenPLC** memakai **file web yang sama persis**. Web mengenali sendiri sedang tersambung ke
> mana: di OpenPLC otomatis menjadi mode 7 step tanpa fitur sensor.

---

## ✨ Fitur

<table>
<tr>
<td width="50%" valign="top">

**🕹️ Kendali manual**
- Slider per sendi (Base, Shoulder, Elbow, Gripper) + jog ±1 / ±5
- Penanda target vs posisi aktual di tiap penggaris
- Kecepatan servo (°/s), conveyor Start/Stop + kecepatan (%)
- Simpan pose sekarang sebagai default

**🧭 Visualisasi 3D**
- Model lengan + conveyor + kardus + sensor IR (three.js)
- *Ghost* pose target, jejak ujung gripper
- Tampilan Iso / Depan / Samping / Atas, zoom, kamera diingat
- Panel **Atur**: kalibrasi arah, skala, dan offset tiap sendi

</td>
<td width="50%" valign="top">

**📋 Program teach**
- Sampai 20 step: **Rekam**, **Coba**, ubah ±1, hapus step di mana saja
- Jeda antar step, kecepatan AUTO, loop
- Tersimpan otomatis (flash ESP32 / `program.json`)

**🤖 Mode otomatis + sensor IR**
- Siklus: siaga → tunggu kotak → ambil → periksa → kembali
- Debounce sensor, batas tunggu kotak, coba ulang jika gagal
- Penghitung kotak dan peringatan gagal yang jelas
- **E-STOP** selalu terlihat, watchdog koneksi web

</td>
</tr>
</table>

---

## 🖼️ Tampilan

| Mode otomatis dengan sensor IR | Versi OpenPLC (7 step, tanpa sensor) |
|---|---|
| <img src="docs/img/program.png" alt="Tab Program: mode sensor IR berjalan, fase Mengambil"> | <img src="docs/img/plc.png" alt="Web yang sama tersambung ke OpenPLC: 7 step"> |

| Arm Studio (v2) | Tampilan HP |
|---|---|
| <img src="docs/img/v2.png" alt="Arm Studio: tema terang, kendali manual"> | <p align="center"><img src="docs/img/mobile.png" alt="Web di layar HP" width="260"></p> |

---

## 🏗️ Arsitektur

```mermaid
flowchart TB
    subgraph PC["💻 Laptop"]
        B["🌐 Browser<br/>web 3D (three.js)"]
        J["🐍 jembatan.py / server_win.py<br/>HTTP :8080"]
    end
    subgraph MCU["🔌 ESP32"]
        F["Firmware Arduino<br/>atau program OpenPLC"]
    end
    subgraph HW["⚙️ Hardware"]
        S["4× servo<br/>Base · Shoulder · Elbow · Gripper"]
        M["Motor DC conveyor<br/>via L298N (PWM)"]
        IR["Sensor IR<br/>obstacle module"]
    end
    B -- "GET /api/state · POST /api/regs · /api/coil" --> J
    J -- "USB serial<br/>(JSON baris · Modbus RTU)" --> F
    B -. "mode WiFi (opsional)<br/>web tertanam di ESP32" .-> F
    F --> S
    F --> M
    IR --> F
```

**Alur mode sensor IR** (berulang terus):

```mermaid
stateDiagram-v2
    [*] --> Siaga: Play
    Siaga --> Menunggu: lengan di step 1
    Menunggu --> Mendekat: IR mendeteksi kotak
    Menunggu --> Gagal: batas tunggu habis
    Mendekat --> Berhenti: jeda setelah terdeteksi
    Berhenti --> Mengambil: conveyor diam
    Mengambil --> Memeriksa: step 2..N selesai
    Memeriksa --> Kembali: sensor kosong (kotak +1)
    Memeriksa --> Kembali: masih ada kotak (coba ulang)
    Memeriksa --> Gagal: coba ulang habis
    Kembali --> Menunggu
    Gagal --> [*]: peringatan merah, conveyor mati
```

---

## 🧰 Hardware

| Komponen | Keterangan |
|---|---|
| ESP32 DevKit (ESP32-C3 juga bisa untuk versi OpenPLC) | Otak kendali |
| 4× servo SG90 | Base, Shoulder, Elbow, Gripper |
| Rangka lengan dari stik kayu | Ringan, mudah dibuat dan dimodifikasi |
| Motor DC + driver **L298N** | Conveyor (ENA boleh tetap di-jumper, kecepatan lewat PWM di IN1/IN2) |
| Modul sensor IR obstacle (3 pin) | VCC ke **3V3**, OUT aktif LOW |
| Catu 5 V terpisah untuk servo (≥ 2–3 A) + kapasitor 470–1000 µF | **GND disatukan** dengan ESP32 |

### Wiring default (versi Arduino)

| Fungsi | GPIO |
|---|---|
| Servo Base / Shoulder / Elbow / Gripper | 13 / 27 / 12 / 14 |
| L298N IN1 / IN2 | 16 / 17 |
| L298N ENA | `PIN_EN = -1` (di-jumper) |
| Sensor IR OUT | 33 |

> Pin versi lain ada di README masing-masing folder. Semua pin bisa diubah di bagian atas sketch
> (atau variabel `pin_*` di OpenPLC).

---

## 🚀 Mulai cepat

### Versi Arduino (disarankan)

1. **Arduino IDE** → Boards Manager → pasang **esp32 by Espressif Systems** (2.x / 3.x). Tidak perlu library tambahan.
2. Buka `Robot_Arm_Arduino/Robot_Arm_Arduino.ino`, pilih **ESP32 Dev Module** dan port COM, lalu **Upload**.
3. **Tutup Serial Monitor**, lalu jalankan jembatan USB:
   ```bash
   pip install pyserial
   cd Robot_Arm_Arduino
   python jembatan.py            # port ESP32 dicari otomatis (atau klik dua kali jalankan.bat)
   ```
4. Buka **http://localhost:8080**.

<details>
<summary><b>Mode WiFi (tanpa laptop)</b></summary>

Di sketch ubah `USE_WIFI` jadi `1`, isi `WIFI_SSID`/`WIFI_PASS` (atau kosongkan agar ESP32 membuat hotspot
**RobotArm**, password `12345678`, alamat `http://192.168.4.1`). Pilih **Tools → Partition Scheme → Huge APP**.
Setiap kali `web_src/index.html` diubah, jalankan `python buat_web_h.py` lalu upload ulang.
</details>

<details>
<summary><b>Versi OpenPLC</b></summary>

1. **OpenPLC Editor** → Open Project → `Robot_Arm_PLC_dan_Web/Robot_Arm_PLC`.
2. Board **ESP32 Generic**, Modbus RTU aktif (Serial, 115200, slave 1). Pin Mapping biarkan kosong (pin diatur lewat variabel `pin_*`).
3. Compile → Upload, lalu tutup debugger OpenPLC.
4. Jalankan server web:
   ```bash
   cd Robot_Arm_PLC_dan_Web/Robot_Arm_Web
   python server_win.py --port COM7      # Linux: python3 server.py --port /dev/ttyUSB0
   ```
5. Buka **http://localhost:8080**.
</details>

<details>
<summary><b>Versi Arm Studio (v2)</b></summary>

Upload `Robot_Arm_PLC_dan_Web_v2/Robot_Arm_PLC_dan_Web_v2.ino`, tutup Serial Monitor, klik dua kali `jalankan.bat`,
lalu buka **http://localhost:8080**. Program pick & place 9 step sudah terpasang saat pertama dinyalakan.
</details>

---

## 🧪 Simulator (tanpa hardware)

Versi Arduino dan Arm Studio punya **robot virtual** untuk mencoba web dan presentasi tanpa ESP32:

```bash
cd Robot_Arm_Arduino
python simulasi.py               # atau klik dua kali simulasi.bat → http://localhost:8080
```

Simulator meniru register, fase sensor IR, kotak yang datang, dan gerak servo (termasuk akselerasi) seperti firmware asli.

---

## 🗺️ Peta register

Web berkomunikasi lewat tiga endpoint yang sama di semua versi (`/api/state`, `/api/regs`, `/api/coil`).

<details>
<summary><b>Holding register & coil (klik untuk membuka)</b></summary>

| Alamat | Isi | Arah |
|---|---|---|
| Coil 0–4 | Home, Play, Stop, E-STOP, Reset (pulse) | web → ESP |
| Coil 5 | Loop program | web ↔ ESP |
| HR 0–3 | Posisi aktual Base, Shoulder, Elbow, Gripper | ESP → web |
| HR 4 | Mode: 0 MANUAL, 1 AUTO, 2 E-STOP | ESP → web |
| HR 5 / 6 / 7 | Step aktif / siklus selesai / conveyor aktual | ESP → web |
| HR 8–31 | Pose step 1–6 (4 sudut per step) | web → ESP |
| HR 32–35 | Target manual 4 sendi | web ↔ ESP |
| HR 36 | Kecepatan servo manual (°/s) | web → ESP |
| HR 37 | Conveyor manual | web ↔ ESP |
| HR 38 / 39 | Jumlah step / jeda antar step (ms) | web → ESP |
| HR 40 / 41 | Kecepatan servo AUTO / conveyor saat AUTO | web → ESP |
| HR 42 | Heartbeat web (OpenPLC) | server → PLC |
| HR 43–46 | Pose step 7 | web → ESP |
| HR 47 | Kecepatan conveyor % *(Arduino)* · penanda restart *(OpenPLC)* | — |
| HR 48–51 | Mode sensor, jeda setelah terdeteksi, batas tunggu, coba ulang *(Arduino)* | web → ESP |
| HR 52–56 | Fase, kode gagal, jumlah kotak, status IR, percobaan ke- *(Arduino)* | ESP → web |
| HR 64–115 | Pose step 8–20 *(Arduino)* | web → ESP |

</details>

---

## 📁 Struktur repo

```
robot-arm-esp32/
├── Robot_Arm_Arduino/            ⭐ versi Arduino (terbaru)
│   ├── Robot_Arm_Arduino.ino     firmware ESP32: servo, conveyor, sensor IR, AUTO, penyimpanan flash
│   ├── jembatan.py               jembatan HTTP ↔ USB serial (jalankan.bat)
│   ├── simulasi.py               robot virtual tanpa hardware (simulasi.bat)
│   ├── web_src/                  web 3D (index.html + three.js lokal)
│   ├── web_data.h                web terkompresi untuk mode WiFi (dibuat buat_web_h.py)
│   └── tes_usb.bat               diagnosa koneksi USB
├── Robot_Arm_PLC_dan_Web/        🏭 versi OpenPLC
│   ├── Robot_Arm_PLC/            project OpenPLC Editor: ladder main.ld + blok C++ (ServoAxis, Sequencer, MotorL298, Watchdog, Pick7)
│   └── Robot_Arm_Web/            server Modbus RTU (server_win.py / server.py) + web 3D yang sama
├── Robot_Arm_PLC_dan_Web_v2/     🎨 Arm Studio
└── docs/img/                     tangkapan layar README
```

---

## 🛠️ Kalau ada masalah

| Gejala | Solusi |
|---|---|
| Web merah "ESP32 tidak menjawab" | Sketch belum di-upload, Serial Monitor masih terbuka, atau port salah. Cabut-colok kabel, jalankan `tes_usb.bat` |
| ESP32 restart saat servo bergerak (*brownout*) | Beri servo catu 5 V terpisah ≥ 2–3 A, GND disatukan, tambah kapasitor |
| Lengan lemas saat mengangkat kotak | Sudut capit jangan dipaksa melebihi lebar kotak (servo gripper *stall* menyedot arus); turunkan `ACCEL_DEG_S2` agar start lebih lembut |
| Conveyor berlawanan arah | Ubah `CONV_INVERT` (Arduino) / `conv_invert` (OpenPLC) |
| Motor tidak jalan di kecepatan rendah | Naikkan `MIN_DUTY` di sketch |
| Upload gagal "Sketch too big" (mode WiFi) | Partition Scheme **Huge APP** |
| 3D tidak sama dengan robot asli | Panel **Atur** → *Kalibrasi dari pose default*, atau atur arah/offset tiap sendi |

---

## 👥 Tim Penyusun

**Kelompok 5 · Kelas TI-3C**

| Nama | NIM |
|---|---|
| Muhammad Hikmal Alfaridzy B. | 4.33.24.2.13 |
| Muhammad Rafa Enrico ([@RafaEnricoo](https://github.com/RafaEnricoo)) | 4.33.24.2.15 |
| Rajaba Hamim Maududi ([@Hamim688](https://github.com/Hamim688)) | 4.33.24.2.18 |

| | |
|---|---|
| **Mata kuliah** | Otomasi Industri |
| **Dosen pengampu** | Tahan Prahara, S.T., M.Kom. |
| **Program studi** | Sarjana Terapan Teknologi Rekayasa Komputer |
| **Jurusan** | Teknik Elektro |
| **Institusi** | Politeknik Negeri Semarang |

<div align="center">
<sub>Dibuat untuk mata kuliah Otomasi Industri · Politeknik Negeri Semarang</sub>
</div>
