/* ===========================================================================
 *  FOUR GAMES ON ONE BOARD  -  STM32F401CCU6 "Black Pill"
 *  This file (C) + Goalkeeper.s (the goalkeeper, in ARM assembly)
 *      1) Air hockey     2) Skee-ball     3) Arcade cabinet (Memory + X-O)
 *      4) Goalkeeper (servo keeper + IR break-beam across the goal)
 * ===========================================================================
 *  Keil: device STM32F401CCUx; Run-Time Environment: CMSIS > CORE and
 *  Device > Startup only. Source files: arcade_hub.c and Goalkeeper.s.
 *  Debug port = SW.
 *
 *  HOW THE FILE IS ORGANISED
 *  - CORE:      clock, 1 ms tick, pin set-up, switch debouncing.
 *  - BLUETOOTH: HC-05. The only part the games share: every game sends
 *               'A' (one car speed boost) for an achievement: a skee-ball
 *               hit, a won air-hockey match, a solved Memory round, a goal
 *               past the goalkeeper. Skee-ball, air hockey and the
 *               goalkeeper also send their scores to the web page.
 *  - One section per game, each with its own pins, settings, inputs and
 *    state machine. Names start with ah_ (air hockey), sk_ (skee-ball),
 *    ar_ (arcade) or gk_ (goalkeeper, in Goalkeeper.s), so the games never
 *    touch each other's data.
 *  - All inputs are read in the 1 ms SysTick interrupt, so a fast puck or
 *    ball is never missed. The main loop updates the games in turn and
 *    no game ever waits, so they all run at the same time, independently.
 *    (The longest step is an air hockey OLED refresh, about 25 ms; the
 *    skee-ball OLED is sent one strip at a time, about 7 ms each.)
 *
 *  PIN-OUT
 *  AIR HOCKEY
 *    PA1   START switch to GND (pull-up)
 *    PA2   RESET button to GND (pull-up)
 *    PB4   IR OUT, goal at Player 1's end -> Player 2 scores (pull-down)
 *    PB5   IR OUT, goal at Player 2's end -> Player 1 scores (pull-down)
 *    PB6   I2C1 SCL -> OLED SCL (SSD1306 128x64, address 0x3C)
 *    PB7   I2C1 SDA -> OLED SDA
 *    PB8   relay module IN (active-LOW; open-drain, 5 V tolerant)
 *  SKEE-BALL
 *    PA3   START switch to GND (pull-up)
 *    PA4   IR OUT, hole 10        PA5  IR OUT, hole 20        (pull-downs)
 *    PA6   IR OUT, hole 50        PA7  IR OUT, both 100 holes (one beam)
 *    PA9   USART1 TX -> HC-05 RXD (also used by the Memory game)
 *    PA0   skee-ball OLED SCL  \  second SSD1306 128x64 (address 0x3C), on its
 *    PC15  skee-ball OLED SDA  /   own two wires (software I2C). VCC -> 3.3 V.
 *          (PC15 is also wired to the board's 32 kHz crystal. With the LSE
 *          oscillator off, as here, it works as a slow, low-drive GPIO,
 *          which is enough for bit-banged I2C.)
 *  ARCADE CABINET
 *    PB0   MAX7219 DIN (chip 1)   PB1  CS    PB10  CLK   (16x16 screen: four
 *          8x8 matrices with one MAX7219 each, daisy-chained DOUT -> DIN)
 *    PA8, PA10, PA15  button rows 0..2    (scan outputs, open-drain)
 *    PB3, PB9,  PB15  button columns 0..2 (inputs, pull-up)
 *  GOALKEEPER
 *    PB13  servo signal (TIM1 PWM, 50 Hz)
 *    PB14  IR OUT, beam across the whole goal behind the keeper (pull-down)
 *    PC13  the board's own blue LED: lit for the 8 s after a goal, while no
 *          new goal is accepted
 *  FREE: PB12. Don't press the board's KEY button (it is on PA0).
 *  RESERVED: PA13/PA14 (SWD), PB2 (BOOT1), PC14 (crystal), PA11/PA12 (USB).
 *
 *  IR modules = FC-51 boards with their two LEDs moved onto wires to face
 *  each other (break-beam): OUT is HIGH while something blocks the beam.
 *  An unplugged module reads "clear" thanks to the pull-downs.
 * ========================================================================= */
#if !defined(STM32F401xC) && !defined(STM32F401xE)
#define STM32F401xC
#endif
#include "stm32f4xx.h"
#include <stdint.h>

/* ============================ SHARED SETTINGS ============================== */
#define IR_BLOCKED_LEVEL   1u     /* IR module OUT while the beam is blocked      */
#define DEBOUNCE_MS        20u    /* a switch must settle this long               */
#define LONG_PRESS_MS      2000u  /* air hockey RESET held this long = stop       */
#define STEP_MS            800u   /* air hockey 3-2-1-GO countdown step           */
#define BT_BAUD            9600u  /* HC-05 factory data speed                     */
#define BOOST_CHAR         'A'    /* sent for every achievement                   */

/* =============================================================================
 *                                   CORE
 * ========================================================================== */
volatile uint32_t ms;                       /* milliseconds since power-up
                                               (also used by Goalkeeper.s)       */

/* 25 MHz crystal / 25 * 336 / 4 = 84 MHz. APB1 = 42 MHz (I2C1), APB2 = 84 MHz. */
static void clock_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_PWREN;
    PWR->CR = (PWR->CR & ~PWR_CR_VOS) | PWR_CR_VOS_1;          /* scale 2 for 84 MHz */
    FLASH->ACR = FLASH_ACR_LATENCY_2WS | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    RCC->CR |= RCC_CR_HSEON;
    while (!(RCC->CR & RCC_CR_HSERDY)) { }
    RCC->PLLCFGR = (25u << RCC_PLLCFGR_PLLM_Pos) | (336u << RCC_PLLCFGR_PLLN_Pos)
                 | (1u << RCC_PLLCFGR_PLLP_Pos) | (7u << RCC_PLLCFGR_PLLQ_Pos)
                 | RCC_PLLCFGR_PLLSRC;
    RCC->CFGR = RCC_CFGR_PPRE1_DIV2;
    RCC->CR |= RCC_CR_PLLON;
    while (!(RCC->CR & RCC_CR_PLLRDY)) { }
    RCC->CFGR |= RCC_CFGR_SW_PLL;
    while ((RCC->CFGR & RCC_CFGR_SWS) != RCC_CFGR_SWS_PLL) { }
    SystemCoreClock = 84000000u;
}

static void delay_ms(uint32_t d) { uint32_t t0 = ms; while (ms - t0 < d) { } }
static void wait_us(uint32_t us) { for (volatile uint32_t i = 0; i < us * 12u; i++) { } }  /* rough */

/* mode: 0 input, 1 output, 2 alternate function. pull: 0 none, 1 up, 2 down.
 * od: 1 = open-drain output. af: alternate function number (AF4 I2C1, AF7 USART1). */
static void pin_setup(GPIO_TypeDef *g, uint32_t pin, uint32_t mode, uint32_t pull,
                      uint32_t od, uint32_t af)
{
    g->OTYPER = (g->OTYPER & ~(1u << pin)) | (od << pin);
    g->PUPDR  = (g->PUPDR  & ~(3u << pin * 2)) | (pull << pin * 2);
    g->AFR[pin / 8] = (g->AFR[pin / 8] & ~(0xFu << (pin % 8) * 4)) | (af << (pin % 8) * 4);
    g->MODER  = (g->MODER  & ~(3u << pin * 2)) | (mode << pin * 2);
}

#define READ(g, pin)       (((g)->IDR >> (pin)) & 1u)
#define WRITE(g, pin, hi)  ((g)->BSRR = (hi) ? (1u << (pin)) : (1u << ((pin) + 16u)))

/* Debounced switch, updated every 1 ms by the interrupt. A counter climbs
 * while the pin reads "pressed" and falls while it reads "released"; the
 * switch only changes at the top or bottom, so electrical noise from the
 * relay or fan can neither flip it nor hide a real change.                  */
