/* =============================================================================
   CHASE GAME - for the chaser car (two HC-SR04 at its front)
   STM32F401 "Black Pill", Keil uVision 5. Part of the car program:
     Car_bluetooth.c   main, the HC-05 link, the commands     (C)
     Car_chase.c       this file: the chase game                (C)
     Car_motor.s       motors, speed, sound, 1 ms tick, LED     (ARM assembly)
     sound_data.s      the boost sound clip

   The game
     The chaser drives after the escaper. When either front sensor sees the
     escaper's back at CATCH_CM (15 cm) or closer, the speaker beeps, faster
     and faster, for as long as it stays that close. Close for CATCH_MS (2 s)
     in a row = CAUGHT: one long continuous tone (2.5 s), "Caught!" is sent
     over Bluetooth, and the chaser brakes and ignores the drive buttons
     during the tone (so it doesn't ram the escaper). The next round starts
     once the escaper has been farther than 15 cm for 1 s.

     Ultrasonic echoes off a moving car drop out now and then. A dropout
     shorter than GRACE_MS (0.3 s) does not reset the 2 s: the chase goes on.

   Wiring
     LEFT  sensor:  TRIG -> PA15,  ECHO -> PB3      VCC -> 5V, GND -> G
     RIGHT sensor:  TRIG -> PA11,  ECHO -> PA12     VCC -> 5V, GND -> G
     PA11 / PA12 are the USB pins: don't plug the board's USB port into a
     computer or charger while the sensors are connected; use the battery.

   Tip: a flat card (about 10 x 6 cm) across the escaper's back, at sensor
   height, gives much steadier echoes than a car's curved back.

   Uses TIM5 (free in the car program) as a microsecond clock.
   ========================================================================== */

#include "stm32f4xx.h"

/* ------------------------------------------------------------ settings --- */
#define CATCH_CM          15u      /* this close or closer = chasing          */
#define CATCH_MS          2000u    /* close this long = caught                */
#define GRACE_MS          300u     /* a lost reading shorter than this is ok  */
#define CAUGHT_TONE_MS    2500u    /* the long "caught" tone                  */
#define RELEASE_MS        1000u    /* after a catch: escaper away this long   */
#define STOP_ON_CATCH     1u       /* 1 = brake and ignore driving during the
                                      caught tone, 0 = keep driving          */

#define BEEP_SLOW_MS      300u     /* one beep + pause at the start ...       */
#define BEEP_FAST_MS      100u     /* ... and just before the catch           */
#define BEEP_TONE         2u       /* 8000 / (2 x 2) = 2000 Hz                */
#define CAUGHT_TONE       5u       /* 8000 / (2 x 5) =  800 Hz                */

#define PING_EVERY_MS     50u      /* one sensor every 50 ms, in turn         */
#define ECHO_START_US     6000u    /* the sensor must answer within 6 ms      */
#define FAR_MM            600u     /* stop timing echoes beyond 60 cm         */

/* ---------------------------------------------------------------- pins --- */
typedef struct
{
    GPIO_TypeDef *trig_port;
    uint32_t      trig_pin;
    GPIO_TypeDef *echo_port;
    uint32_t      echo_pin;
} Sonar;

static const Sonar sonars[2] =
{
    { GPIOA, 15u, GPIOB, 3u  },    /* left:  TRIG PA15, ECHO PB3  */
    { GPIOA, 11u, GPIOA, 12u },    /* right: TRIG PA11, ECHO PA12 */
};

/* ------------------------------------------------- the rest of the car --- */
extern volatile uint32_t ms_ticks;                 /* Car_motor.s     */
void     Audio_Tone(uint32_t half_period_samples);   /* Car_motor.s     */
void     Audio_ToneOff(void);                      /* Car_motor.s     */
uint32_t Drive_Set(uint32_t mode);                 /* Car_motor.s     */
void     USART1_SendString(const char *text);      /* Car_bluetooth.c */
#define DRIVE_STOP 0u

/* --------------------------------------------------------------- state --- */
typedef enum { CHASE_IDLE, CHASE_CLOSE, CHASE_CAUGHT, CHASE_RELEASE } ChaseState;

static ChaseState state = CHASE_IDLE;
static uint32_t   distance_mm[2] = { FAR_MM, FAR_MM };   /* latest readings  */
static uint32_t   next_sonar;                          /* 0 left, 1 right  */
static uint32_t   last_ping_ms;
static uint32_t   close_since_ms;                      /* chase started    */
static uint32_t   last_close_ms;                       /* last close reading */
static uint32_t   caught_at_ms;
static uint32_t   beep_on;                             /* tone on now      */
static uint32_t   beep_switch_ms;                      /* next on/off      */


/* =========================================================
   MICROSECOND CLOCK (TIM5, 32-bit)
   ========================================================= */

static uint32_t Micros(void)
{
    return TIM5->CNT;
}


/* =========================================================
   ULTRASONIC
   ========================================================= */

static uint32_t Echo(const Sonar *s)
{
    return (s->echo_port->IDR >> s->echo_pin) & 1u;
}

