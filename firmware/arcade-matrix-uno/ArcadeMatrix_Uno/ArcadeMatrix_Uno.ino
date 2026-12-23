/* =============================================================================
   ARCADE CABINET - MEMORY + X-O on an Arduino Uno
   16x16 LED screen (four 8x8 matrices, one MAX7219 each, daisy-chained),
   a 3x3 push-button matrix, a START button and a RESET button.
   The same games as the arcade cabinet on the STM32 game board.

   ------------------------------------------------------------------ PINS ---
     Screen        DIN -> 11 (chip 1, top-right)   CLK -> 13   CS -> 10
                   chip 1 DOUT -> chip 2 DIN -> chip 3 DIN -> chip 4 DIN
                   Power the chips from a separate 5 V supply (2 A or more),
                   its GND joined to the Uno's GND.
     Buttons       ROW wires (top, middle, bottom row of buttons) -> 2, 3, 4
                   COLUMN wires (left, middle, right column)       -> 5, 6, 7
                   Each button joins its row wire to its column wire.
                   No resistors needed (the Uno's pull-ups are used).
                   (For safety, a diode per button stops "ghost" presses when
                   three are held at once; not needed for normal play.)
     START         8 -> button -> GND
     RESET         9 -> button -> GND
     Car boost     optional: 1 (TX) -> HC-05 RXD. An 'A' is sent each time a
                   Memory round is solved (9600 baud).

   Button numbers (cell = row x 3 + column):
        0 1 2      top row
        3 4 5      middle row
        6 7 8      bottom row

   ------------------------------------------------------------------ PLAY ---
     Power-up      3 s test pattern: every 8x8 corner shows its chip number
                   with an arrow up (fix the chips[] table if it looks wrong).
     Then          a blinking "play" arrow: press START.
     MENU          middle-left (3) = Memory, middle-right (5) = X-O.
     RESET         back to the menu at any time (also: hold 0 + 2 together).
     MEMORY        a sweep, then 4 cells flash one by one: press them in the
                   same order. Right = tick (and a car boost), next round is
                   faster. Wrong = cross, back to the menu.
     X-O           two players, X first. A winning line (or the whole board on
                   a draw) blinks, then back to the menu.

   If the test pattern looks wrong, change chips[]:
     - number in the wrong corner: x0 / y0 = its real corner
       (x0: 0 left, 8 right; y0: 0 top, 8 bottom)
     - number written backwards: mirror = 1 first
     - arrow not pointing up: turn =
         mirror 0:  points right 1, down 2, left 3
         mirror 1:  points right 3, down 2, left 1
   ========================================================================== */

/* ---------------------------------------------------------------- pins --- */
const uint8_t PIN_DIN = 11, PIN_CLK = 13, PIN_CS = 10;
const uint8_t ROW_PIN[3] = { 2, 3, 4 };      /* top, middle, bottom row      */
const uint8_t COL_PIN[3] = { 5, 6, 7 };      /* left, middle, right column   */
const uint8_t PIN_START = 8;
const uint8_t PIN_RESET = 9;

/* ------------------------------------------------------------ settings --- */
const uint8_t  INTENSITY       = 5;         /* MAX7219 brightness 0..15     */
const uint16_t TEST_MS         = 3000;      /* power-up test; 0 = none      */
const bool     SEND_BOOST      = true;      /* 'A' on pin 1 when Memory solved */
const uint8_t  SEQ_LEN         = 4;         /* Memory: cells to remember    */
const uint16_t SWEEP_STEP_MS   = 50;        /* Memory: start-up sweep        */
const uint16_t ON_MS           = 500;       /* Memory: first round          */
const uint16_t GAP_MS          = 200;
const uint16_t MIN_ON_MS       = 120;       /* Memory: fastest              */
const uint16_t MIN_GAP_MS      = 50;
const uint16_t CONFIRM_MS      = 120;       /* a pressed cell lights this long */
const uint16_t RESULT_MS       = 1200;      /* tick / cross                 */
const uint16_t BLINK_MS        = 250;       /* X-O end blink                */
const uint16_t XO_HOLD_MS      = 700;
const uint8_t  DEBOUNCE        = 8;         /* steady for 8 scans (~24 ms)   */
const uint16_t EXIT_COMBO      = 0x005;     /* cells 0 + 2                  */