typedef struct {
    uint8_t  on;                            /* debounced: 1 = pressed / ON     */
    uint8_t  count;                         /* 0 .. DEBOUNCE_MS                */
    uint16_t held;                          /* ms held down                    */
    volatile uint8_t pressed, released, long_press;   /* events for main loop */
} switch_t;

static void switch_tick(switch_t *s, uint8_t active)
{
    if (active) { if (s->count < DEBOUNCE_MS) s->count++; }
    else if (s->count) s->count--;

    if (!s->on && s->count == DEBOUNCE_MS) { s->on = 1; s->pressed = 1; s->held = 0; }
    else if (s->on && s->count == 0)       { s->on = 0; s->released = 1; }

    if (s->on && s->held < 0xFFFF && ++s->held == LONG_PRESS_MS) s->long_press = 1;
}

/* Read an event flag set by the interrupt and clear it (1 = it happened). */
static uint8_t take(volatile uint8_t *flag)
{
    __disable_irq(); uint8_t f = *flag; *flag = 0; __enable_irq();
    return f;
}

/* =============================================================================
 *                       BLUETOOTH (HC-05 on PA9)
 *  USART1 transmit only, 9600 8N1 (HC-05 factory setting). The RC-car web
 *  page connects to this module and reads two kinds of data:
 *    A                                   one speed boost for the car,
 *                                        whichever game sent it
 *    #S,state,score,points,left,total,best\n   skee-ball, after every ball,
 *                                        every change and once a second
 *    #H,state,p1,p2\n                    air hockey, after every change and
 *                                        every 2 seconds
 *    #G,state,goals[,left]\n             goalkeeper (Goalkeeper.s), after every
 *                                        goal; state P playing, W timeout
 *  The score lines never contain an A or a B, so they can never be mistaken
 *  for a boost. Everything goes through a send queue that the USART1
 *  interrupt empties in the background, so no game ever waits for Bluetooth.
 * ========================================================================== */
#define BT_QUEUE_SIZE 256u                  /* bytes; must be a power of 2       */
static volatile uint8_t  bt_queue[BT_QUEUE_SIZE];
static volatile uint32_t bt_head, bt_tail;  /* written by main / by the interrupt */

static void bt_init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    pin_setup(GPIOA, 9, 2, 0, 0, 7);                          /* PA9 = USART1 TX   */
    USART1->BRR = (84000000u + BT_BAUD / 2) / BT_BAUD;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE;
    NVIC_EnableIRQ(USART1_IRQn);
}

/* Sends the next queued byte each time the USART is ready for one. */
void USART1_IRQHandler(void)
{
    if ((USART1->CR1 & USART_CR1_TXEIE) && (USART1->SR & USART_SR_TXE)) {
        if (bt_tail != bt_head) USART1->DR = bt_queue[bt_tail++ % BT_QUEUE_SIZE];
        else                    USART1->CR1 &= ~USART_CR1_TXEIE;   /* queue empty */
    }
}

/* Queue text for sending, all of it or nothing (if the queue is full, which
 * only happens with no HC-05 attached). Never waits. Main loop only.       */
uint32_t bt_send_text(const char *s)           /* also used by Goalkeeper.s */
{
    uint32_t n = 0;
    while (s[n]) n++;
    if (BT_QUEUE_SIZE - (bt_head - bt_tail) < n) return 0;
    for (uint32_t i = 0; i < n; i++) bt_queue[(bt_head + i) % BT_QUEUE_SIZE] = (uint8_t)s[i];
    bt_head += n;                                             /* now visible       */
    __disable_irq(); USART1->CR1 |= USART_CR1_TXEIE; __enable_irq();
    return 1;
}

void bt_send_boost(void)                        /* also used by Goalkeeper.s */
{
    static const char boost[2] = { BOOST_CHAR, 0 };
    bt_send_text(boost);
}

/* Write `v` in decimal at `d`, return the end. For the score lines. */
char *bt_num(char *d, uint32_t v)               /* also used by Goalkeeper.s */
{
    char tmp[10];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *d++ = tmp[--n];
    return d;
}

/* =============================================================================
 *                              1) AIR HOCKEY
 *  START on -> fan on -> 3-2-1-GO. Puck through a goal beam for 3 ms = goal
 *  for the other player. After a goal, 10 s pause to take the puck out.
 *  First to 7 wins; the fan stops 3 s later. RESET short = new match,
 *  RESET held 2 s or START off = stop. The OLED lies flat between the
 *  players: each half is drawn turned towards its own player.
 * ========================================================================== */
#define AH_WIN_SCORE        7u
#define AH_BOOST_ON_WIN     1u      /* 1 = winning a match is one car boost ('A') */
#define AH_GOAL_MIN_MS      3u      /* beam blocked this long = goal            */
#define AH_GOAL_PAUSE_MS    10000u  /* pause after a goal                       */
#define AH_FAN_OFF_DELAY_MS 3000u   /* fan runs on after game over              */
#define AH_OLED_ADDR        0x3Cu   /* some displays use 0x3D                   */
#define AH_RELAY_PIN        8u      /* PB8                                      */

static const uint8_t ah_ir_pin[2] = { 4, 5 };   /* PB4 = Player 1's goal, PB5 = Player 2's */
static switch_t ah_start, ah_reset;             /* PA1, PA2                    */
static uint16_t ah_block_ms[2];
static volatile uint8_t ah_armed;               /* 1 = goals are counted       */
static volatile int8_t  ah_goal_at = -1;        /* goal that was hit           */

static void ah_tick(void)                        /* every 1 ms (interrupt)     */
{
    for (int i = 0; i < 2; i++) {
        if (READ(GPIOB, ah_ir_pin[i]) != IR_BLOCKED_LEVEL) ah_block_ms[i] = 0;
        else if (ah_block_ms[i] < 0xFFFF)                  ah_block_ms[i]++;
        if (ah_armed && ah_block_ms[i] >= AH_GOAL_MIN_MS) { ah_armed = 0; ah_goal_at = (int8_t)i; }
    }
    switch_tick(&ah_start, READ(GPIOA, 1) == 0);
    switch_tick(&ah_reset, READ(GPIOA, 2) == 0);
}

static void ah_arm_goals(uint8_t on) { __disable_irq(); ah_armed = on; ah_goal_at = -1; __enable_irq(); }

/* Relay module is active-LOW: pull IN LOW = fan on. For "off" the pin lets
 * go and the module's own pull-up takes IN to 5 V (a 3.3 V HIGH would not
 * switch it fully off), hence open-drain on a 5 V tolerant pin.            */
static void ah_fan(uint8_t on) { WRITE(GPIOB, AH_RELAY_PIN, !on); }

/* ---- OLED over I2C1 at 400 kHz. Every wait gives up after 5 ms, so a
 *      missing or loose display never freezes anything; it is set up again
 *      once a second until it answers.                                    ---- */
static uint8_t ah_fb[8][128];                   /* frame buffer, 8 pages       */
static uint8_t ah_oled_ok;

static void ah_i2c_init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;
    I2C1->CR1 = I2C_CR1_SWRST;                  /* clear any stuck state       */
    I2C1->CR1 = 0;
    pin_setup(GPIOB, 6, 2, 1, 1, 4);            /* PB6 = SCL, open-drain       */
    pin_setup(GPIOB, 7, 2, 1, 1, 4);            /* PB7 = SDA, open-drain       */
    I2C1->CR2   = 42u;                          /* APB1 clock in MHz           */
    I2C1->CCR   = I2C_CCR_FS | 35u;             /* 42 MHz / (3 * 35) = 400 kHz */
    I2C1->TRISE = 13u;
    I2C1->CR1   = I2C_CR1_PE;
}

static int ah_i2c_wait(uint32_t flag)           /* 0 = ok, -1 = failed         */
{
    uint32_t t0 = ms;
    while (!(I2C1->SR1 & flag))
        if ((I2C1->SR1 & I2C_SR1_AF) || ms - t0 > 5u) return -1;
    return 0;
}

