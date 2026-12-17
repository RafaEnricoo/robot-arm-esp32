/*
  ROBOT ARM + CONVEYOR v2  -  ESP32 (Arduino IDE)
  ------------------------------------------------------------------
    - Web HMI v2 ("Arm Studio") lewat kabel USB (jembatan.py) atau WiFi (web_data.h)
    - Kontrol servo SG90 (4 sendi, dengan batas sudut per sendi), conveyor L298N,
      sensor IR, mode MANUAL/AUTO/E-STOP, program teach sampai 20 step
    - Pengaturan program tersimpan otomatis di memori flash ESP32

  Cara pakai ada di README.md. Ringkasnya:
    1. Arduino IDE -> Board: "ESP32 Dev Module" (paket esp32 by Espressif, versi 2.x atau 3.x)
    2. Upload, tutup Serial Monitor
    3. Di laptop jalankan jalankan.bat, lalu buka http://localhost:8080
*/

// Cara web terhubung ke ESP32 (boleh dua-duanya aktif):
#ifndef USE_USB
#define USE_USB   1     // 1 = lewat KABEL USB: jalankan jembatan.py di laptop (bawaan, tanpa WiFi)
#endif
#ifndef USE_WIFI
#define USE_WIFI  0     // 1 = lewat WiFi: web disajikan ESP32 sendiri (wajib Partition Scheme "Huge APP")
#endif
#define USB_BAUD  115200  // harus sama dengan --baud di jembatan.py (dan Serial Monitor). 230400 terbukti tidak stabil di kabel CH340

#include <Preferences.h>
#if USE_WIFI
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include "web_data.h"
#endif

// =====================================================================
//  KONFIGURASI  (ubah di sini)
// =====================================================================
// WiFi: isi SSID & password untuk bergabung ke WiFi/hotspot HP.
// Kosongkan WIFI_SSID  ->  ESP32 membuat hotspot sendiri (AP_SSID), alamat http://192.168.4.1
const char* WIFI_SSID = "";
const char* WIFI_PASS = "";
const char* AP_SSID   = "RobotArm";
const char* AP_PASS   = "12345678";        // minimal 8 karakter
const char* HOSTNAME  = "robotarm";        // alamat tambahan: http://robotarm.local

// Pin servo
#define PIN_BASE      13       // Base
#define PIN_SHOULDER  27       // Lengan Atas
#define PIN_ELBOW     14       // Siku
#define PIN_GRIPPER   26       // Gripper

// Pin L298N (conveyor)
#define PIN_IN1       16
#define PIN_IN2       17
#define PIN_EN        -1       // -1 = ENA tetap di-jumper: kecepatan diatur lewat PWM di pin IN1/IN2 (tanpa ubah kabel).
                               // Atau lepas jumper ENA, sambung ke GPIO (mis. 25) dan isi nomornya di sini.
#ifndef CONV_INVERT
#define CONV_INVERT   true     // arah 'jalan' = arah kotak menuju sensor (ganti false kalau terbalik)
#endif
#ifndef BRAKE_MS
#define BRAKE_MS      250      // rem aktif L298N saat conveyor berhenti (IN1=IN2=HIGH), supaya belt langsung diam. 0 = tanpa rem
#endif
#define MIN_DUTY      90       // duty PWM minimal (0..255) supaya motor mulai berputar saat speed rendah (naikkan kalau motor tidak jalan di speed kecil)

// Sensor IR obstacle avoidance (FC-51 / E18-D80NK / sejenis) di ujung KIRI conveyor
#define PIN_IR        25       // pin OUT sensor. Sumber daya sensor ke 3V3 (jangan 5V: output 5V merusak ESP32)
#define IR_ACTIVE_LOW true     // true = OUT bernilai LOW saat ada benda (hampir semua modul)

// Mode AUTO tanpa laptop: 0 = AUTO tetap jalan walau web ditutup, 1 = conveyor berhenti kalau web tidak terhubung
#define AUTO_NEEDS_WEB 0

// Gerak servo
#define KICK_DEG      2.0f     // dorongan kecil melewati target (melawan gesekan servo yang berat)
#define KICK_MS       150      // lama dorongan; KICK_DEG 0 = nonaktif

// Urutan sendi di seluruh program: 0 Base, 1 Lengan Atas, 2 Siku, 3 Gripper
// Batas sudut aman tiap sendi (servo tidak akan diperintah keluar dari rentang ini)
#ifndef NO_JOINT_LIMITS
const int16_t JMIN[4] = {  0,   0,   0,   0};   // ubah kalau mau membatasi (contoh lama: 20, 140, 0, 0)
const int16_t JMAX[4] = {180, 180, 180, 180};   // (contoh lama: 150, 180, 55, 180)
#else
const int16_t JMIN[4] = {0, 0, 0, 0};
const int16_t JMAX[4] = {180, 180, 180, 180};
#endif
// Pose Home / posisi parkir (Base, Lengan Atas, Siku, Gripper)
#ifndef NO_JOINT_LIMITS
const int16_t DEFAULT_POSE[4] = {90, 160, 45, 90};
#else
const int16_t DEFAULT_POSE[4] = {105, 30, 60, 160};
#endif
// Gripper: buka dan tutup (dipakai program bawaan)
#define GRIP_BUKA     120
#define GRIP_TUTUP    170