/* Where each MAX7219 sits, in chain order (chip 1 = wired to pin 11).
   x0: 0 left / 8 right, y0: 0 top / 8 bottom, turn: quarter turns clockwise,
   mirror: 1 = mirror image. */
const uint8_t CHIPS = 4;
struct Chip { uint8_t x0, y0, turn, mirror; };
const Chip chips[CHIPS] = {
  { 8, 0, 0, 0 },   /* chip 1: top-right    (wired to pin 11) */
  { 0, 0, 0, 0 },   /* chip 2: top-left     */
  { 8, 8, 0, 0 },   /* chip 3: bottom-right */
  { 0, 8, 0, 0 },   /* chip 4: bottom-left  */
};

/* --------------------------------------------------------------- state --- */
typedef uint16_t Frame[16];                  /* f[x] bit y = LED at column x, row y */
Frame frame;
uint8_t shown[CHIPS][8];
bool shownOk = false;
uint8_t ledMap[CHIPS][8][8];                 /* chip, digit, bit -> x | y << 4 */

uint8_t  btnCount[9], scanRow;
uint16_t held, pressed;                      /* bit n = cell n               */
uint8_t  startCount, resetCount;
bool     startHeld, resetHeld, startPressed, resetPressed;
unsigned long lastScan;

enum State { TEST, IDLE, MENU, SWEEP, MEM_NEXT, MEM_SHOW, MEM_INPUT, MEM_RESULT, XO_PLAY, XO_END };
enum Mark { EMPTY, MARK_X, MARK_O };
State state = TEST;
unsigned long since;
uint16_t onMs, gapMs;
uint8_t  seq[SEQ_LEN], entered;
bool     correct;
int8_t   lit = -1;
unsigned long litAt;
uint8_t  board[9], player, moves;
uint16_t endMask;
const uint8_t LINES[8][3] = { {0,1,2}, {3,4,5}, {6,7,8}, {0,3,6}, {1,4,7}, {2,5,8}, {0,4,8}, {2,4,6} };

/* declared up front, so the sketch builds in any Arduino version */
void sendAll(uint8_t reg, const uint8_t data[CHIPS]);
void sendSame(uint8_t reg, uint8_t value);
void buildMap();
void show(const Frame f);
void matrixInit();
void clearFrame(Frame f);
void px(Frame f, uint8_t x, uint8_t y);
void pic(Frame f, uint8_t x0, uint8_t y0, const uint8_t *rows, uint8_t w, uint8_t h, uint8_t scale);
void cellXY(uint8_t n, uint8_t &x, uint8_t &y);
void grid(Frame f);
void showCells(uint16_t mask);
void showBoard(uint16_t hide);
void showBig(const uint8_t p[8]);
void showTest();
void showIdle(unsigned long t);
void scanButtons();
uint16_t takePresses();
uint8_t lowestCell(uint16_t mask);
void go(State s);
void toMenu();
void newSequence();
uint16_t winningLine();

/* ============================================================== SCREEN === */

/* One register on all chips. The first 16 bits sent end up in the LAST
   chip, so chip 4 is sent first. */
void sendAll(uint8_t reg, const uint8_t data[CHIPS]) {
  digitalWrite(PIN_CS, LOW);
  for (int c = CHIPS - 1; c >= 0; c--) {
    shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, reg);
    shiftOut(PIN_DIN, PIN_CLK, MSBFIRST, data[c]);
  }
  digitalWrite(PIN_CS, HIGH);
}

void sendSame(uint8_t reg, uint8_t value) {
  uint8_t d[CHIPS];
  for (uint8_t c = 0; c < CHIPS; c++) d[c] = value;
  sendAll(reg, d);
}

/* LED bit b of digit register d+1 of chip c sits at (d, b) inside that 8x8,
   before the chip's turn and mirror. */
void buildMap() {
  for (uint8_t c = 0; c < CHIPS; c++)
    for (uint8_t d = 0; d < 8; d++)
      for (uint8_t b = 0; b < 8; b++) {
        uint8_t x = d, y = b;
        for (uint8_t t = 0; t < (chips[c].turn & 3); t++) { uint8_t nx = 7 - y; y = x; x = nx; }
        if (chips[c].mirror) x = 7 - x;
        ledMap[c][d][b] = (uint8_t)((chips[c].x0 + x) | ((chips[c].y0 + y) << 4));
      }
}