/* START, address, control byte (0x00 commands / 0x40 pixels), data, STOP. */
static int ah_i2c_write(uint8_t ctrl, const uint8_t *d, uint32_t n)
{
    int err = -1;
    I2C1->CR1 |= I2C_CR1_START;
    if (ah_i2c_wait(I2C_SR1_SB)) goto done;
    I2C1->DR = AH_OLED_ADDR << 1;
    if (ah_i2c_wait(I2C_SR1_ADDR)) goto done;
    (void)I2C1->SR2;
    I2C1->DR = ctrl;
    for (uint32_t i = 0; i < n; i++) {
        if (ah_i2c_wait(I2C_SR1_TXE)) goto done;
        I2C1->DR = d[i];
    }
    err = ah_i2c_wait(I2C_SR1_BTF);
done:
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->SR1 &= ~I2C_SR1_AF;
    return err;
}

static void ah_oled_init(void)
{
    static const uint8_t cmd[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
        0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF };
    ah_oled_ok = (ah_i2c_write(0x00, cmd, sizeof cmd) == 0);
}

static void ah_oled_flush(void)
{
    static const uint8_t window[] = { 0x21, 0, 127, 0x22, 0, 7 };   /* whole screen */
    if (ah_oled_ok && (ah_i2c_write(0x00, window, 6) || ah_i2c_write(0x40, &ah_fb[0][0], 1024)))
        ah_oled_ok = 0;
}

static void ah_pixel(int x, int y)
{
    if (x >= 0 && x < 128 && y >= 0 && y < 64) ah_fb[y >> 3][x] |= (uint8_t)(1u << (y & 7));
}

/* 5x7 font: space ! - + 0-9 A-Z (one byte per column, bit 0 = top).
 * Both OLEDs use it. */
static const uint8_t font_digits[10][5] = {
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E}};
static const uint8_t font_letters[26][5] = {
    {0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},
    {0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x01,0x01},{0x3E,0x41,0x41,0x51,0x32},{0x7F,0x08,0x08,0x08,0x7F},
    {0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x04,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},{0x7F,0x09,0x09,0x09,0x06},
    {0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},
    {0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x7F,0x20,0x18,0x20,0x7F},{0x63,0x14,0x08,0x14,0x63},
    {0x03,0x04,0x78,0x04,0x03},{0x61,0x51,0x49,0x45,0x43}};

static uint8_t ah_glyph_col(char c, int col)
{
    if (c >= '0' && c <= '9') return font_digits[c - '0'][col];
    if (c >= 'A' && c <= 'Z') return font_letters[c - 'A'][col];
    if (c == '!') return col == 2 ? 0x5F : 0x00;
    if (c == '+') return col == 2 ? 0x3E : 0x08;
    return c == '-' ? 0x08 : 0x00;
}

/* Draw text at `size` (1..5) centred in player p's half, `down` pixels below
 * the centre as that player sees it. Left half faces Player 1, right half
 * Player 2; each is the screen turned 90 degrees towards its player.       */
static void ah_text(uint32_t p, const char *s, int size, int down)
{
    int n = 0;
    while (s[n]) n++;
    int len = n * 6 * size - size, h = 7 * size;
    int x0 = p ? 96 + down - (h - 1) / 2 : 31 - down + (h - 1) / 2;
    int y0 = p ? 32 + (len - 1) / 2      : 32 - (len - 1) / 2;

    for (int k = 0; k < n; k++)
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (ah_glyph_col(s[k], col) & (1u << row))
                    for (int i = 0; i < size; i++)
                        for (int j = 0; j < size; j++) {
                            int u = k * 6 * size + col * size + i;     /* along the text */
                            int v = row * size + j;                    /* down a letter  */
                            if (p) ah_pixel(x0 + v, y0 - u);
                            else   ah_pixel(x0 - v, y0 + u);
                        }
}

enum { AH_IDLE, AH_COUNTDOWN, AH_PLAYING, AH_GOAL, AH_GAME_OVER };
static uint32_t ah_state = AH_IDLE, ah_since, ah_last_draw;
static uint8_t  ah_score[2];                    /* [0] Player 1, [1] Player 2  */
static int8_t   ah_scorer = -1;
static uint8_t  ah_redraw = 1;
static uint32_t ah_reported_at;

/* "#H,state,p1,p2" to the web page. state: I idle, C countdown, P playing,
 * G goal pause, O game over (same order as the AH_ states).               */
static void ah_report(void)
{
    static const char code[5] = { 'I', 'C', 'P', 'G', 'O' };
    char line[24], *p = line;
    *p++ = '#'; *p++ = 'H'; *p++ = ','; *p++ = code[ah_state]; *p++ = ',';
    p = bt_num(p, ah_score[0]); *p++ = ',';
    p = bt_num(p, ah_score[1]); *p++ = '\n'; *p = 0;
    if (bt_send_text(line)) ah_reported_at = ms;
}

static void ah_go(uint32_t s) { ah_state = s; ah_since = ms; ah_redraw = 1; ah_report(); }
static void ah_new_match(void) { ah_score[0] = ah_score[1] = 0; ah_arm_goals(0); ah_fan(1); ah_go(AH_COUNTDOWN); }
static void ah_stop(void)      { ah_arm_goals(0); ah_fan(0); ah_go(AH_IDLE); }

static void ah_draw(void)
{
    uint32_t t = ms - ah_since;
    for (uint32_t i = 0; i < sizeof ah_fb; i++) (&ah_fb[0][0])[i] = 0;

    for (uint32_t p = 0; p < 2; p++) {
        char sc[4] = { (char)('0' + ah_score[p]), '-', (char)('0' + ah_score[1 - p]), 0 };  /* own first */
        switch (ah_state) {
        case AH_IDLE:
            ah_text(p, "AIR", 2, -16);
            ah_text(p, "HOCKEY", 1, 0);
            if ((ms / 500u) & 1u) ah_text(p, "HIT START", 1, 18);
            break;
        case AH_COUNTDOWN: {
            uint32_t k = t / STEP_MS;
            ah_text(p, k == 0 ? "3" : k == 1 ? "2" : k == 2 ? "1" : "GO", 5, 0);
            break; }
        case AH_PLAYING:
            ah_text(p, sc, 3, 0);
            break;
        case AH_GOAL: {
            uint32_t left = (AH_GOAL_PAUSE_MS - t + 999u) / 1000u;            /* seconds */
            char sl[3] = { (char)(left >= 10u ? '0' + left / 10u : ' '), (char)('0' + left % 10u), 0 };
            ah_text(p, (int8_t)p == ah_scorer ? "GOAL!" : "OUCH", 2, -16);
            ah_text(p, sc, 2, 4);
            ah_text(p, sl, 1, 22);
            break; }
        default:                                                             /* GAME_OVER */
            ah_text(p, ah_score[p] > ah_score[1 - p] ? "WIN!" : "LOSE", 2, -14);
            ah_text(p, sc, 2, 8);
            break;
        }
    }
    for (int y = 0; y < 64; y += 2) { ah_pixel(63, y); ah_pixel(64, y); }    /* divider */
    ah_oled_flush();
}