#define DEBUG_SERIAL  1        // 1 = tampilkan status tiap detik di Serial Monitor

// =====================================================================
//  PETA REGISTER  (sama dengan versi OpenPLC, supaya web tidak berubah)
//    HR 0-3   posisi aktual base..gripper        HR 4  mode (0 MANUAL, 1 AUTO, 2 ESTOP)
//    HR 5     step aktif    HR 6 siklus          HR 7  conveyor aktual
//    HR 8-31  pose step 1-6 (4 sudut per step)   HR 43-46 pose step 7
//    HR 32-35 target manual                      HR 36 kecepatan manual
//    HR 37    conveyor manual (-100..100)        HR 38 jumlah step     HR 39 jeda (ms)
//    HR 40    kecepatan AUTO                     HR 41 conveyor AUTO (0 = mati, selain 0 = jalan)
//    --- tambahan mode sensor IR ---
//    HR 47    kecepatan conveyor 10..100 %       HR 48 mode sensor (0/1)
//    HR 49    jeda setelah kotak terdeteksi (ms) HR 50 batas tunggu kotak (detik, 0 = mati)
//    HR 51    percobaan ulang jika gagal ambil
//    HR 52 fase  HR 53 kode gagal  HR 54 jumlah kotak  HR 55 sensor IR  HR 56 percobaan ke-n
//    Coil 0 Home, 1 Play, 2 Stop, 3 E-Stop, 4 Reset (pulse), 5 Loop
// =====================================================================
#define MAX_STEPS 20                              // jumlah step maksimum
#define N_REGS 116                                // HR 64..115 = pose step 8..20
static inline int poseReg(int st) { return st < 6 ? 8 + 4 * st : (st == 6 ? 43 : 64 + 4 * (st - 7)); }
static volatile int16_t R[N_REGS];
static volatile bool    C[6];

static bool     estop = false, autoRun = false;
static uint32_t lastPoll = 0;            // kapan web terakhir minta status (watchdog)
static volatile bool     dirty = false;
static volatile uint32_t dirtyAt = 0;

#if USE_WIFI
static WebServer server(80);
#endif
static Preferences prefs;

// ---------------------------------------------------------------------
//  PWM (kompatibel core ESP32 2.x dan 3.x)
// ---------------------------------------------------------------------
#ifndef ESP_ARDUINO_VERSION_MAJOR
#define ESP_ARDUINO_VERSION_MAJOR 2
#endif
static void pwmAttach(int pin, int ch, int freq, int bits) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(pin, freq, bits);
#else
  ledcSetup(ch, freq, bits);
  ledcAttachPin(pin, ch);
#endif
}
static void pwmWrite(int pin, int ch, uint32_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(pin, duty);
#else
  ledcWrite(ch, duty);
#endif
}

// ---------------------------------------------------------------------
//  Servo: gerak halus ke target dengan kecepatan derajat/detik (+ kick)
// ---------------------------------------------------------------------
struct ServoCh {
  int pin, ch;
  float cur;
  uint32_t last, kickUntil;
  int8_t dir;
  bool moving;
};
static ServoCh SV[4] = {
  {PIN_BASE, 0, 0, 0, 0, 0, false}, {PIN_SHOULDER, 1, 0, 0, 0, 0, false},
  {PIN_ELBOW, 2, 0, 0, 0, 0, false}, {PIN_GRIPPER, 3, 0, 0, 0, 0, false}
};

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int jclamp(int k, int v) { return clampi(v, JMIN[k & 3], JMAX[k & 3]); }

static void servoWrite(int k, float deg) {      // pakai indeks (bukan tipe struct) agar aman dari prototipe otomatis Arduino IDE
  ServoCh& s = SV[k];
  uint32_t us = 500 + (uint32_t)(deg * 1900.0f / 180.0f + 0.5f);     // SG90: 500..2400 us = 0..180 derajat
  pwmWrite(s.pin, s.ch, us * 16383UL / 20000UL);                      // 14-bit, periode 20000 us
}

// return true kalau sudah sampai target
static bool servoUpdate(int k, int target, int speed, bool run, uint32_t now) {
  ServoCh& s = SV[k];
  float dt = (now - s.last) / 1000.0f;
  s.last = now;
  float tgt = jclamp(k, target);
  if (run) {
    float step = clampi(speed, 5, 360) * dt;
    float d = tgt - s.cur;
    if (fabsf(d) <= step) {
      s.cur = tgt;
      if (s.moving) { s.moving = false; s.kickUntil = now + KICK_MS; }
    } else {
      s.cur += (d > 0 ? step : -step);
      s.dir = (d > 0 ? 1 : -1);
      s.moving = true;
    }
  }
  float out = s.cur;
  if (run && KICK_DEG > 0 && (int32_t)(s.kickUntil - now) > 0 && s.dir != 0)
    out = (float)jclamp(k, (int)(s.cur + s.dir * KICK_DEG + 0.5f));
  servoWrite(k, out);
  return run && fabsf(tgt - s.cur) < 0.5f;
}

