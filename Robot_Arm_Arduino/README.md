# Robot Arm + Conveyor — versi Arduino IDE (ESP32)

Pengganti versi OpenPLC. **Servo, conveyor, dan program AUTO jalan di ESP32**; web 3D yang sama dibuka
di browser lewat **kabel USB** (bawaan) atau lewat WiFi (opsional).

```
Browser  <--HTTP-->  jembatan.py (laptop)  <--kabel USB-->  ESP32 (kontrol servo + conveyor)
```

## 1. Persiapan Arduino IDE (sekali saja)

1. Install paket **esp32 by Espressif Systems** (Boards Manager). Versi 2.x maupun 3.x bisa. Tanpa library tambahan.
2. **Tools → Board → ESP32 Dev Module**, Port = COM ESP32 (sebelumnya COM7).
3. Partition Scheme biarkan default (hanya mode WiFi yang butuh *Huge APP*).

## 2. Upload dan jalankan (mode kabel USB)

1. Buka `Robot_Arm_Arduino.ino`, klik **Upload** (kalau macet di "Connecting...", tahan tombol BOOT).
2. **Tutup Serial Monitor** (port USB cuma bisa dipakai satu program).
3. Jalankan jembatan di laptop: klik dua kali `jalankan.bat`, atau
   ```
   python jembatan.py            (port ESP32 dicari otomatis)
   python jembatan.py --port COM7
   ```
   Butuh `pip install pyserial` (sudah ada kalau pernah menjalankan `server_win.py`).
4. Buka **http://localhost:8080**.

Pesan debug dari ESP32 (E-STOP, AUTO mulai, status tiap detik) tampil di jendela jembatan karena `jalankan.bat` memakai `--log`.
Baud 115200 (`USB_BAUD` di sketch harus sama dengan `--baud`; 230400 tidak stabil di kabel CH340).

## 3. Mode WiFi (opsional)

Di sketch ubah `USE_WIFI` jadi `1` (dan `USE_USB` boleh tetap 1). Isi `WIFI_SSID` / `WIFI_PASS`, atau kosongkan
supaya ESP32 membuat hotspot **RobotArm** (password `12345678`, alamat `http://192.168.4.1`).
Wajib **Tools → Partition Scheme → Huge APP (3MB No OTA)** karena web 3D ikut tertanam di sketch (`web_data.h`).

## 4. Pin (ubah di bagian atas sketch)

| Fungsi | GPIO |
|---|---|
| Servo base / shoulder / elbow / gripper | 13 / 27 / 12 / 14 |
| L298N IN1 / IN2 | 16 / 17 |
| L298N ENA | `PIN_EN = -1` → ENA di-jumper, kecepatan penuh. Kalau mau atur kecepatan: lepas jumper, sambung ENA ke GPIO (mis. 25), isi `PIN_EN = 25` |

Arah conveyor terbalik? Ubah `CONV_INVERT` ke `true`. Semua servo dan L298N butuh **GND yang sama** dengan ESP32.

## 5. Yang sama dengan versi OpenPLC

- Mode MANUAL / AUTO / E-STOP (+ RESET), program sampai 20 step, jeda, kecepatan, loop.
- Conveyor otomatis mati kalau web tidak terhubung lebih dari 3 detik atau saat E-STOP.
- Servo bergerak halus dengan kecepatan derajat/detik, ada "kick" kecil di akhir gerak (`KICK_DEG`, `KICK_MS`)
  supaya base yang berat tidak macet; set `KICK_DEG 0` untuk mematikan.
- Pose default, tombol Default, tampilan 3D, zoom, dan pengaturan 3D sama persis (tersimpan di browser).

## 6. Penyimpanan otomatis

Pose step, jumlah step, jeda, kecepatan manual dan AUTO, conveyor AUTO, loop, dan posisi terakhir
disimpan di memori flash ESP32 (2 detik setelah perubahan terakhir). Setelah mati lalu nyala lagi, semuanya kembali.
Conveyor manual sengaja **tidak** disimpan supaya tidak jalan sendiri saat ESP32 dinyalakan.

## 7. Kalau ada masalah

| Gejala | Penyebab / solusi |
|---|---|
| Upload gagal "Sketch too big" (mode WiFi) | Partition Scheme belum **Huge APP** |
| ESP32 restart saat servo gerak, Serial penuh "Brownout" | Daya USB kurang. Beri servo 5 V terpisah (≥2 A), GND disambung ke ESP32 |
| Web terbuka tapi merah "ESP32 tidak menjawab" | Sketch belum di-upload, Serial Monitor masih terbuka, atau `--port` salah. Coba cabut-colok kabel |
| Mode WiFi: web tidak terbuka | HP harus tersambung ke WiFi yang sama (atau ke hotspot RobotArm); pakai IP dari Serial Monitor |
| Halaman terbuka tapi 3D kosong | Muat ulang (Ctrl+F5); 3D dimuat dari ESP32 dan butuh beberapa detik pertama kali |
| Base tidak mau gerak mulus | Cek daya (lihat di atas); naikkan `KICK_DEG` ke 3 |
| Mau ubah tampilan web | Edit `web_src/index.html`, simpan, muat ulang browser (mode USB langsung berlaku). Mode WiFi: jalankan juga `python buat_web_h.py` dan upload ulang |

