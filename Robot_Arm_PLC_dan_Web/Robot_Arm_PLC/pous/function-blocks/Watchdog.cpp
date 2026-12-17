FUNCTION_BLOCK Watchdog
  VAR_INPUT
    RUN : BOOL;
    HB : INT;
    TIMEOUT_MS : INT;
  END_VAR
  VAR_OUTPUT
    OK : BOOL;
    ALIVE : BOOL;
  END_VAR
// Pengawas koneksi web: server web menaikkan HB (heartbeat) tiap 1 detik.
// ALIVE = TRUE selama HB berubah dalam TIMEOUT_MS terakhir.
// Hanya boleh dipakai SATU instance (state disimpan statis).

static int      wd_prev   = -32768;
static uint32_t wd_change = 0;
static bool     wd_seen   = false;

void setup()
{
  ALIVE = false;
}

void loop()
{
  OK = (bool)RUN;
  int hb = HB;
  uint32_t now = millis();
  if (hb != wd_prev) {
    if (wd_prev != -32768) wd_seen = true;   // perubahan pertama setelah boot belum dihitung
    wd_prev = hb;
    wd_change = now;
  }
  ALIVE = RUN && wd_seen && (now - wd_change) < (uint32_t)(int)TIMEOUT_MS;
}

END_FUNCTION_BLOCK