// ---------------------------------------------------------------------
//  Conveyor (L298N)
// ---------------------------------------------------------------------
static int convActual = 0;
// v = persen bertanda (-100..100). Kecepatan lewat PWM: di pin EN kalau PIN_EN dipakai, kalau tidak di pin IN1/IN2
// (ENA tetap di-jumper, tidak perlu ubah kabel).
static void conveyorSet(int v) {
  static int prevV = 0;
  static uint32_t brakeUntil = 0;
  v = clampi(v, -100, 100);
  if (v == 0 && prevV != 0 && BRAKE_MS > 0) brakeUntil = millis() + BRAKE_MS;   // baru saja berhenti: rem
  if (v != 0) brakeUntil = 0;
  prevV = v;
  convActual = v;
  if (v == 0 && brakeUntil && (int32_t)(millis() - brakeUntil) < 0) {          // rem aktif: kedua sisi motor HIGH
    if (PIN_EN >= 0) { digitalWrite(PIN_IN1, HIGH); digitalWrite(PIN_IN2, HIGH); pwmWrite(PIN_EN, 6, 255); }
    else { pwmWrite(PIN_IN1, 4, 255); pwmWrite(PIN_IN2, 5, 255); }
    return;
  }
  int a = v < 0 ? -v : v;
  uint32_t duty = (a == 0) ? 0 : (uint32_t)(MIN_DUTY + (255 - MIN_DUTY) * (a - 1) / 99);
  bool fwd = (v > 0) != (bool)CONV_INVERT;
  if (PIN_EN >= 0) {
    digitalWrite(PIN_IN1, (a && fwd) ? HIGH : LOW);
    digitalWrite(PIN_IN2, (a && !fwd) ? HIGH : LOW);
    pwmWrite(PIN_EN, 6, duty);
  } else {
    pwmWrite(PIN_IN1, 4, (a && fwd) ? duty : 0);
    pwmWrite(PIN_IN2, 5, (a && !fwd) ? duty : 0);
  }
}

// ---------------------------------------------------------------------
//  Pemutar program step (AUTO)
// ---------------------------------------------------------------------
static struct {
  bool prevRun = false, fresh = false, waiting = false, finished = false;
  int step = 0, cycles = 0;
  uint32_t t0 = 0;
} SQ;

static void sequencer(bool run, bool reached, int count, int waitMs, bool repeat, int startStep) {
  int n = count > MAX_STEPS ? MAX_STEPS : count;
  if (run && !SQ.prevRun) {                       // AUTO baru dimulai
    SQ.step = startStep; SQ.cycles = 0; SQ.waiting = false; SQ.finished = (n <= startStep); SQ.fresh = true;
  }
  SQ.prevRun = run;
  if (!run) { SQ.waiting = false; SQ.finished = false; return; }
  if (SQ.finished) return;
  if (SQ.fresh) { SQ.fresh = false; return; }     // step baru: abaikan 'sampai' satu scan
  if (!SQ.waiting) {
    if (reached) { SQ.waiting = true; SQ.t0 = millis(); }
    return;
  }
  if (waitMs < 0) waitMs = 0;
  if (millis() - SQ.t0 < (uint32_t)waitMs) return;
  int next = SQ.step + 1;
  if (next >= n) {
    SQ.cycles++;
    if (!repeat) { SQ.finished = true; SQ.waiting = false; return; }
    next = startStep;
  }
  SQ.step = next; SQ.waiting = false; SQ.fresh = true;
}

// ---------------------------------------------------------------------
//  Satu siklus scan (tiap 20 ms) - setara program ladder main
// ---------------------------------------------------------------------
static bool prevAuto = false, allReached = false;

// Fase mode sensor IR (HR 52)
enum { PH_IDLE = 0, PH_REST, PH_WAIT, PH_APPROACH, PH_SETTLE, PH_PICK, PH_CHECK, PH_RETURN };
// Kode gagal (HR 53)
enum { F_NONE = 0, F_MISS = 1, F_TIMEOUT = 2, F_EMPTY = 3 };
static int      phase = PH_IDLE, retries = 0;
static bool     retryPending = false;
static uint32_t phaseT0 = 0;
static int      irOn = 0, irOff = 0;
static bool     irState = false;
static const char* PH_NAME[] = {"-", "KE POSISI SIAGA", "MENUNGGU KOTAK", "KOTAK MENDEKAT", "BERHENTI", "MENGAMBIL", "MEMERIKSA", "KEMBALI KE SIAGA"};

