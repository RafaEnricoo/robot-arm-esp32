FUNCTION_BLOCK ServoAxis
  VAR_INPUT
    RUN : BOOL;
    PIN : INT;
    TARGET : INT;
    SPEED : INT;
    MIN_DEG : INT;
    MAX_DEG : INT;
  END_VAR
  VAR_OUTPUT
    OK : BOOL;
    POS : INT;
    REACHED : BOOL;
  END_VAR
// Servo SG90 ESP32: PWM hardware 50 Hz, pulsa 500..2400 us = 0..180 derajat.
// Gerak halus: posisi mendekati TARGET dengan kecepatan SPEED (derajat/detik).
// RUN = FALSE -> servo menahan posisi terakhir (dipakai saat E-STOP).
// State disimpan per nomor PIN, jadi tiap servo wajib beda PIN.

static float    sa_cur[48];
static uint32_t sa_last[48];
static uint32_t sa_kick[48];   // waktu akhir 'kick' (ms)
static int8_t   sa_dir[48];    // arah gerak terakhir
static bool     sa_mov[48];    // sedang bergerak
#define SA_KICK_DEG 2.0f       // lewat target sekian derajat
#define SA_KICK_MS  150        // lamanya kick

static int sa_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void sa_write(int pin, float deg)
{
  uint32_t us = 500 + (uint32_t)(deg * 1900.0f / 180.0f + 0.5f);
  ledcWrite(pin, us * 16383 / 20000);       // 14-bit, periode 20000 us
}

void setup()
{
  int p = PIN;
  if (p < 0 || p >= 48) return;
  ledcAttach(p, 50, 14);
  sa_cur[p]  = sa_clamp(TARGET, MIN_DEG, MAX_DEG);
  sa_last[p] = millis();
  sa_write(p, sa_cur[p]);
}

void loop()
{
  int p = PIN;
  OK = (bool)RUN;
  if (p < 0 || p >= 48) return;

  uint32_t now = millis();
  float dt = (now - sa_last[p]) / 1000.0f;
  sa_last[p] = now;

  float tgt = sa_clamp(TARGET, MIN_DEG, MAX_DEG);
  if (RUN) {
    float spd  = sa_clamp(SPEED, 5, 360);
    float step = spd * dt;
    float d    = tgt - sa_cur[p];
    if (fabsf(d) <= step) {
      sa_cur[p] = tgt;
      if (sa_mov[p]) { sa_mov[p] = false; sa_kick[p] = now + SA_KICK_MS; }
    } else {
      sa_cur[p] += (d > 0 ? step : -step);
      sa_dir[p] = (d > 0 ? 1 : -1);
      sa_mov[p] = true;
    }
  }
  float out = sa_cur[p];
  // Kick: sesaat melewati target agar servo (terutama base yang berat) lepas dari gesekan
  if (RUN && (int32_t)(sa_kick[p] - now) > 0 && sa_dir[p] != 0)
    out = (float)sa_clamp((int)(sa_cur[p] + sa_dir[p] * SA_KICK_DEG + 0.5f), MIN_DEG, MAX_DEG);
  sa_write(p, out);

  POS     = (int16_t)(sa_cur[p] + 0.5f);
  REACHED = RUN && fabsf(tgt - sa_cur[p]) < 0.5f;
}

END_FUNCTION_BLOCK