void show(const Frame f) {                     /* sends only the rows that changed */
  for (uint8_t d = 0; d < 8; d++) {
    uint8_t data[CHIPS];
    bool changed = !shownOk;
    for (uint8_t c = 0; c < CHIPS; c++) {
      uint8_t v = 0;
      for (uint8_t b = 0; b < 8; b++) {
        uint8_t xy = ledMap[c][d][b];
        if (f[xy & 15] & (1u << (xy >> 4))) v |= (1 << b);
      }
      data[c] = v;
      if (v != shown[c][d]) changed = true;
    }
    if (changed) {
      sendAll(d + 1, data);
      for (uint8_t c = 0; c < CHIPS; c++) shown[c][d] = data[c];
    }
  }
  shownOk = true;
}

void matrixInit() {
  buildMap();
  sendSame(0x0C, 0x00);                        /* shutdown while setting up */
  sendSame(0x09, 0x00);                        /* no digit decoding         */
  sendSame(0x0B, 0x07);                        /* scan all 8 rows           */
  sendSame(0x0A, INTENSITY);
  sendSame(0x0F, 0x00);                        /* display test off          */
  clearFrame(frame); shownOk = false; show(frame);
  sendSame(0x0C, 0x01);                        /* on                        */
}

/* -------------------------------------------------------------- drawing --- */
void clearFrame(Frame f) { for (uint8_t x = 0; x < 16; x++) f[x] = 0; }

void px(Frame f, uint8_t x, uint8_t y) { if (x < 16 && y < 16) f[x] |= (1u << y); }

/* small picture: rows top to bottom, bit (w-1) = leftmost LED */
void pic(Frame f, uint8_t x0, uint8_t y0, const uint8_t *rows, uint8_t w, uint8_t h, uint8_t scale) {
  for (uint8_t y = 0; y < h; y++)
    for (uint8_t x = 0; x < w; x++)
      if (rows[y] & (1 << (w - 1 - x)))
        for (uint8_t i = 0; i < scale; i++)
          for (uint8_t j = 0; j < scale; j++)
            px(f, x0 + x * scale + i, y0 + y * scale + j);
}

/* cell n (row n/3, column n%3): 4x4 LEDs at 1, 6, 11; grid lines at 5, 10 */
void cellXY(uint8_t n, uint8_t &x, uint8_t &y) { x = 1 + 5 * (n % 3); y = 1 + 5 * (n / 3); }

void grid(Frame f) {
  for (uint8_t i = 0; i < 16; i++) { px(f, 5, i); px(f, 10, i); px(f, i, 5); px(f, i, 10); }
}

const uint8_t FULL_PIC[4] = { 0xF, 0xF, 0xF, 0xF };
const uint8_t X_PIC[4]    = { 0x9, 0x6, 0x6, 0x9 };
const uint8_t O_PIC[4]    = { 0x6, 0x9, 0x9, 0x6 };
const uint8_t TICK_PIC[8]  = { 0x00, 0x01, 0x02, 0x04, 0x88, 0x50, 0x20, 0x00 };
const uint8_t CROSS_PIC[8] = { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 };
const uint8_t PLAY_PIC[8]  = { 0x40, 0x60, 0x70, 0x78, 0x78, 0x70, 0x60, 0x40 };   /* a "play" arrow */

void showCells(uint16_t mask) {               /* grid + lit cells */
  Frame f; clearFrame(f); grid(f);
  for (uint8_t n = 0; n < 9; n++)
    if (mask & (1u << n)) { uint8_t x, y; cellXY(n, x, y); pic(f, x, y, FULL_PIC, 4, 4, 1); }
  show(f);
}

void showBoard(uint16_t hide) {               /* grid + X and O */
  Frame f; clearFrame(f); grid(f);
  for (uint8_t n = 0; n < 9; n++) {
    if (hide & (1u << n)) continue;
    uint8_t x, y; cellXY(n, x, y);
    if (board[n] == MARK_X) pic(f, x, y, X_PIC, 4, 4, 1);
    if (board[n] == MARK_O) pic(f, x, y, O_PIC, 4, 4, 1);
  }
  show(f);
}

void showBig(const uint8_t p[8]) {            /* an 8x8 picture, twice as big */
  Frame f; clearFrame(f); pic(f, 0, 0, p, 8, 8, 2); show(f);
}