static void touch() { dirty = true; dirtyAt = millis(); }

static void holdPosition() {                      // target manual = posisi sekarang, conveyor manual mati
  for (int k = 0; k < 4; k++) R[32 + k] = (int16_t)(SV[k].cur + 0.5f);
  R[37] = 0;
  touch();
}

static void setPhase(int p, uint32_t now) {
  phase = p; phaseT0 = now;
  if (p == PH_REST || p == PH_RETURN) allReached = false;           // jangan pakai status 'sampai' yang lama
#if DEBUG_SERIAL
  Serial.printf("# [FASE] %s\n", PH_NAME[p]);
#endif
}

static void raiseFault(int f) {
  R[53] = f;
  autoRun = false;
  phase = PH_IDLE;
#if DEBUG_SERIAL
  Serial.printf("# [GAGAL] kode %d: %s\n", f, f == F_MISS ? "kotak tidak berhasil diambil" : (f == F_TIMEOUT ? "kotak tidak datang (batas tunggu habis)" : "program kurang (butuh minimal 2 step: step 1 = siaga)"));
#endif
}

static void scan() {
  uint32_t now = millis();
  bool hostOk = lastPoll != 0 && (now - lastPoll) < 3000;     // watchdog: web masih terhubung

  // --- sensor IR dengan debounce (langsung terdeteksi dalam 1 scan = 20 ms, 5 scan = 100 ms untuk kosong) ---
  bool raw = (digitalRead(PIN_IR) == (IR_ACTIVE_LOW ? LOW : HIGH));
  if (raw) { if (irOn < 1000) irOn++; irOff = 0; } else { if (irOff < 1000) irOff++; irOn = 0; }
  if (irOn >= 1) irState = true; else if (irOff >= 5) irState = false;

  // --- tombol (pulse) ---
  bool bHome = C[0], bPlay = C[1], bStop = C[2], bEstop = C[3], bReset = C[4];
  C[0] = C[1] = C[2] = C[3] = C[4] = false;
  if (bReset) R[53] = F_NONE;                     // reset juga menghapus status gagal
  if (bReset && !bEstop && estop) {               // RESET hanya melepas kalau E-STOP tidak sedang ditekan
    estop = false;
    holdPosition();
#if DEBUG_SERIAL
    Serial.println("# [E-STOP] di-reset -> MANUAL");
#endif
  }
  if (bEstop && !estop) {
    estop = true;
#if DEBUG_SERIAL
    Serial.println("# [E-STOP] aktif");
#endif
  }
  bool sensorMode = R[48] != 0;
  if (bPlay && !estop && !autoRun) {
    R[53] = F_NONE;
    if (sensorMode && R[38] < 2) {
      raiseFault(F_EMPTY);
    } else {
      autoRun = true; retries = 0; retryPending = false;
      irState = raw; irOn = raw ? 3 : 0; irOff = raw ? 0 : 5;     // baca sensor segar saat mulai (tanpa sisa debounce lama)
      if (sensorMode) setPhase(PH_REST, now);
#if DEBUG_SERIAL
      Serial.println(sensorMode ? "# [AUTO] mulai (mode sensor IR)" : "# [AUTO] mulai");
#endif
    }
  }
  if (bStop || estop) autoRun = false;
  if (autoRun && !sensorMode && SQ.finished) autoRun = false;   // program selesai (tanpa loop)

  // --- urutan mode sensor IR ---
  if (autoRun && sensorMode) {
    switch (phase) {
      case PH_REST:
        if (allReached) setPhase(PH_WAIT, now);
        break;
      case PH_WAIT:
        if (irState) setPhase(R[49] > 0 ? PH_APPROACH : PH_SETTLE, now);   // jeda 0 = conveyor langsung berhenti
        else if (R[50] > 0 && now - phaseT0 > (uint32_t)R[50] * 1000UL) raiseFault(F_TIMEOUT);
        break;
      case PH_APPROACH:                           // conveyor masih jalan agar kotak sampai di posisi ambil
        if (now - phaseT0 >= (uint32_t)(R[49] < 0 ? 0 : R[49])) setPhase(PH_SETTLE, now);
        break;
      case PH_SETTLE:                             // tunggu conveyor benar-benar diam
        if (now - phaseT0 >= 400) setPhase(PH_PICK, now);
        break;
      case PH_CHECK:                              // kotak harus sudah tidak terlihat sensor
        if (!irState) {
          R[54] = (int16_t)(R[54] + 1);
          retries = 0;
#if DEBUG_SERIAL
          Serial.printf("# [OK] kotak ke-%d dipindahkan\n", R[54]);
#endif
          retryPending = false;
          setPhase(PH_RETURN, now);
        } else if (now - phaseT0 > 1200) {
          retries++;
#if DEBUG_SERIAL
          Serial.printf("# [MISS] kotak masih terdeteksi, percobaan ulang %d/%d\n", retries, R[51]);
#endif
          if (retries > R[51]) raiseFault(F_MISS); else { retryPending = true; setPhase(PH_RETURN, now); }
        }
        break;
      case PH_RETURN:                             // kembali ke step 1 (siaga), lalu menunggu kotak atau mengulang
        if (allReached) setPhase(retryPending ? PH_PICK : PH_WAIT, now);
        break;
      default: break;
    }
  }

  if (!autoRun) phase = PH_IDLE;
  bool manual = !autoRun && !estop;
  if (prevAuto && !autoRun) holdPosition();       // AUTO berhenti -> robot tidak loncat
  prevAuto = autoRun;
  if (bHome && manual) { for (int k = 0; k < 4; k++) R[32 + k] = DEFAULT_POSE[k]; touch(); }
  if (bStop && manual) R[37] = 0;

  // --- program step ---
  bool seqRun = autoRun && (!sensorMode || phase == PH_PICK);
  sequencer(seqRun, allReached, R[38], R[39], sensorMode ? false : (bool)C[5], sensorMode ? 1 : 0);
  if (autoRun && sensorMode && phase == PH_PICK && SQ.finished) setPhase(PH_CHECK, now);

  // --- target, kecepatan, conveyor ---
  int poseStep = sensorMode ? ((phase == PH_PICK || phase == PH_CHECK) ? SQ.step : 0) : SQ.step;
  int st = poseStep < 0 ? 0 : (poseStep > MAX_STEPS - 1 ? MAX_STEPS - 1 : poseStep);
  int tgt[4];
  for (int k = 0; k < 4; k++)
    tgt[k] = autoRun ? R[poseReg(st) + k] : R[32 + k];
  int spd = autoRun ? R[40] : R[36];

  int cspd = clampi(R[47], 10, 100);
  int convCmd;
  if (autoRun && sensorMode) {
    convCmd = (phase == PH_WAIT || phase == PH_APPROACH || (phase == PH_RETURN && !retryPending)) ? cspd : 0;
  } else {
    int v = autoRun ? R[41] : R[37];
    convCmd = v > 0 ? cspd : (v < 0 ? -cspd : 0);
  }
  if (estop) convCmd = 0;

  // --- servo ---
  bool all = true;
  for (int k = 0; k < 4; k++) all &= servoUpdate(k, tgt[k], spd, !estop, now);
  allReached = all;

  // --- conveyor: jalan kalau tidak E-STOP; manual juga butuh web terhubung ---
  bool convAllowed = !estop && (autoRun ? (AUTO_NEEDS_WEB ? hostOk : true) : hostOk);
  conveyorSet(convAllowed ? convCmd : 0);

  // --- status ke web ---
  for (int k = 0; k < 4; k++) R[k] = (int16_t)(SV[k].cur + 0.5f);
  R[4] = estop ? 2 : (autoRun ? 1 : 0);
  R[5] = (int16_t)SQ.step;
  R[6] = (int16_t)SQ.cycles;
  R[7] = (int16_t)convActual;
  R[52] = (int16_t)phase;
  R[55] = irState ? 1 : 0;
  R[56] = (int16_t)retries;
}

