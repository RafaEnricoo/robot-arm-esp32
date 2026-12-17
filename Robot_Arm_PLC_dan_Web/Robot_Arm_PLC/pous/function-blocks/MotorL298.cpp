FUNCTION_BLOCK MotorL298
  VAR_INPUT
    RUN : BOOL;
    PIN_IN1 : INT;
    PIN_IN2 : INT;
    PIN_EN : INT;
    SPEED : INT;
    INVERT : BOOL;
    MIN_DUTY : INT;
  END_VAR
  VAR_OUTPUT
    OK : BOOL;
    ACTUAL : INT;
  END_VAR
// Motor DC conveyor lewat driver L298N.
// SPEED -100 (mundur) .. 0 (stop) .. 100 (maju). RUN = FALSE -> motor berhenti.
// Lepas jumper ENA di L298N, sambungkan ENA ke PIN_EN (PWM 1 kHz).
// MIN_DUTY = duty minimal (0..255) supaya motor mulai berputar.
// ENA di-jumper (tanpa kontrol kecepatan)? Isi PIN_EN = -1: motor jalan penuh, SPEED cuma arah + nyala/mati.

void setup()
{
  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  digitalWrite(PIN_IN1, LOW);
  digitalWrite(PIN_IN2, LOW);
  if (PIN_EN >= 0) {
    ledcAttach(PIN_EN, 1000, 8);
    ledcWrite(PIN_EN, 0);
  }
}

void loop()
{
  OK = (bool)RUN;
  int v = RUN ? (int)SPEED : 0;
  if (v > 100) v = 100;
  if (v < -100) v = -100;
  ACTUAL = (int16_t)v;

  if (v == 0) {
    digitalWrite(PIN_IN1, LOW);
    digitalWrite(PIN_IN2, LOW);
    if (PIN_EN >= 0) ledcWrite(PIN_EN, 0);
    return;
  }
  bool fwd = (v > 0) != (bool)INVERT;
  digitalWrite(PIN_IN1, fwd ? HIGH : LOW);
  digitalWrite(PIN_IN2, fwd ? LOW : HIGH);
  if (PIN_EN < 0) return;                 // ENA di-jumper: kecepatan penuh
  int mn = MIN_DUTY;
  int a  = v < 0 ? -v : v;
  ledcWrite(PIN_EN, mn + (255 - mn) * (a - 1) / 99);
}

END_FUNCTION_BLOCK