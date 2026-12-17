FUNCTION_BLOCK Pick7
  VAR_INPUT
    RUN : BOOL;
    K : INT;
    P0 : INT;
    P1 : INT;
    P2 : INT;
    P3 : INT;
    P4 : INT;
    P5 : INT;
    P6 : INT;
  END_VAR
  VAR_OUTPUT
    OK : BOOL;
    OUT : INT;
  END_VAR
// Multiplexer: OUT = P0..P6 sesuai nomor K (0..6). Dipakai memilih pose step mode AUTO.

void setup()
{
}

void loop()
{
  OK = (bool)RUN;
  if (!RUN) return;
  int k = K;
  int v;
  switch (k) {
    case 1:  v = P1; break;
    case 2:  v = P2; break;
    case 3:  v = P3; break;
    case 4:  v = P4; break;
    case 5:  v = P5; break;
    case 6:  v = P6; break;
    default: v = P0; break;
  }
  OUT = (int16_t)v;
}

END_FUNCTION_BLOCK