// ---------------------------------------------------------------------
//  Penyimpanan otomatis (flash / NVS)
// ---------------------------------------------------------------------
static bool persistent(int a) {
  return (a >= 8 && a <= 36) || (a >= 38 && a <= 41) || (a >= 43 && a <= 51) || (a >= 64 && a < N_REGS);   // HR 37 (conveyor manual) sengaja tidak disimpan
}

static void setDefaults() {
  for (int i = 0; i < N_REGS; i++) R[i] = 0;
  for (int k = 0; k < 4; k++) {
    R[k] = DEFAULT_POSE[k];
    R[32 + k] = DEFAULT_POSE[k];
    for (int s = 0; s < 6; s++) R[8 + 4 * s + k] = DEFAULT_POSE[k];
    R[43 + k] = DEFAULT_POSE[k];
    for (int s = 7; s < MAX_STEPS; s++) R[poseReg(s) + k] = DEFAULT_POSE[k];
  }
  R[36] = 60;  R[38] = 0;  R[39] = 500;  R[40] = 60;  R[41] = 0;
  R[47] = 70;  R[48] = 0;  R[49] = 0;  R[50] = 60;  R[51] = 2;      // speed conveyor, mode sensor, jeda, batas tunggu, percobaan ulang
  C[5] = true;
#ifndef NO_JOINT_LIMITS
  // Program bawaan pick & place (Base, Lengan Atas, Siku, Gripper). Step 1 = siaga. Bisa diubah lewat web.
  static const int16_t PROG[9][4] = {
    { 90, 180,   0, GRIP_BUKA },    // 1 siaga / parkir
    { 90, 180,  20, GRIP_BUKA },    // 2 di atas kotak
    { 90, 150,  55, GRIP_BUKA },    // 3 turun ke kotak
    { 90, 150,  55, GRIP_TUTUP},    // 4 capit
    { 90, 180,   0, GRIP_TUTUP},    // 5 angkat tinggi
    {150, 180,   0, GRIP_TUTUP},    // 6 belok ke ujung awal conveyor
    {150, 150,  15, GRIP_TUTUP},    // 7 turun
    {150, 150,  15, GRIP_BUKA },    // 8 lepas
    {150, 180,  20, GRIP_BUKA },    // 9 naik (lalu kembali ke step 1 otomatis)
  };
  for (int st = 0; st < 9; st++) for (int k = 0; k < 4; k++) R[poseReg(st) + k] = PROG[st][k];
  R[36] = 45;  R[38] = 9;  R[39] = 300;  R[40] = 35;  R[47] = 50;  R[48] = 1;
#endif
}