void showTest() {                             /* chip number + arrow in each corner */
  static const uint8_t digitPic[4][5] = {
    { 0x2, 0x6, 0x2, 0x2, 0x7 }, { 0x7, 0x1, 0x7, 0x4, 0x7 },
    { 0x7, 0x1, 0x7, 0x1, 0x7 }, { 0x5, 0x5, 0x7, 0x1, 0x1 } };
  static const uint8_t arrowPic[6] = { 0x2, 0x7, 0x2, 0x2, 0x2, 0x2 };
  Frame f; clearFrame(f);
  for (uint8_t c = 0; c < CHIPS; c++) {
    pic(f, chips[c].x0 + 1, chips[c].y0 + 2, digitPic[c], 3, 5, 1);
    pic(f, chips[c].x0 + 5, chips[c].y0 + 1, arrowPic, 3, 6, 1);
  }
  show(f);
}

void showIdle(unsigned long t) {              /* blinking play arrow: press START */
  Frame f; clearFrame(f);
  if ((t / 500) % 2 == 0) pic(f, 2, 0, PLAY_PIC, 8, 8, 2);
  show(f);
}

/* ============================================================= BUTTONS === */

/* Called every 1 ms: reads the row driven last time (it has settled), then
   drives the next row LOW. A full scan of all 9 buttons takes 3 ms. Each
   button must be steady for DEBOUNCE scans before it counts. START and RESET
   are read here too. */
void scanButtons() {
  for (uint8_t c = 0; c < 3; c++) {
    uint8_t cell = scanRow * 3 + c;
    uint16_t bit = 1u << cell;
    if (digitalRead(COL_PIN[c]) == LOW) { if (btnCount[cell] < DEBOUNCE) btnCount[cell]++; }
    else if (btnCount[cell]) btnCount[cell]--;
    if (btnCount[cell] == DEBOUNCE && !(held & bit)) { held |= bit; pressed |= bit; }
    else if (btnCount[cell] == 0) held &= ~bit;
  }
  pinMode(ROW_PIN[scanRow], INPUT);           /* release this row (high-Z) */
  scanRow = (scanRow + 1) % 3;
  pinMode(ROW_PIN[scanRow], OUTPUT);          /* drive the next row LOW    */
  digitalWrite(ROW_PIN[scanRow], LOW);

  /* START and RESET (to GND, with pull-ups) */
  bool s = digitalRead(PIN_START) == LOW, r = digitalRead(PIN_RESET) == LOW;
  if (s) { if (startCount < DEBOUNCE) startCount++; } else if (startCount) startCount--;
  if (r) { if (resetCount < DEBOUNCE) resetCount++; } else if (resetCount) resetCount--;
  if (startCount == DEBOUNCE && !startHeld) { startHeld = true; startPressed = true; }
  else if (startCount == 0) startHeld = false;
  if (resetCount == DEBOUNCE && !resetHeld) { resetHeld = true; resetPressed = true; }
  else if (resetCount == 0) resetHeld = false;
}

uint16_t takePresses() { uint16_t p = pressed; pressed = 0; return p; }

uint8_t lowestCell(uint16_t mask) { uint8_t n = 0; while (!(mask & 1)) { mask >>= 1; n++; } return n; }

/* =============================================================== GAMES === */

void go(State s) { state = s; since = millis(); }
void toMenu() { takePresses(); go(MENU); }

void newSequence() {                          /* 4 different random cells */
  uint8_t pool[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
  for (uint8_t i = 0; i < SEQ_LEN; i++) {
    uint8_t j = i + random(9 - i);
    uint8_t tmp = pool[i]; pool[i] = pool[j]; pool[j] = tmp;
    seq[i] = pool[i];
  }
}

uint16_t winningLine() {                      /* the 3 winning cells, or 0 */
  for (uint8_t i = 0; i < 8; i++) {
    uint8_t a = board[LINES[i][0]];
    if (a != EMPTY && a == board[LINES[i][1]] && a == board[LINES[i][2]])
      return (1u << LINES[i][0]) | (1u << LINES[i][1]) | (1u << LINES[i][2]);
  }
  return 0;
}

void setup() {
  pinMode(PIN_DIN, OUTPUT); pinMode(PIN_CLK, OUTPUT); pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH); digitalWrite(PIN_CLK, LOW);
  for (uint8_t i = 0; i < 3; i++) { pinMode(ROW_PIN[i], INPUT); pinMode(COL_PIN[i], INPUT_PULLUP); }
  pinMode(PIN_START, INPUT_PULLUP);
  pinMode(PIN_RESET, INPUT_PULLUP);
  pinMode(ROW_PIN[0], OUTPUT); digitalWrite(ROW_PIN[0], LOW);
  if (SEND_BOOST) Serial.begin(9600);         /* pin 1 -> HC-05 RXD (optional) */
  delay(100);                                 /* the chips power up */
  matrixInit();
  go(TEST_MS ? TEST : IDLE);
}