static void ah_update(void)
{
    uint8_t s_on   = take(&ah_start.pressed);
    uint8_t s_off  = take(&ah_start.released);
    uint8_t r_up   = take(&ah_reset.released) && ah_reset.held < LONG_PRESS_MS;
    uint8_t r_long = take(&ah_reset.long_press);

    if (s_on) ah_new_match();                                   /* START switched on  */
    if (s_off && ah_state != AH_IDLE) ah_stop();                /* START switched off */
    if (r_long && ah_state != AH_IDLE) ah_stop();
    else if (r_up && ah_start.on) ah_new_match();

    uint32_t t = ms - ah_since;             /* read after the buttons: new match = 0 */
    switch (ah_state) {
    case AH_COUNTDOWN:
        if (t / STEP_MS >= 4u) { ah_arm_goals(1); ah_go(AH_PLAYING); }
        else if (t / STEP_MS != (ah_last_draw - ah_since) / STEP_MS) ah_redraw = 1;
        break;
    case AH_PLAYING:
        if (ah_goal_at >= 0) {
            uint32_t scorer = 1u - (uint32_t)ah_goal_at;        /* P1's goal -> P2 scores */
            ah_score[scorer]++;
            ah_scorer = (int8_t)scorer;
            ah_arm_goals(0);
            if (ah_score[scorer] >= AH_WIN_SCORE) {
                ah_go(AH_GAME_OVER);
                if (AH_BOOST_ON_WIN) bt_send_boost();           /* match won: 'A' to the car page */
            } else {
                ah_go(AH_GOAL);
            }
        }
        break;
    case AH_GOAL:                           /* sensors ignored while the puck is fetched */
        if (t >= AH_GOAL_PAUSE_MS) { ah_arm_goals(1); ah_go(AH_PLAYING); }
        else if (t / 1000u != (ah_last_draw - ah_since) / 1000u) ah_redraw = 1;
        break;
    case AH_GAME_OVER:
        if (t > AH_FAN_OFF_DELAY_MS) ah_fan(0);
        if (ms - ah_last_draw > 500u) ah_redraw = 1;
        break;
    default:                                /* IDLE: blink "HIT START"               */
        if (ms - ah_last_draw > 500u) ah_redraw = 1;
        break;
    }

    static uint32_t last_retry;             /* display lost: try again once a second */
    if (!ah_oled_ok && ms - last_retry > 1000u) {
        last_retry = ms;
        ah_i2c_init();
        ah_oled_init();
        ah_redraw = 1;
    }
    if (ms - ah_reported_at >= 2000u) ah_report();     /* for a page that just connected */
    if (ah_redraw) { ah_redraw = 0; ah_last_draw = ms; ah_draw(); }
}

static void ah_init(void)
{
    pin_setup(GPIOA, 1, 0, 1, 0, 0);                    /* START, pull-up          */
    pin_setup(GPIOA, 2, 0, 1, 0, 0);                    /* RESET, pull-up          */
    pin_setup(GPIOB, 4, 0, 2, 0, 0);                    /* IR goals, pull-down     */
    pin_setup(GPIOB, 5, 0, 2, 0, 0);
    ah_fan(0);                                          /* relay off ...           */
    pin_setup(GPIOB, AH_RELAY_PIN, 1, 0, 1, 0);         /* ... before it is output */
    ah_i2c_init();
}

/* =============================================================================
 *                              2) SKEE-BALL
 *  START on -> balls count: each ball through a hole adds its points
 *  (10, 20, 50, 100, the same as the web page) and sends 'A' (one car
 *  boost). START off = stop. The skee-ball OLED shows "HIT START" while
 *  START is off, then the score, "+50" for each ball, and the best score
 *  since power-up. The web page's Skee-ball window times its own games, so
 *  the board has no time limit (SK_GAME_TIME_S = 0).
 * ========================================================================== */
#define SK_GAME_TIME_S      0u      /* 0 = no limit: the web page times the game */
#define SK_BALL_MIN_MS      2u      /* beam blocked this long = a ball          */
#define SK_BALL_LOCKOUT_MS  300u    /* a hole ignores balls this long after one */
#define SK_HOLES            4u

/* Holes: input pin on GPIOA and points. The last sensor covers both 100 holes. */
static const uint8_t sk_hole_pin[SK_HOLES]    = {  4,  5,  6,   7 };
static const uint8_t sk_hole_points[SK_HOLES] = { 10, 20, 50, 100 };

static const uint32_t sk_time_ms = SK_GAME_TIME_S * 1000u;   /* 0 = no limit */
static switch_t sk_start;                        /* PA3                         */
static uint16_t sk_block_ms[SK_HOLES], sk_lock_ms[SK_HOLES];
static volatile uint8_t sk_hits[SK_HOLES];       /* balls counted, not scored  */
static volatile uint8_t sk_counting;             /* 1 = balls count (playing)  */

/* A ball is counted once its beam has been blocked for SK_BALL_MIN_MS; the
 * beam must clear before the hole counts again, plus a lockout for bounces. */
static void sk_tick(void)                         /* every 1 ms (interrupt)     */
{
    for (uint32_t i = 0; i < SK_HOLES; i++) {
        if (sk_lock_ms[i]) sk_lock_ms[i]--;
        if (READ(GPIOA, sk_hole_pin[i]) != IR_BLOCKED_LEVEL) sk_block_ms[i] = 0;
        else if (sk_block_ms[i] < 0xFFFF)                    sk_block_ms[i]++;
        if (sk_block_ms[i] == SK_BALL_MIN_MS && sk_lock_ms[i] == 0) {
            sk_lock_ms[i] = SK_BALL_LOCKOUT_MS;
            if (sk_counting && sk_hits[i] < 255) sk_hits[i]++;
        }
    }
    switch_tick(&sk_start, READ(GPIOA, 3) == 0);
}

enum { SK_IDLE, SK_PLAYING, SK_GAME_OVER };
static uint32_t sk_state = SK_IDLE, sk_since, sk_score, sk_best;
static uint32_t sk_reported_at;
static uint32_t sk_best_before;                  /* best when this game began   */
static uint32_t sk_last_points, sk_points_at;    /* "+50" shown for a moment    */
static uint8_t  sk_redraw = 1;

/* ---- Skee-ball OLED: SSD1306 on its own two wires, PA0 = SCL, PC15 = SDA,
 *      driven by software (the chip's I2C pins are all in use). Both pins are
 *      open-drain with pull-ups, like real I2C. The picture is sent one
 *      8-pixel strip (page) per main-loop turn, so no game ever waits long.
 *      A missing display is noticed (no ACK) and set up again every second;
 *      every 2 s its settings and picture are sent again, so a display that
 *      was unplugged and plugged back in lights up by itself.              */
#define SK_OLED_ADDR        0x3Cu
#define SK_POINTS_SHOW_MS   1200u   /* "+50" stays this long after a ball       */
#define SK_SCL              0u      /* PA0  */
#define SK_SDA              15u     /* PC15 */

static uint8_t sk_fb[8][128];
static uint8_t sk_oled_ok;
static int8_t  sk_page = -1;                     /* strip being sent, -1 = none */

static void sk_i2c_wait(void)                    /* about 2-3 us (TIM5 = 1 us)  */
{
    uint32_t t0 = TIM5->CNT;
    while (TIM5->CNT - t0 < 3u) { }
}
#define SK_SCL_HI() WRITE(GPIOA, SK_SCL, 1)
#define SK_SCL_LO() WRITE(GPIOA, SK_SCL, 0)
#define SK_SDA_HI() WRITE(GPIOC, SK_SDA, 1)
#define SK_SDA_LO() WRITE(GPIOC, SK_SDA, 0)

static void sk_i2c_start(void)
{
    SK_SDA_HI(); SK_SCL_HI(); sk_i2c_wait();
    SK_SDA_LO(); sk_i2c_wait();
    SK_SCL_LO(); sk_i2c_wait();
}
static void sk_i2c_stop(void)
{
    SK_SDA_LO(); sk_i2c_wait();
    SK_SCL_HI(); sk_i2c_wait();
    SK_SDA_HI(); sk_i2c_wait();
}
static int sk_i2c_byte(uint8_t b)                /* 0 = the display answered    */
{
    for (uint32_t i = 0; i < 8u; i++, b <<= 1) {
        if (b & 0x80u) SK_SDA_HI(); else SK_SDA_LO();
        sk_i2c_wait();
        SK_SCL_HI(); sk_i2c_wait();
        SK_SCL_LO();
    }
    SK_SDA_HI();                                 /* let go: the display pulls low */
    sk_i2c_wait();
    SK_SCL_HI(); sk_i2c_wait();
    int nack = (int)READ(GPIOC, SK_SDA);
    SK_SCL_LO(); sk_i2c_wait();
    return nack;
}
/* START, address, control byte (0x00 commands / 0x40 pixels), data, STOP. */
static int sk_i2c_write(uint8_t ctrl, const uint8_t *d, uint32_t n)
{
    sk_i2c_start();
    int err = sk_i2c_byte(SK_OLED_ADDR << 1) || sk_i2c_byte(ctrl);
    for (uint32_t i = 0; i < n && !err; i++) err = sk_i2c_byte(d[i]);
    sk_i2c_stop();
    return err ? -1 : 0;
}