static void Pin_Mode(GPIO_TypeDef *port, uint32_t pin, uint32_t mode, uint32_t pull)
{
    port->PUPDR = (port->PUPDR & ~(3u << pin * 2u)) | (pull << pin * 2u);
    port->MODER = (port->MODER & ~(3u << pin * 2u)) | (mode << pin * 2u);
}

/* One reading in mm. Nothing within 60 cm, no answer, or the sensor still
   busy: FAR_MM. Takes at most about 10 ms. */
static uint32_t Sonar_Read(const Sonar *s)
{
    uint32_t start, rise;
    const uint32_t far_us = FAR_MM * 2000u / 343u;

    if (Echo(s))                                   /* still busy from before */
        return FAR_MM;

    s->trig_port->BSRR = 1u << s->trig_pin;        /* 10 us pulse on TRIG */
    start = Micros();
    while (Micros() - start < 10u) { }
    s->trig_port->BSRR = 1u << (s->trig_pin + 16u);

    start = Micros();
    while (!Echo(s))                               /* wait for the answer */
        if (Micros() - start > ECHO_START_US)
            return FAR_MM;

    rise = Micros();
    while (Echo(s))                                /* time the echo */
        if (Micros() - rise > far_us)
            return FAR_MM;                         /* farther than 60 cm */

    return (Micros() - rise) * 343u / 2000u;       /* sound: 0.343 mm/us, there and back */
}


/* =========================================================
   SOUNDS
   ========================================================= */

static void Beep_Update(uint32_t now, uint32_t held_ms)
{
    /* the beeps get faster as the catch gets closer: 300 ms -> 100 ms */
    uint32_t period = BEEP_SLOW_MS - (BEEP_SLOW_MS - BEEP_FAST_MS) * held_ms / CATCH_MS;

    if ((int32_t)(now - beep_switch_ms) < 0)
        return;
    beep_on = !beep_on;
    if (beep_on)
        Audio_Tone(BEEP_TONE);
    else
        Audio_ToneOff();
    beep_switch_ms = now + period / 2u;
}

static void Beep_Stop(void)
{
    beep_on = 0;
    Audio_ToneOff();
}


/* =========================================================
   GAME
   ========================================================= */

void Chase_Init(void)
{
    uint32_t i;

    /* TIM5: a free-running microsecond clock */
    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN;
    (void)RCC->APB1ENR;
    TIM5->PSC = SystemCoreClock / 1000000u - 1u;
    TIM5->ARR = 0xFFFFFFFFu;
    TIM5->EGR = TIM_EGR_UG;
    TIM5->CR1 = TIM_CR1_CEN;

    for (i = 0; i < 2u; i++)
    {
        const Sonar *s = &sonars[i];
        s->trig_port->BSRR = 1u << (s->trig_pin + 16u);   /* TRIG low */
        s->trig_port->OTYPER &= ~(1u << s->trig_pin);
        Pin_Mode(s->trig_port, s->trig_pin, 1u, 0u);       /* output   */
        Pin_Mode(s->echo_port, s->echo_pin, 0u, 2u);       /* input, pull-down */
    }
}

/* Call every main-loop pass */
void Chase_Update(void)
{
    uint32_t now = ms_ticks;
    uint32_t close;

    /* one sensor every 50 ms, in turn, so their echoes never mix */
    if (now - last_ping_ms >= PING_EVERY_MS)
    {
        last_ping_ms = now;
        distance_mm[next_sonar] = Sonar_Read(&sonars[next_sonar]);
        next_sonar ^= 1u;
    }

    close = distance_mm[0] <= CATCH_CM * 10u || distance_mm[1] <= CATCH_CM * 10u;
    if (close)
        last_close_ms = now;

    switch (state)
    {
    case CHASE_IDLE:
        if (close)
        {
            state = CHASE_CLOSE;
            close_since_ms = now;
            beep_on = 0;
            beep_switch_ms = now;
        }
        break;

    case CHASE_CLOSE:
        if (now - last_close_ms > GRACE_MS)        /* the escaper got away */
        {
            Beep_Stop();
            state = CHASE_IDLE;
        }
        else if (now - close_since_ms >= CATCH_MS) /* close for 2 s: caught */
        {
            state = CHASE_CAUGHT;
            caught_at_ms = now;
            Audio_Tone(CAUGHT_TONE);               /* the long tone */
            if (STOP_ON_CATCH)
                Drive_Set(DRIVE_STOP);
            USART1_SendString("Caught!\r\n");
        }
        else
        {
            Beep_Update(now, now - close_since_ms);
        }
        break;

    case CHASE_CAUGHT:
        if (now - caught_at_ms >= CAUGHT_TONE_MS)
        {
            Audio_ToneOff();
            state = CHASE_RELEASE;
        }
        break;

    case CHASE_RELEASE:                            /* wait until it got away */
        if (now - last_close_ms >= RELEASE_MS)
            state = CHASE_IDLE;
        break;
    }
}

/* 1 while the caught tone plays and STOP_ON_CATCH is on: the car must not drive */
uint32_t Chase_Frozen(void)
{
    return STOP_ON_CATCH && state == CHASE_CAUGHT;
}

/* 1 while the game is using the speaker (the boost sound would cut it off) */
uint32_t Chase_SoundBusy(void)
{
    return state == CHASE_CLOSE || state == CHASE_CAUGHT;
}