void loop() {
  unsigned long now = millis();
  if (now != lastScan) { lastScan = now; scanButtons(); }

  uint16_t press = takePresses();
  unsigned long t = now - since;

  /* RESET, or 0 + 2 held together: back to the menu */
  if (state > MENU && (resetPressed || (held & EXIT_COMBO) == EXIT_COMBO)) { resetPressed = false; toMenu(); return; }
  if (state == MENU) resetPressed = false;

  switch (state) {
  case TEST:
    showTest();
    if (t >= TEST_MS) { startPressed = false; go(IDLE); }
    break;

  case IDLE:                                  /* wait for START */
    showIdle(t);
    resetPressed = false;
    if (startPressed) { startPressed = false; toMenu(); }
    break;

  case MENU:
    showCells((1u << 3) | (1u << 5));
    startPressed = false;
    if (press & ((1u << 3) | (1u << 5))) randomSeed(micros());
    if (press & (1u << 3)) { onMs = ON_MS; gapMs = GAP_MS; go(SWEEP); }
    else if (press & (1u << 5)) {
      for (uint8_t n = 0; n < 9; n++) board[n] = EMPTY;
      player = MARK_X; moves = 0;
      go(XO_PLAY);
    }
    break;

  /* ---------------- MEMORY ---------------- */
  case SWEEP: {                               /* a 2x2 block across the screen */
    uint16_t step = t / SWEEP_STEP_MS;
    if (step >= 64) { go(MEM_NEXT); break; }
    Frame f; clearFrame(f);
    pic(f, (step % 8) * 2, (step / 8) * 2, FULL_PIC, 2, 2, 1);
    show(f);
    break; }

  case MEM_NEXT:                              /* empty grid, short pause */
    showCells(0);
    if (t >= gapMs && held == 0) { newSequence(); go(MEM_SHOW); }
    break;

  case MEM_SHOW: {                            /* cell on, gap, cell on, gap ... */
    uint16_t period = onMs + gapMs, i = t / period;
    if (i >= SEQ_LEN) { entered = 0; correct = true; lit = -1; takePresses(); go(MEM_INPUT); break; }
    showCells(t % period < onMs ? (1u << seq[i]) : 0);
    break; }

  case MEM_INPUT:                             /* the player repeats the cells */
    if (press && entered < SEQ_LEN) {
      uint8_t n = lowestCell(press);
      if (n != seq[entered]) correct = false;
      entered++;
      lit = n; litAt = now;
    }
    if (lit >= 0 && now - litAt >= CONFIRM_MS) lit = -1;
    showCells(lit >= 0 ? (1u << lit) : 0);
    if (entered == SEQ_LEN && lit < 0) {
      if (correct && SEND_BOOST) Serial.write('A');   /* one car boost */
      go(MEM_RESULT);
    }
    break;

  case MEM_RESULT:                            /* tick, then a faster round; or cross */
    showBig(correct ? TICK_PIC : CROSS_PIC);
    if (t < RESULT_MS) break;
    if (!correct) { toMenu(); break; }
    onMs  = onMs  / 2 > MIN_ON_MS  ? onMs  / 2 : MIN_ON_MS;
    gapMs = gapMs / 2 > MIN_GAP_MS ? gapMs / 2 : MIN_GAP_MS;
    go(MEM_NEXT);
    break;

  /* ---------------- X-O ---------------- */
  case XO_PLAY:
    if (press) {
      uint8_t n = lowestCell(press);
      if (board[n] == EMPTY) {
        board[n] = player; moves++;
        endMask = winningLine();
        if (!endMask && moves == 9) endMask = 0x1FF;      /* draw */
        if (endMask) go(XO_END);
        else player = (player == MARK_X) ? MARK_O : MARK_X;
      }
    }
    showBoard(0);
    break;

  case XO_END: {                              /* blink the line 4 times, then hold */
    uint16_t half = t / BLINK_MS;
    showBoard(half < 8 && !(half & 1) ? endMask : 0);
    if (t >= 8UL * BLINK_MS + XO_HOLD_MS) toMenu();
    break; }
  }
}