static void sk_oled_init(void)
{
    static const uint8_t cmd[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x00,
        0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF };
    sk_oled_ok = (sk_i2c_write(0x00, cmd, sizeof cmd) == 0);
    sk_page = -1;
    sk_redraw = 1;
}

static void sk_oled_send_page(void)              /* one strip of 128 x 8 pixels */
{
    const uint8_t window[] = { 0x21, 0, 127, 0x22, (uint8_t)sk_page, (uint8_t)sk_page };
    if (sk_i2c_write(0x00, window, 6) || sk_i2c_write(0x40, sk_fb[sk_page], 128)) {
        sk_oled_ok = 0;
        sk_page = -1;
        return;
    }
    if (++sk_page == 8) sk_page = -1;            /* whole picture sent          */
}

static void sk_pixel(int x, int y)
{
    if (x >= 0 && x < 128 && y >= 0 && y < 64) sk_fb[y >> 3][x] |= (uint8_t)(1u << (y & 7));
}

/* Text at `size` (1..4), centred across the screen, top edge at y. */
static void sk_text(const char *s, int size, int y)
{
    int n = 0;
    while (s[n]) n++;
    int x0 = (128 - (n * 6 * size - size)) / 2;
    for (int k = 0; k < n; k++)
        for (int col = 0; col < 5; col++)
            for (int row = 0; row < 7; row++)
                if (ah_glyph_col(s[k], col) & (1u << row))
                    for (int i = 0; i < size; i++)
                        for (int j = 0; j < size; j++)
                            sk_pixel(x0 + (k * 6 + col) * size + i, y + row * size + j);
}

static void sk_number_text(char *d, const char *label, uint32_t v)   /* "BEST 350" */
{
    while (*label) *d++ = *label++;
    *bt_num(d, v) = 0;
}

static void sk_draw(void)
{
    char line[20];
    for (uint32_t i = 0; i < sizeof sk_fb; i++) (&sk_fb[0][0])[i] = 0;
    if (sk_state == SK_PLAYING) {
        if (sk_last_points && ms - sk_points_at < SK_POINTS_SHOW_MS) {
            line[0] = '+'; *bt_num(line + 1, sk_last_points) = 0;
            sk_text(line, 2, 0);                                   /* "+50"      */
        } else {
            sk_text("SCORE", 1, 3);
        }
        *bt_num(line, sk_score) = 0;
        int digits = 0;
        while (line[digits]) digits++;
        sk_text(line, digits <= 5 ? 4 : 3, digits <= 5 ? 20 : 24); /* big score  */
        if (sk_score > sk_best_before && sk_best_before) sk_text("NEW BEST!", 1, 55);
        else { sk_number_text(line, "BEST ", sk_best); sk_text(line, 1, 55); }
    } else {
        sk_text("SKEE-BALL", 2, 4);
        if ((ms / 500u) & 1u) sk_text("HIT START", 1, 30);
        sk_number_text(line, "BEST ", sk_best);
        sk_text(line, 1, 50);
    }
    sk_page = 0;                                 /* send it, one strip per turn */
}

/* "#S,state,score,points,left,total,best" to the web page. state: I idle,
 * P playing, O game over. points = the ball just scored (0 for the regular
 * updates), left / total = seconds of the game, best = best score so far. */
static void sk_report(uint32_t points)
{
    static const char code[3] = { 'I', 'P', 'O' };
    uint32_t t = ms - sk_since, total = SK_GAME_TIME_S * 1000u;
    uint32_t left = (SK_GAME_TIME_S && sk_state == SK_PLAYING && t < total) ? (total - t + 999u) / 1000u : 0u;
    char line[48], *p = line;
    *p++ = '#'; *p++ = 'S'; *p++ = ','; *p++ = code[sk_state]; *p++ = ',';
    p = bt_num(p, sk_score);       *p++ = ',';
    p = bt_num(p, points);         *p++ = ',';
    p = bt_num(p, left);           *p++ = ',';
    p = bt_num(p, SK_GAME_TIME_S); *p++ = ',';
    p = bt_num(p, sk_best);        *p++ = '\n'; *p = 0;
    if (bt_send_text(line)) sk_reported_at = ms;
}

static void sk_go(uint32_t s)
{
    sk_state = s;
    sk_since = ms;
    __disable_irq();                             /* count balls only while playing */
    sk_counting = (s == SK_PLAYING);
    for (uint32_t i = 0; i < SK_HOLES; i++) sk_hits[i] = 0;
    __enable_irq();
    sk_report(0);
}

static void sk_update(void)
{
    if (take(&sk_start.pressed)) {
        sk_score = 0; sk_last_points = 0; sk_best_before = sk_best;
        sk_go(SK_PLAYING); sk_redraw = 1;
    }
    if (take(&sk_start.released) && sk_state != SK_IDLE) { sk_go(SK_IDLE); sk_redraw = 1; }

    if (sk_state == SK_PLAYING) {
        for (uint32_t i = 0; i < SK_HOLES; i++)  /* score each counted ball     */
            for (uint8_t n = take(&sk_hits[i]); n; n--) {
                sk_score += sk_hole_points[i];
                if (sk_score > sk_best) sk_best = sk_score;
                sk_last_points = sk_hole_points[i];
                sk_points_at = ms;
                sk_redraw = 1;
                bt_send_boost();
                sk_report(sk_hole_points[i]);   /* the page shows "+50"        */
            }
        if (sk_time_ms && ms - sk_since >= sk_time_ms) {
            if (sk_score > sk_best) sk_best = sk_score;
            sk_go(SK_GAME_OVER);
        }
    }
    if (ms - sk_reported_at >= 1000u) sk_report(0);     /* time left, late page */

    /* the OLED: blink "HIT START", take "+50" away again, resend if lost */
    static uint32_t last_blink, last_retry, last_refresh;
    if (sk_state != SK_PLAYING && (ms / 500u) != last_blink) { last_blink = ms / 500u; sk_redraw = 1; }
    if (sk_last_points && ms - sk_points_at >= SK_POINTS_SHOW_MS) { sk_last_points = 0; sk_redraw = 1; }
    if (!sk_oled_ok) {
        if (ms - last_retry > 1000u) { last_retry = ms; sk_oled_init(); }
    } else if (sk_page >= 0) {
        sk_oled_send_page();                     /* one strip per turn          */
    } else if (ms - last_refresh >= 2000u) {     /* settings again + full picture */
        static const uint8_t keep[] = { 0x20, 0x00, 0xA1, 0xC8, 0xA8, 0x3F, 0xDA, 0x12, 0x8D, 0x14, 0xAF };
        last_refresh = ms;
        if (sk_i2c_write(0x00, keep, sizeof keep)) sk_oled_ok = 0;
        else sk_redraw = 1;
    } else if (sk_redraw) {
        sk_redraw = 0;
        sk_draw();
    }
}

static void sk_init(void)
{
    /* OLED wires: open-drain outputs with pull-ups, released (high) */
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOCEN;
    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;
    (void)RCC->APB1ENR;
    TIM5->PSC = 84u - 1u;                               /* 1 us clock for the wires */
    TIM5->ARR = 0xFFFFFFFFu;                            /* (only the skee OLED uses it) */
    TIM5->EGR = TIM_EGR_UG;
    TIM5->CR1 = TIM_CR1_CEN;
    SK_SCL_HI(); SK_SDA_HI();
    pin_setup(GPIOA, SK_SCL, 1, 1, 1, 0);
    pin_setup(GPIOC, SK_SDA, 1, 1, 1, 0);
    pin_setup(GPIOA, 3, 0, 1, 0, 0);                    /* START, pull-up          */
    for (uint32_t i = 0; i < SK_HOLES; i++)
        pin_setup(GPIOA, sk_hole_pin[i], 0, 2, 0, 0);   /* IR, pull-down           */
}