static void loadSaved() {
  setDefaults();
  int16_t buf[N_REGS] = {0};
  size_t len = prefs.getBytesLength("regs");
  if (len >= 2 * 47 && len <= sizeof(buf) && prefs.getBytes("regs", buf, len) == len) {   // juga membaca simpanan versi lama (47 register)
    for (int i = 0; i < (int)(len / 2); i++)
      if (persistent(i)) R[i] = buf[i];
    for (int k = 0; k < 4; k++) R[32 + k] = (int16_t)jclamp(k, R[32 + k]);
    Serial.println("# Pengaturan program dimuat dari memori ESP32");
  } else {
    Serial.println("# Belum ada pengaturan tersimpan -> memakai bawaan");
  }
  C[5] = prefs.getBool("loop", true);
}

static void saveNow() {
  int16_t buf[N_REGS];
  for (int i = 0; i < N_REGS; i++) buf[i] = R[i];
  prefs.putBytes("regs", buf, sizeof(buf));
  prefs.putBool("loop", C[5]);
}

// ---------------------------------------------------------------------
//  HTTP
// ---------------------------------------------------------------------
// Ambil bilangan bulat setelah kunci "key": ... ; mengembalikan jumlah angka (untuk array) atau 1 (angka tunggal)
static int jsonInts(const String& s, const char* key, int* out, int maxN) {
  String k = String("\"") + key + "\"";
  int p = s.indexOf(k);
  if (p < 0) return 0;
  p = s.indexOf(':', p + k.length());
  if (p < 0) return 0;
  p++;
  while (p < (int)s.length() && s[p] == ' ') p++;
  bool arr = p < (int)s.length() && s[p] == '[';
  if (arr) p++;
  int n = 0;
  while (n < maxN && p < (int)s.length()) {
    while (p < (int)s.length() && (s[p] == ' ' || s[p] == ',')) p++;
    if (p >= (int)s.length()) break;
    char c = s[p];
    if (!(c == '-' || (c >= '0' && c <= '9'))) break;
    out[n++] = (int)s.substring(p).toFloat();
    p++;
    while (p < (int)s.length() && ((s[p] >= '0' && s[p] <= '9') || s[p] == '.')) p++;
    if (!arr) break;
  }
  return n;
}

static bool jsonBool(const String& s, const char* key, bool def) {
  String k = String("\"") + key + "\"";
  int p = s.indexOf(k);
  if (p < 0) return def;
  p = s.indexOf(':', p + k.length());
  if (p < 0) return def;
  p++;
  while (p < (int)s.length() && s[p] == ' ') p++;
  return p < (int)s.length() && (s[p] == 't' || s[p] == '1');
}

// ---- API (dipakai oleh HTTP maupun kabel USB) ----
static const char* API_OK = "{\"ok\":true}";

static void apiState(char* b, size_t sz) {
  lastPoll = millis();
  int n = snprintf(b, sz, "{\"ok\":true,\"pos\":[%d,%d,%d,%d],\"mode\":%d,\"step\":%d,\"cycles\":%d,\"conv\":%d,\"poses\":[",
                   R[0], R[1], R[2], R[3], R[4], R[5], R[6], R[7]);
  for (int s = 0; s < MAX_STEPS; s++) {
    int a = poseReg(s);
    n += snprintf(b + n, sz - n, "%s[%d,%d,%d,%d]", s ? "," : "", R[a], R[a + 1], R[a + 2], R[a + 3]);
  }
  snprintf(b + n, sz - n,
           "],\"cmd\":[%d,%d,%d,%d],\"speed\":%d,\"cmdConv\":%d,\"stepCount\":%d,\"stepWait\":%d,\"autoSpeed\":%d,\"autoConv\":%d,\"loop\":%s,"
           "\"convSpeed\":%d,\"sensor\":%d,\"irDelay\":%d,\"arrive\":%d,\"retryMax\":%d,\"phase\":%d,\"fault\":%d,\"boxes\":%d,\"ir\":%d,\"retryNow\":%d,\"maxSteps\":%d,\"lim\":[[%d,%d],[%d,%d],[%d,%d],[%d,%d]],\"pins\":[%d,%d,%d,%d]}",
           R[32], R[33], R[34], R[35], R[36], R[37], R[38], R[39], R[40], R[41], C[5] ? "true" : "false",
           R[47], R[48], R[49], R[50], R[51], R[52], R[53], R[54], R[55], R[56], MAX_STEPS, JMIN[0], JMAX[0], JMIN[1], JMAX[1], JMIN[2], JMAX[2], JMIN[3], JMAX[3], PIN_BASE, PIN_SHOULDER, PIN_ELBOW, PIN_GRIPPER);
}