## 8. Mode sensor IR: ambil dan letakkan otomatis

Alur (diulang terus-menerus): kotak berjalan di conveyor ke kiri → sensor IR di ujung kiri mendeteksi → conveyor
berhenti → lengan mengambil kotak dan meletakkannya lagi di sisi **kanan** conveyor → conveyor jalan lagi.

**Kabel sensor (modul obstacle avoidance, 3 pin):**

| Pin sensor | ESP32 |
|---|---|
| VCC | **3V3** (jangan 5V: output 5V bisa merusak ESP32) |
| GND | GND |
| OUT | GPIO **33** (`PIN_IR` di sketch). Kalau modulmu HIGH saat ada benda, ubah `IR_ACTIVE_LOW` ke `false` |

Pasang sensor di ujung kiri conveyor menghadap jalur kotak, **di luar jangkauan gerak lengan**. Atur potensiometer
modul sampai LED sensor menyala hanya saat kotak ada di depannya. Benda hitam dan transparan sulit dideteksi sensor IR;
pakai kotak berwarna terang. Beri penahan kecil di ujung kiri supaya posisi berhenti selalu sama.

**Cara memakai (tab Program di web):**
1. Centang **Mode sensor IR**.
2. Isi step 1 sampai N (**maks 20**, minimal 2). **Step 1 = posisi siaga**: lengan menunggu di situ dan kembali ke situ otomatis setiap selesai step terakhir. Step 2 sampai N = urutan ambil dan letakkan. Contoh 7 step (tambah step bila gerakan perlu lebih halus):
   1. posisi siaga (di luar jangkauan sensor)
   2. di atas kotak, gripper terbuka
   3. turun ke kotak, gripper terbuka
   4. gripper menutup (pose sama dengan step 3)
   5. angkat kotak
   6. putar ke sisi kanan conveyor dan turunkan
   7. gripper terbuka (lepas kotak)
3. Jumlah step diisi sesuai (7 pada contoh), jeda tiap step sekitar 400-600 ms (beri waktu gripper menutup dan membuka).
4. Atur kecepatan conveyor di tab **Manual** (10-100 %).
5. Tekan **Play**. Lengan ke step 1 (siaga), conveyor jalan, lalu siklus berjalan sendiri. Tombol **Stop** atau **E-STOP** menghentikan semuanya.

**Pengaturan sensor:**

| Pengaturan | Fungsi |
|---|---|
| Jeda setelah terdeteksi (ms) | Conveyor tetap jalan sebentar setelah sensor menangkap kotak, supaya kotak sampai di posisi ambil. Naikkan kalau kotak berhenti terlalu cepat. |
| Coba ulang jika gagal | Kalau setelah siklus kotak masih terlihat sensor (tidak terangkat), lengan kembali ke siaga lalu mengulang step 2..N sebanyak ini. |
| Batas tunggu kotak (detik) | Kalau kotak tidak muncul selama itu, program berhenti dengan peringatan. 0 = tidak dibatasi. |

**Pengaman (supaya tidak ada kesalahan diam-diam):**
- Setelah lengan selesai, sensor harus sudah kosong. Kalau tidak, lengan mengulang. Kalau masih gagal setelah batas coba ulang, program **berhenti dengan peringatan merah** dan conveyor mati.
- Kotak yang berhasil dipindahkan dihitung (tampil di web dan Serial).
- Peringatan dihapus dengan tombol Reset atau menekan Play lagi.
- Sensor di-debounce (60 ms terdeteksi, 100 ms kosong) agar tidak terpicu getaran.
- AUTO tetap jalan walau web ditutup (`AUTO_NEEDS_WEB 0`). E-STOP hanya bisa ditekan lewat web.

Catatan jujur: tidak ada sistem yang bisa menjamin nol kesalahan. Yang dicek hanya "kotak masih ada di depan sensor atau tidak".
Kalau gripper berhasil menutup tapi kotak jatuh di tengah jalan, sensor ini tidak melihatnya. Ketepatan sangat bergantung pada posisi berhenti
yang konsisten (penahan di ujung kiri), grip yang kuat, dan nilai step yang sudah dikalibrasi.

## 9. Kecepatan conveyor

Kecepatan diatur lewat PWM di pin IN1/IN2 L298N, sehingga **ENA boleh tetap di-jumper** (tidak perlu ubah kabel).
Slider kecepatan ada di tab Manual (10-100 %) dan berlaku juga untuk AUTO. Kalau motor tidak mau jalan di speed rendah,
naikkan `MIN_DUTY` di sketch (bawaan 90 dari 255). Kalau mau memakai pin ENA, lepas jumper, sambung ENA ke GPIO, dan isi `PIN_EN`.

## Isi folder

```
Robot_Arm_Arduino/
  Robot_Arm_Arduino.ino   sketch utama (buka ini di Arduino IDE)
  jembatan.py             jembatan kabel USB (+ jalankan.bat)
  web_src/                web (index.html + three.js), dibaca jembatan.py
  web_data.h              salinan web tertanam untuk mode WiFi (dibuat buat_web_h.py)
  buat_web_h.py           membuat ulang web_data.h dari web_src
```