/* =============================================================================
 *                     3) ARCADE CABINET: MEMORY + X-O
 *  16x16 LED screen: four 8x8 matrices, one MAX7219 each, daisy-chained.
 *  3x3 push-button matrix, cell n = column * 3 + row (button wiring).
 *  On the screen, cell n is drawn in screen column n%3, screen row n/3, so
 *  cell 3 is middle-left and cell 5 middle-right (the menu buttons).
 *  MENU: middle-left button (cell 3) = Memory, middle-right (cell 5) = X-O.
 *  EXIT: hold top-left + top-right (cells 0 and 2) together -> menu.
 *  MEMORY: a start-up sweep, then 4 cells flash one by one; repeat them.
 *  Right = tick, an 'A' is sent and the next round is faster. Wrong = cross,
 *  back to the menu. X-O: two players take turns; a winning line (or the
 *  whole board on a draw) blinks, then back to the menu.
 *
 *  THE SCREEN. PB0 -> DIN of chip 1; DOUT of each chip -> DIN of the next;
 *  CLK (PB10) and CS (PB1) go to all four chips; all chips on 5 V and GND.
 *  ar_chip[] below says where each chip sits and how it is turned. At
 *  power-up a TEST PATTERN shows for 3 s: every 8x8 corner shows its chip
 *  number (1..4) and an arrow pointing up.
 *    - A number in the wrong corner: change that chip's x0 / y0 to the
 *      corner where it really is (x0: 0 left, 8 right; y0: 0 top, 8 bottom).
 *    - A number written backwards (a mirror image): set that chip's
 *      `mirror` to 1 first, build, flash, and look again.
 *    - An arrow not pointing up: set that chip's `turn`:
 *        mirror 0:  arrow points right = 1, down = 2, left = 3
 *        mirror 1:  arrow points right = 3, down = 2, left = 1
 *  BUTTONS vs SCREEN. In Memory, a pressed cell lights up. If it lights in
 *  the wrong place, use AR_CELLS_SWAP_XY / AR_CELLS_FLIP_X / AR_CELLS_FLIP_Y.
 * ========================================================================== */
#define AR_INTENSITY        5u      /* MAX7219 brightness 0..15                 */
#define AR_TEST_MS          3000u   /* power-up test pattern; 0 = none          */
#define AR_CELLS_SWAP_XY    0u      /* 1: cell n at screen column n/3, row n%3  */
#define AR_CELLS_FLIP_X     0u      /* 1: cells mirrored left <-> right         */
#define AR_CELLS_FLIP_Y     0u      /* 1: cells mirrored top <-> bottom         */
#define AR_SEQ_LEN          4u      /* Memory: cells to remember                */
#define AR_SWEEP_STEP_MS    50u     /* Memory: start-up sweep, per 2x2 block    */
#define AR_ON_MS            500u    /* Memory: first round, cell shown this long */
#define AR_GAP_MS           200u    /*         and the gap between cells         */
#define AR_MIN_ON_MS        120u    /* Memory: fastest, after correct rounds    */
#define AR_MIN_GAP_MS       50u
#define AR_CONFIRM_MS       120u    /* Memory: a pressed cell lights this long  */
#define AR_RESULT_MS        1200u   /* Memory: tick or cross                    */
#define AR_BLINK_MS         250u    /* X-O: end blink half-period, 4 blinks     */
#define AR_XO_HOLD_MS       700u    /* X-O: final board stays this long         */
#define AR_DEBOUNCE_SCANS   8u      /* button stable for 8 scans (~24 ms)       */
#define AR_EXIT_COMBO       0x005u  /* cells 0 + 2                              */
#define MAX_DIN             0u      /* PB0  -> DIN of chip 1                    */
#define MAX_CS              1u      /* PB1  -> CS of all chips                  */
#define MAX_CLK             10u     /* PB10 -> CLK of all chips                 */
#define AR_CHIPS            4u

/* Where each MAX7219 sits, in chain order (chip 1 is the one wired to PB0).
 *   x0, y0  its corner: x0 0 = left half, 8 = right half; y0 0 = top, 8 = bottom
 *   turn    0..3 quarter turns clockwise; mirror 1 = mirror image          */
typedef struct { uint8_t x0, y0, turn, mirror; } ArChip;
static const ArChip ar_chip[AR_CHIPS] = {
    { 8, 8, 0, 0 },     /* chip 1: bottom-right */
    { 8, 0, 0, 0 },     /* chip 2: top-right    */
    { 0, 8, 0, 0 },     /* chip 3: bottom-left  */
    { 0, 0, 0, 0 },     /* chip 4: top-left     */
};

static const uint8_t ar_row_pin[3] = { 8, 10, 15 };    /* GPIOA: scan outputs   */
static const uint8_t ar_col_pin[3] = { 3, 9, 15 };     /* GPIOB: inputs         */
static uint8_t  ar_count[9], ar_row;
static volatile uint16_t ar_held;                       /* bit n = cell n held   */
static volatile uint16_t ar_pressed;                    /* new presses           */

/* Button scan: one row per 1 ms tick (a full scan every 3 ms). The row
 * driven LOW in the last tick has settled, so its 3 buttons are read, then
 * the next row is driven. Each button is debounced like switch_tick().     */
static void ar_tick(void)
{
    uint32_t idr = GPIOB->IDR;
    for (uint32_t c = 0; c < 3; c++) {
        uint32_t cell = c * 3u + ar_row, bit = 1u << cell;
        if (!(idr & (1u << ar_col_pin[c]))) { if (ar_count[cell] < AR_DEBOUNCE_SCANS) ar_count[cell]++; }
        else if (ar_count[cell]) ar_count[cell]--;

        if (ar_count[cell] == AR_DEBOUNCE_SCANS && !(ar_held & bit)) { ar_held |= bit; ar_pressed |= bit; }
        else if (ar_count[cell] == 0) ar_held &= ~bit;
    }
    WRITE(GPIOA, ar_row_pin[ar_row], 1);                /* release this row      */
    ar_row = (ar_row + 1u) % 3u;
    WRITE(GPIOA, ar_row_pin[ar_row], 0);                /* drive the next LOW    */
}

static uint16_t ar_take_presses(void)
{
    __disable_irq(); uint16_t p = ar_pressed; ar_pressed = 0; __enable_irq();
    return p;
}

static uint32_t lowest_cell(uint16_t mask)              /* mask must not be 0    */
{
    uint32_t n = 0;
    while (!(mask & 1u)) { mask >>= 1; n++; }
    return n;
}

/* ---- MAX7219 chain (software SPI, 16 bits MSB first per chip). The first
 *      16 bits sent end up in the LAST chip, so chip 4 is sent first. ---- */
typedef uint16_t ArFrame[16];           /* f[x] bit y = LED at column x, row y   */
static uint8_t ar_shown[AR_CHIPS][8], ar_shown_ok;
static uint8_t ar_map[AR_CHIPS][8][8];  /* chip, digit, bit -> x | y << 4        */

static void max_send(uint8_t reg, const uint8_t data[AR_CHIPS])
{
    WRITE(GPIOB, MAX_CS, 0);
    for (int chip = (int)AR_CHIPS - 1; chip >= 0; chip--) {
        uint16_t word = (uint16_t)((reg << 8) | data[chip]);
        for (int i = 15; i >= 0; i--) {
            WRITE(GPIOB, MAX_DIN, (word >> i) & 1u);
            wait_us(1); WRITE(GPIOB, MAX_CLK, 1); wait_us(1); WRITE(GPIOB, MAX_CLK, 0);
        }
    }
    WRITE(GPIOB, MAX_CS, 1);                            /* all four take it now  */
}

static void max_write(uint8_t reg, uint8_t data)        /* same to every chip    */
{
    uint8_t d[AR_CHIPS];
    for (uint32_t c = 0; c < AR_CHIPS; c++) d[c] = data;
    max_send(reg, d);
}

/* Digit register d+1 of a chip drives 8 LEDs; LED bit b of it sits at
 * (d, b) inside the chip's 8x8, before the chip's turn and mirror.        */