static const char* apiRegs(const String& body) {
  int addrArr[1], vals[24];
  if (jsonInts(body, "addr", addrArr, 1) != 1) return "{\"ok\":false,\"error\":\"addr?\"}";
  int n = jsonInts(body, "values", vals, 24);
  int addr = addrArr[0];
  if (n < 1) return "{\"ok\":false,\"error\":\"values?\"}";
  for (int i = 0; i < n; i++) {
    int a = addr + i;
    if (!((a >= 8 && a <= 41) || (a >= 43 && a <= 51) || (a >= 64 && a < N_REGS))) return "{\"ok\":false,\"error\":\"alamat register di luar batas\"}";
  }
  for (int i = 0; i < n; i++) {
    int a = addr + i, v = vals[i];
    if (a >= 8 && a <= 35) v = jclamp((a - 8) & 3, v);                          // sudut (batas per sendi)
    else if (a >= 43 && a <= 46) v = jclamp(a - 43, v);
    else if (a >= 64) v = jclamp((a - 64) & 3, v);
    else if (a == 36 || a == 40) v = clampi(v, 5, 360);                          // kecepatan
    else if (a == 37 || a == 41) v = clampi(v, -100, 100);                       // conveyor
    else if (a == 38) v = clampi(v, 0, MAX_STEPS);                                       // jumlah step
    else if (a == 39) v = clampi(v, 0, 30000);                                   // jeda (ms)
    else if (a == 47) v = clampi(v, 10, 100);                                    // kecepatan conveyor (%)
    else if (a == 48) v = v ? 1 : 0;                                             // mode sensor
    else if (a == 49) v = clampi(v, 0, 5000);                                    // jeda setelah terdeteksi (ms)
    else if (a == 50) v = clampi(v, 0, 600);                                     // batas tunggu kotak (detik)
    else if (a == 51) v = clampi(v, 0, 5);                                       // percobaan ulang
    R[a] = (int16_t)v;
  }
  touch();
  return API_OK;
}

static const char* apiCoil(const String& body) {
  int c[1];
  if (jsonInts(body, "coil", c, 1) != 1 || c[0] < 0 || c[0] > 5) return "{\"ok\":false,\"error\":\"nomor coil di luar batas\"}";
  C[c[0]] = jsonBool(body, "value", false);
  if (c[0] == 5) touch();
  return API_OK;
}

#if USE_USB
// ---------------------------------------------------------------------
//  Kabel USB: satu baris perintah -> satu baris balasan JSON.
//    GET /api/state
//    POST /api/regs {"addr":32,"values":[90,45]}
//    POST /api/coil {"coil":1,"value":true}
//  Baris yang diawali '#' hanya pesan debug (diabaikan jembatan.py).
// ---------------------------------------------------------------------
static void usbLine(const String& line) {
  static char b[1800];
  if (line.indexOf("GET /api/state") == 0) { apiState(b, sizeof(b)); Serial.println(b); }
  else if (line.indexOf("POST /api/regs") == 0) Serial.println(apiRegs(line.substring(14)));
  else if (line.indexOf("POST /api/coil") == 0) Serial.println(apiCoil(line.substring(14)));
}

static void pumpSerial() {
  static String buf;
  while (Serial.available()) {
    char ch = (char)Serial.read();
    if (ch == '\n') { if (buf.length()) usbLine(buf); buf = ""; }
    else if (ch != '\r' && buf.length() < 300) buf += ch;
  }
}
#endif

#if USE_WIFI
static void sendGz(const uint8_t* data, size_t len, const char* type, bool cache) {
  server.sendHeader("Content-Encoding", "gzip");
  server.sendHeader("Cache-Control", cache ? "public, max-age=86400" : "no-cache");
  server.send_P(200, type, (PGM_P)data, len);
}

static void sendJson(const char* body) { server.send(200, "application/json", body); }

