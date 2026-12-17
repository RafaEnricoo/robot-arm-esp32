FUNCTION_BLOCK Sequencer
  VAR_INPUT
    RUN : BOOL;
    REACHED : BOOL;
    COUNT : INT;
    WAIT_MS : INT;
    LOOP : BOOL;
  END_VAR
  VAR_OUTPUT
    OK : BOOL;
    STEP : INT;
    CYCLES : INT;
    WAITING : BOOL;
    FINISHED : BOOL;
  END_VAR
// Pemutar program step mode AUTO (maksimal 7 step).
// Alur tiap step: pose dikirim -> tunggu semua servo REACHED -> tunggu WAIT_MS -> step berikutnya.
// Habis step terakhir: LOOP = TRUE ulang dari step 0, LOOP = FALSE -> FINISHED.
// Hanya boleh dipakai SATU instance (state disimpan statis).

static bool     sq_prevRun = false;
static bool     sq_fresh   = false;   // step baru dimulai, abaikan REACHED 1 scan
static uint32_t sq_t0      = 0;

void setup()
{
  STEP = 0; CYCLES = 0; WAITING = false; FINISHED = false;
}

void loop()
{
  bool run = RUN;
  OK = run;
  int n = COUNT;
  if (n > 7) n = 7;

  if (run && !sq_prevRun) {              // AUTO baru dimulai
    STEP = 0; CYCLES = 0; WAITING = false; FINISHED = (n <= 0); sq_fresh = true;
  }
  sq_prevRun = run;
  if (!run) { WAITING = false; FINISHED = false; return; }
  if (FINISHED) return;

  if (sq_fresh) { sq_fresh = false; return; }

  if (!WAITING) {
    if (REACHED) { WAITING = true; sq_t0 = millis(); }
    return;
  }
  int w = WAIT_MS;
  if (w < 0) w = 0;
  if (millis() - sq_t0 < (uint32_t)w) return;

  int next = STEP + 1;
  if (next >= n) {
    CYCLES = (int16_t)(CYCLES + 1);
    if (!LOOP) { FINISHED = true; WAITING = false; return; }
    next = 0;
  }
  STEP = (int16_t)next;
  WAITING = false;
  sq_fresh = true;
}

END_FUNCTION_BLOCK