static void ar_build_map(void)
{
    for (uint32_t c = 0; c < AR_CHIPS; c++)
        for (uint32_t d = 0; d < 8; d++)
            for (uint32_t b = 0; b < 8; b++) {
                uint32_t x = d, y = b;
                for (uint32_t t = 0; t < (ar_chip[c].turn & 3u); t++) {   /* clockwise */
                    uint32_t nx = 7u - y; y = x; x = nx;
                }
                if (ar_chip[c].mirror) x = 7u - x;
                ar_map[c][d][b] = (uint8_t)((ar_chip[c].x0 + x) | ((ar_chip[c].y0 + y) << 4));
            }
}

static void max_show(const ArFrame f)                   /* only changed rows sent */
{
    for (uint32_t d = 0; d < 8; d++) {
        uint8_t data[AR_CHIPS];
        uint32_t changed = !ar_shown_ok;
        for (uint32_t c = 0; c < AR_CHIPS; c++) {
            uint8_t v = 0;
            for (uint32_t b = 0; b < 8; b++) {
                uint8_t xy = ar_map[c][d][b];
                if (f[xy & 15u] & (1u << (xy >> 4))) v |= (uint8_t)(1u << b);
            }
            data[c] = v;
            if (v != ar_shown[c][d]) changed = 1;
        }
        if (changed) {
            max_send((uint8_t)(d + 1u), data);
            for (uint32_t c = 0; c < AR_CHIPS; c++) ar_shown[c][d] = data[c];
        }
    }
    ar_shown_ok = 1;
}

static void max_init(void)
{
    ar_build_map();
    max_write(0x0C, 0x00);                              /* shutdown while set up */
    max_write(0x09, 0x00);                              /* no digit decoding     */
    max_write(0x0B, 0x07);                              /* scan all 8 rows       */
    max_write(0x0A, AR_INTENSITY);
    max_write(0x0F, 0x00);                              /* display test off      */
    ar_shown_ok = 0;
    static const ArFrame blank = { 0 };
    max_show(blank);
    max_write(0x0C, 0x01);                              /* display on            */
}

/* ---- Drawing on the 16x16 screen ---- */
static void ar_clear(ArFrame f) { for (uint32_t x = 0; x < 16; x++) f[x] = 0; }

static void ar_px(ArFrame f, uint32_t x, uint32_t y)
{
    if (x < 16u && y < 16u) f[x] |= (uint16_t)(1u << y);
}

/* a small picture: rows top to bottom, bit (w-1) = leftmost LED */
static void ar_pic(ArFrame f, uint32_t x0, uint32_t y0, const uint8_t *rows, uint32_t w, uint32_t h, uint32_t scale)
{
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++)
            if (rows[y] & (1u << (w - 1u - x)))
                for (uint32_t i = 0; i < scale; i++)
                    for (uint32_t j = 0; j < scale; j++)
                        ar_px(f, x0 + x * scale + i, y0 + y * scale + j);
}

/* Cell n: 4x4 LEDs. Screen columns/rows of cells start at 1, 6 and 11;
 * the grid lines are at 5 and 10.                                       */
static void ar_cell_xy(uint32_t n, uint32_t *x, uint32_t *y)
{
    uint32_t cx = n % 3u, cy = n / 3u;
    if (AR_CELLS_SWAP_XY) { uint32_t t = cx; cx = cy; cy = t; }
    if (AR_CELLS_FLIP_X) cx = 2u - cx;
    if (AR_CELLS_FLIP_Y) cy = 2u - cy;
    *x = 1u + 5u * cx;
    *y = 1u + 5u * cy;
}

static void ar_grid(ArFrame f)
{
    for (uint32_t i = 0; i < 16; i++) { ar_px(f, 5, i); ar_px(f, 10, i); ar_px(f, i, 5); ar_px(f, i, 10); }
}

static const uint8_t ar_full_pic[4] = { 0xF, 0xF, 0xF, 0xF };
static const uint8_t ar_x_pic[4]    = { 0x9, 0x6, 0x6, 0x9 };    /* X */
static const uint8_t ar_o_pic[4]    = { 0x6, 0x9, 0x9, 0x6 };    /* O */

static void ar_cell_pic(ArFrame f, uint32_t n, const uint8_t pic[4])
{
    uint32_t x, y;
    ar_cell_xy(n, &x, &y);
    ar_pic(f, x, y, pic, 4, 4, 1);
}

static void ar_show_cells(uint16_t mask)                /* grid + lit cells      */
{
    ArFrame f;
    ar_clear(f);
    ar_grid(f);
    for (uint32_t n = 0; n < 9; n++) if (mask & (1u << n)) ar_cell_pic(f, n, ar_full_pic);
    max_show(f);
}

/* tick and cross, 8x8 drawn twice as big */
static const uint8_t ar_tick_pic[8]  = { 0x00, 0x01, 0x02, 0x04, 0x88, 0x50, 0x20, 0x00 };
static const uint8_t ar_cross_pic[8] = { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 };

static void ar_show_big(const uint8_t pic[8])
{
    ArFrame f;
    ar_clear(f);
    ar_pic(f, 0, 0, pic, 8, 8, 2);
    max_show(f);
}

/* power-up test: each chip's corner shows its number and an arrow up */
static void ar_show_test(void)
{
    static const uint8_t digit[4][5] = {
        { 0x2, 0x6, 0x2, 0x2, 0x7 },    /* 1 */
        { 0x7, 0x1, 0x7, 0x4, 0x7 },    /* 2 */
        { 0x7, 0x1, 0x7, 0x1, 0x7 },    /* 3 */
        { 0x5, 0x5, 0x7, 0x1, 0x1 },    /* 4 */
    };
    static const uint8_t arrow[6] = { 0x2, 0x7, 0x2, 0x2, 0x2, 0x2 };
    ArFrame f;
    ar_clear(f);
    for (uint32_t c = 0; c < AR_CHIPS; c++) {
        ar_pic(f, ar_chip[c].x0 + 1u, ar_chip[c].y0 + 2u, digit[c], 3, 5, 1);
        ar_pic(f, ar_chip[c].x0 + 5u, ar_chip[c].y0 + 1u, arrow, 3, 6, 1);
    }
    max_show(f);
}

/* ---- Game state ---- */
enum { AR_TEST, AR_MENU, AR_SWEEP, AR_MEM_NEXT, AR_MEM_SHOW, AR_MEM_INPUT, AR_MEM_RESULT,
       AR_XO_PLAY, AR_XO_END };
enum { EMPTY, X, O };

static uint32_t ar_state = AR_TEST, ar_since;
static uint32_t ar_rand = 0x12345678u;
static uint32_t ar_on_ms, ar_gap_ms;                    /* Memory speed          */
static uint8_t  ar_seq[AR_SEQ_LEN], ar_entered, ar_correct;
static int8_t   ar_lit = -1;                            /* pressed cell lit now  */
static uint32_t ar_lit_at;
static uint8_t  ar_board[9], ar_player, ar_moves;       /* X-O                   */
static uint16_t ar_end_mask;                            /* X-O cells to blink    */

static const uint8_t ar_lines[8][3] = {
    {0,1,2}, {3,4,5}, {6,7,8}, {0,3,6}, {1,4,7}, {2,5,8}, {0,4,8}, {2,4,6} };

static void ar_go(uint32_t s) { ar_state = s; ar_since = ms; }
static void ar_to_menu(void)  { ar_take_presses(); ar_go(AR_MENU); }

static uint32_t ar_random(void)                         /* xorshift              */
{
    ar_rand ^= ar_rand << 13; ar_rand ^= ar_rand >> 17; ar_rand ^= ar_rand << 5;
    return ar_rand;
}

static void ar_new_sequence(void)                       /* 4 different cells     */
{
    uint8_t pool[9] = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    for (uint32_t i = 0; i < AR_SEQ_LEN; i++) {
        uint32_t j = i + ar_random() % (9u - i);
        uint8_t tmp = pool[i]; pool[i] = pool[j]; pool[j] = tmp;
        ar_seq[i] = pool[i];
    }
}