static void setupWeb() {
  server.on("/", HTTP_GET, []() { sendGz(WEB_INDEX_GZ, WEB_INDEX_GZ_LEN, "text/html; charset=utf-8", false); });
  server.on("/vendor/three.module.js", HTTP_GET, []() { sendGz(WEB_THREE_GZ, WEB_THREE_GZ_LEN, "application/javascript", true); });
  server.on("/vendor/OrbitControls.js", HTTP_GET, []() { sendGz(WEB_ORBIT_GZ, WEB_ORBIT_GZ_LEN, "application/javascript", true); });
  server.on("/vendor/RoomEnvironment.js", HTTP_GET, []() { sendGz(WEB_ROOM_GZ, WEB_ROOM_GZ_LEN, "application/javascript", true); });
  server.on("/api/state", HTTP_GET, []() { static char b[1800]; apiState(b, sizeof(b)); sendJson(b); });
  server.on("/api/regs", HTTP_POST, []() { sendJson(apiRegs(server.arg("plain"))); });
  server.on("/api/coil", HTTP_POST, []() { sendJson(apiCoil(server.arg("plain"))); });
  server.on("/favicon.ico", HTTP_GET, []() { server.send(204); });
  server.onNotFound([]() { server.send(404, "text/plain", "404"); });
  server.begin();
}
#endif

#if USE_WIFI
// ---------------------------------------------------------------------
//  Jaringan
// ---------------------------------------------------------------------
static void startNetwork() {
  WiFi.persistent(false);
  WiFi.setHostname(HOSTNAME);
  bool ok = false;
  if (strlen(WIFI_SSID) > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.printf("Menyambung ke WiFi \"%s\" ", WIFI_SSID);
    for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print('.'); }
    Serial.println();
    ok = WiFi.status() == WL_CONNECTED;
    if (ok) Serial.printf("WiFi tersambung. Buka:  http://%s  atau  http://%s.local\n", WiFi.localIP().toString().c_str(), HOSTNAME);
    else Serial.println("Gagal tersambung ke WiFi -> membuat hotspot sendiri");
  }
  if (!ok) {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    Serial.printf("Hotspot \"%s\" (password %s) aktif. Sambungkan HP/laptop ke situ, lalu buka:  http://%s\n",
                  AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str());
  }
  WiFi.setSleep(false);                          // latensi lebih rendah
  if (MDNS.begin(HOSTNAME)) MDNS.addService("http", "tcp", 80);
}
#endif

// ---------------------------------------------------------------------
void setup() {
  Serial.begin(USB_BAUD);
  delay(200);
  Serial.println("\n# === Robot Arm v2 ESP32 (Arduino) ===");

  pinMode(PIN_IR, INPUT_PULLUP);
  if (PIN_EN >= 0) {                              // ENA dipakai: IN1/IN2 digital, kecepatan di pin EN
    pinMode(PIN_IN1, OUTPUT); pinMode(PIN_IN2, OUTPUT);
    digitalWrite(PIN_IN1, LOW); digitalWrite(PIN_IN2, LOW);
    pwmAttach(PIN_EN, 6, 1000, 8); pwmWrite(PIN_EN, 6, 0);
  } else {                                        // ENA di-jumper: kecepatan lewat PWM di IN1/IN2
    pwmAttach(PIN_IN1, 4, 1000, 8); pwmWrite(PIN_IN1, 4, 0);
    pwmAttach(PIN_IN2, 5, 1000, 8); pwmWrite(PIN_IN2, 5, 0);
  }

  prefs.begin("armv2", false);
  loadSaved();

  for (int k = 0; k < 4; k++) {                  // servo mulai dari target manual terakhir (tidak loncat)
    pwmAttach(SV[k].pin, SV[k].ch, 50, 14);
    SV[k].cur = (float)jclamp(k, R[32 + k]);
    SV[k].last = millis();
    servoWrite(k, SV[k].cur);
  }

#if USE_WIFI
  startNetwork();
  setupWeb();
#endif
#if USE_USB
  Serial.println("# Mode kabel USB: jalankan jembatan.py di laptop");
#endif
  Serial.println("# setup selesai");
}

void loop() {
  static uint32_t tScan = 0;
  static bool first = true;
  if (millis() - tScan >= 20) {                  // siklus kontrol tiap 20 ms
    tScan = millis();
    scan();
    if (first) { first = false; Serial.println("# scan pertama ok"); }
  }
#if USE_WIFI
  server.handleClient();
#endif
#if USE_USB
  pumpSerial();
#endif
  if (dirty && millis() - dirtyAt > 2000) {      // simpan setelah 2 detik tidak ada perubahan (hemat flash)
    dirty = false;
    saveNow();
  }
#if DEBUG_SERIAL
  static uint32_t tDbg = 0;
  if (millis() - tDbg > 1000) {
    tDbg = millis();
    static const char* M[] = {"MANUAL", "AUTO", "ESTOP"};
    Serial.printf("# [%s] pos=%d,%d,%d,%d step=%d conv=%d ir=%d fase=%s kotak=%d web=%s\n", M[(R[4] < 0 || R[4] > 2) ? 0 : R[4]],
                  R[0], R[1], R[2], R[3], R[5] + 1, R[7], R[55], PH_NAME[(R[52] < 0 || R[52] > 7) ? 0 : R[52]], R[54],
                  (lastPoll && millis() - lastPoll < 3000) ? "ok" : "putus");
  }
#endif
  delay(1);
}