static void ar_show_board(uint16_t hide)                /* grid + X and O marks  */
{
    ArFrame f;
    ar_clear(f);
    ar_grid(f);
    for (uint32_t n = 0; n < 9; n++) {
        if (hide & (1u << n)) continue;
        if (ar_board[n] == X) ar_cell_pic(f, n, ar_x_pic);
        if (ar_board[n] == O) ar_cell_pic(f, n, ar_o_pic);
    }
    max_show(f);
}

static uint16_t ar_winning_line(void)                   /* 0 = nobody yet        */
{
    for (uint32_t i = 0; i < 8; i++) {
        uint8_t a = ar_board[ar_lines[i][0]];
        if (a != EMPTY && a == ar_board[ar_lines[i][1]] && a == ar_board[ar_lines[i][2]])
            return (uint16_t)((1u << ar_lines[i][0]) | (1u << ar_lines[i][1]) | (1u << ar_lines[i][2]));
    }
    return 0;
}

static void ar_update(void)
{
    uint16_t press = ar_take_presses();
    uint32_t t = ms - ar_since;

    if (ar_state > AR_MENU && (ar_held & AR_EXIT_COMBO) == AR_EXIT_COMBO) { ar_to_menu(); return; }

    switch (ar_state) {
    case AR_TEST:                           /* power-up: which chip is where       */
        ar_show_test();
        if (t >= AR_TEST_MS) ar_to_menu();
        break;

    case AR_MENU:
        ar_show_cells((1u << 3) | (1u << 5));
        if (press & ((1u << 3) | (1u << 5))) ar_rand = (ar_rand ^ ms) | 1u;   /* seed  */
        if (press & (1u << 3)) { ar_on_ms = AR_ON_MS; ar_gap_ms = AR_GAP_MS; ar_go(AR_SWEEP); }
        else if (press & (1u << 5)) {
            for (uint32_t n = 0; n < 9; n++) ar_board[n] = EMPTY;
            ar_player = X; ar_moves = 0;
            ar_go(AR_XO_PLAY);
        }
        break;

    /* ---------------- MEMORY ---------------- */
    case AR_SWEEP: {                        /* a 2x2 block at a time across the screen */
        uint32_t step = t / AR_SWEEP_STEP_MS;
        ArFrame f;
        if (step >= 64u) { ar_go(AR_MEM_NEXT); break; }
        ar_clear(f);
        ar_pic(f, (step % 8u) * 2u, (step / 8u) * 2u, ar_full_pic, 2, 2, 1);
        max_show(f);
        break; }

    case AR_MEM_NEXT:                       /* empty grid, pause, new round once   */
        ar_show_cells(0);                   /* no button is held                   */
        if (t >= ar_gap_ms && ar_held == 0) { ar_new_sequence(); ar_go(AR_MEM_SHOW); }
        break;

    case AR_MEM_SHOW: {                     /* cell on, gap, cell on, gap ...      */
        uint32_t period = ar_on_ms + ar_gap_ms, i = t / period;
        if (i >= AR_SEQ_LEN) {
            ar_entered = 0; ar_correct = 1; ar_lit = -1;
            ar_take_presses();
            ar_go(AR_MEM_INPUT);
            break;
        }
        ar_show_cells(t % period < ar_on_ms ? (uint16_t)(1u << ar_seq[i]) : 0);
        break; }

    case AR_MEM_INPUT:                      /* the player repeats the cells        */
        if (press && ar_entered < AR_SEQ_LEN) {
            uint32_t n = lowest_cell(press);
            if (n != ar_seq[ar_entered]) ar_correct = 0;
            ar_entered++;
            ar_lit = (int8_t)n; ar_lit_at = ms;
        }
        if (ar_lit >= 0 && ms - ar_lit_at >= AR_CONFIRM_MS) ar_lit = -1;
        ar_show_cells(ar_lit >= 0 ? (uint16_t)(1u << ar_lit) : 0);
        if (ar_entered == AR_SEQ_LEN && ar_lit < 0) {
            if (ar_correct) bt_send_boost();        /* solved: 'A' to the car page */
            ar_go(AR_MEM_RESULT);
        }
        break;

    case AR_MEM_RESULT:                     /* tick, then faster round; or cross   */
        ar_show_big(ar_correct ? ar_tick_pic : ar_cross_pic);
        if (t < AR_RESULT_MS) break;
        if (!ar_correct) { ar_to_menu(); break; }
        ar_on_ms  = ar_on_ms  / 2u > AR_MIN_ON_MS  ? ar_on_ms  / 2u : AR_MIN_ON_MS;
        ar_gap_ms = ar_gap_ms / 2u > AR_MIN_GAP_MS ? ar_gap_ms / 2u : AR_MIN_GAP_MS;
        ar_go(AR_MEM_NEXT);
        break;

    /* ---------------- X-O ---------------- */
    case AR_XO_PLAY:
        if (press) {
            uint32_t n = lowest_cell(press);
            if (ar_board[n] == EMPTY) {
                ar_board[n] = ar_player;
                ar_moves++;
                ar_end_mask = ar_winning_line();
                if (!ar_end_mask && ar_moves == 9u) ar_end_mask = 0x1FFu;   /* draw  */
                if (ar_end_mask) ar_go(AR_XO_END);
                else ar_player = (ar_player == X) ? O : X;
            }
        }
        ar_show_board(0);
        break;

    case AR_XO_END: {                       /* blink the line 4 times, then hold   */
        uint32_t half = t / AR_BLINK_MS;
        ar_show_board(half < 8u && !(half & 1u) ? ar_end_mask : 0);
        if (t >= 8u * AR_BLINK_MS + AR_XO_HOLD_MS) ar_to_menu();
        break; }
    }
}

static void ar_init(void)
{
    for (uint32_t r = 0; r < 3; r++) {
        WRITE(GPIOA, ar_row_pin[r], 1);                 /* released (high-Z)     */
        pin_setup(GPIOA, ar_row_pin[r], 1, 0, 1, 0);    /* open-drain outputs    */
        pin_setup(GPIOB, ar_col_pin[r], 0, 1, 0, 0);    /* inputs, pull-up       */
    }
    WRITE(GPIOB, MAX_CS, 1); WRITE(GPIOB, MAX_CLK, 0); WRITE(GPIOB, MAX_DIN, 0);
    pin_setup(GPIOB, MAX_DIN, 1, 0, 0, 0);
    pin_setup(GPIOB, MAX_CS,  1, 0, 0, 0);
    pin_setup(GPIOB, MAX_CLK, 1, 0, 0, 0);
    if (AR_TEST_MS == 0u) ar_state = AR_MENU;
}

/* =============================================================================
 *                              4) GOALKEEPER
 *  Written in ARM assembly, in Goalkeeper.s (add it to the Keil project).
 *  A servo on PB13 swings the keeper; an IR break-beam on PB14 behind it
 *  sees each goal. A goal sends 'A' (one car boost), stops the keeper for
 *  1.5 s and starts an 8 s timeout with the board LED (PC13) lit. It reports
 *  "#G,state,goals[,left]" to the web page. Goalkeeper.s uses ms,
 *  bt_send_text, bt_send_boost and bt_num from this file.
 * ========================================================================== */
void gk_init(void);                 /* once at start-up                       */
void gk_tick(void);                 /* every 1 ms, from SysTick_Handler       */
void gk_update(void);               /* every main-loop pass                   */

/* =============================================================================
 *                                   MAIN
 * ========================================================================== */
void SysTick_Handler(void)                  /* every 1 ms: read all inputs       */
{
    ms++;
    ah_tick();
    sk_tick();
    ar_tick();
    gk_tick();
}

int main(void)
{
    clock_init();
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;
    bt_init();
    ah_init();
    sk_init();
    ar_init();
    gk_init();
    SysTick_Config(84000000u / 1000u);      /* start the 1 ms tick                */

    delay_ms(100);                          /* displays power up                  */
    ah_oled_init();
    sk_oled_init();
    max_init();

    for (;;) {                              /* each game takes its turn           */
        ah_update();
        sk_update();                        /* also sends one skee OLED strip     */
        ar_update();
        gk_update();
    }
}