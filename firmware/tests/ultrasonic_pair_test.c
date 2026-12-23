/* =============================================================================
   ULTRASONIC TEST - two HC-SR04 at the front of the car
   STM32F401 "Black Pill", Keil uVision 5. A test program on its own: flash it
   instead of the car program, check the sensors, then flash the car again.

   What it does
     Measures the LEFT sensor, then the RIGHT one (never both at once, so one
     sensor's echo can't confuse the other), about 4 times a second, and sends
     the result over the car's HC-05 (9600 baud). Read it on a phone with a
     Bluetooth terminal app (for example "Serial Bluetooth Terminal"):

         L:  23.4 cm   R:  41.0 cm
         L: NO ECHO - check VCC (5 V), GND and TRIG   R:  41.0 cm

     Board LED (PC13): on = both sensors answer, blinking = one or both don't.
     The motors are held off the whole time.

   Sounds (the car's speaker on PA7), to test without a phone:
     at power-up    one beep per sensor that answers: LOW beep = left,
                    HIGH beep = right. A long low BUZZ instead of a beep =
                    that sensor does not answer.
     while running  silent, until something is 10 cm or closer to either
                    sensor: then a low BUZZ, repeating as long as it stays
                    that close.

   Wiring (change the pin numbers below if yours are different)
     Both sensors:  VCC -> 5V,  GND -> G
     LEFT  sensor:  TRIG -> PA15,  ECHO -> PB3
     RIGHT sensor:  TRIG -> PA11,  ECHO -> PA12
     ECHO gives 5 V: PB3 and PA12 are 5 V tolerant, so they connect directly.
     HC-05 as on the car: HC-05 RXD -> PA9, TXD -> PA10.

     PA15 and PB3 are normally JTAG pins, and PA11 / PA12 are the USB data
     pins. This program turns them into plain pins. Programming with the
     ST-Link (SWD: PA13, PA14) still works. Don't connect the board's USB
     port to a computer or charger while the sensors are on PA11 / PA12:
     power the car from its battery.

   Messages
     NO ECHO        the sensor never answered: VCC, GND or TRIG wire
     ECHO STUCK HIGH  the ECHO line is high all the time: ECHO wire / sensor
     NOTHING IN RANGE nothing within about 4 m (normal if it faces open space)
   ========================================================================== */

#include "stm32f4xx.h"

/* ---------------------------------------------------------------- pins --- */
#define LEFT_TRIG_PORT    GPIOA
#define LEFT_TRIG_PIN     15u      /* PA15 */
#define LEFT_ECHO_PORT    GPIOB
#define LEFT_ECHO_PIN     3u       /* PB3  */
#define RIGHT_TRIG_PORT   GPIOA
#define RIGHT_TRIG_PIN    11u      /* PA11 */
#define RIGHT_ECHO_PORT   GPIOA
#define RIGHT_ECHO_PIN    12u      /* PA12 */

#define LED_PIN           13u      /* PC13, the board's blue LED, on when LOW */
#define SPEAKER_PIN       7u       /* PA7 = TIM3_CH2, the car's speaker       */

/* ------------------------------------------------------------ settings --- */
#define SYSTEM_CLOCK_HZ   16000000u /* HSI, the same clock as the car program */
#define BLUETOOTH_BAUD    9600u
#define ECHO_START_US     30000u    /* echo must start within 30 ms of TRIG    */
#define ECHO_MAX_US       30000u    /* longer than 30 ms (~5 m): nothing there */
#define ECHO_STUCK_US     60000u    /* still high after 60 ms: stuck           */
#define GAP_MS            60u       /* quiet time between two measurements     */

#define NEAR_CM           10u       /* this close or closer: BUZZ              */
#define TONE_LEFT_HZ      500u      /* power-up: low beep  = left sensor OK    */
#define TONE_RIGHT_HZ     1500u     /* power-up: high beep = right sensor OK   */
#define TONE_ERROR_HZ     150u      /* the buzz: too close (or, at power-up,
                                       a sensor that does not answer)          */
#define BUZZ_MS           150u      /* one buzz; it repeats while still close  */

/* results other than a distance */
#define SONAR_NO_ECHO      (-1)
#define SONAR_STUCK_HIGH   (-2)
#define SONAR_OUT_OF_RANGE (-3)

typedef struct
{
    const char   *name;            /* "L" or "R" */
    GPIO_TypeDef *trig_port;
    uint32_t      trig_pin;
    GPIO_TypeDef *echo_port;
    uint32_t      echo_pin;
} Sonar;

static const Sonar left_sonar  = { "L", LEFT_TRIG_PORT,  LEFT_TRIG_PIN,
                                        LEFT_ECHO_PORT,  LEFT_ECHO_PIN  };
static const Sonar right_sonar = { "R", RIGHT_TRIG_PORT, RIGHT_TRIG_PIN,
                                        RIGHT_ECHO_PORT, RIGHT_ECHO_PIN };


/* =========================================================
   CLOCK AND MICROSECOND TIMER
   TIM5 (32-bit) counts microseconds. The car program does not use TIM5,
   so this code can move into it later unchanged.
   ========================================================= */

static void Clock_Init(void)
{
    RCC->CR |= RCC_CR_HSION;                       /* 16 MHz internal clock */
    while (!(RCC->CR & RCC_CR_HSIRDY)) { }
    RCC->CFGR &= ~RCC_CFGR_SW;                     /* SYSCLK = HSI          */
    while (RCC->CFGR & RCC_CFGR_SWS) { }
    RCC->CFGR &= ~(RCC_CFGR_HPRE | RCC_CFGR_PPRE1 | RCC_CFGR_PPRE2);
    SystemCoreClock = SYSTEM_CLOCK_HZ;

    RCC->APB1ENR |= RCC_APB1ENR_TIM5EN;
    (void)RCC->APB1ENR;
    TIM5->PSC = SYSTEM_CLOCK_HZ / 1000000u - 1u;   /* 1 MHz: 1 count = 1 us */
    TIM5->ARR = 0xFFFFFFFFu;
    TIM5->EGR = TIM_EGR_UG;
    TIM5->CR1 = TIM_CR1_CEN;
}

static uint32_t Micros(void)
{
    return TIM5->CNT;
}

static void Delay_us(uint32_t us)
{
    uint32_t start = Micros();
    while (Micros() - start < us) { }
}

static void Delay_ms(uint32_t ms)
{
    while (ms--)
        Delay_us(1000u);
}


/* =========================================================
   PINS
   ========================================================= */

static void Pin_Output(GPIO_TypeDef *port, uint32_t pin)
{
    port->MODER  = (port->MODER & ~(3u << pin * 2u)) | (1u << pin * 2u);
    port->OTYPER &= ~(1u << pin);                  /* push-pull */
    port->PUPDR  &= ~(3u << pin * 2u);             /* no pull (PA15 has a
                                                      pull-up after reset) */
}

static void Pin_InputPullDown(GPIO_TypeDef *port, uint32_t pin)
{
    port->MODER &= ~(3u << pin * 2u);
    /* pull-down: an unconnected ECHO wire reads 0 ("NO ECHO"), not noise */
    port->PUPDR = (port->PUPDR & ~(3u << pin * 2u)) | (2u << pin * 2u);
}

static void Pin_Write(GPIO_TypeDef *port, uint32_t pin, uint32_t high)
{
    port->BSRR = high ? (1u << pin) : (1u << (pin + 16u));
}

static uint32_t Pin_Read(GPIO_TypeDef *port, uint32_t pin)
{
    return (port->IDR >> pin) & 1u;
}

/* The car's motor driver pins, held low so the car cannot move during the
   test: PA0 / PA1 (ENA / ENB), PB0, PB1, PB2, PB10 (IN4, IN3, IN2, IN1). */
static void Motors_Off(void)
{
    Pin_Write(GPIOA, 0, 0);  Pin_Output(GPIOA, 0);
    Pin_Write(GPIOA, 1, 0);  Pin_Output(GPIOA, 1);
    Pin_Write(GPIOB, 0, 0);  Pin_Output(GPIOB, 0);
    Pin_Write(GPIOB, 1, 0);  Pin_Output(GPIOB, 1);
    Pin_Write(GPIOB, 2, 0);  Pin_Output(GPIOB, 2);
    Pin_Write(GPIOB, 10, 0); Pin_Output(GPIOB, 10);
}

static void Led_Set(uint32_t on)
{
    Pin_Write(GPIOC, LED_PIN, !on);                /* LOW = on */
}


/* =========================================================
   SPEAKER (PA7 = TIM3_CH2, as in the car program)
   TIM3 makes a square wave at the tone's frequency.
   ========================================================= */

static void Speaker_Init(void)
{
    RCC->APB1ENR |= RCC_APB1ENR_TIM3EN;
    (void)RCC->APB1ENR;
    GPIOA->MODER  = (GPIOA->MODER & ~(3u << SPEAKER_PIN * 2u)) | (2u << SPEAKER_PIN * 2u);
    GPIOA->AFR[0] = (GPIOA->AFR[0] & ~(0xFu << SPEAKER_PIN * 4u)) | (2u << SPEAKER_PIN * 4u);
    TIM3->PSC   = SYSTEM_CLOCK_HZ / 1000000u - 1u;               /* 1 us steps */
    TIM3->ARR   = 999u;
    TIM3->CCR2  = 0;                                            /* silent     */
    TIM3->CCMR1 = (6u << TIM_CCMR1_OC2M_Pos) | TIM_CCMR1_OC2PE; /* PWM mode 1 */
    TIM3->CCER  = TIM_CCER_CC2E;
    TIM3->EGR   = TIM_EGR_UG;
    TIM3->CR1   = TIM_CR1_ARPE | TIM_CR1_CEN;
}

/* Play a tone for `ms` milliseconds (the program waits meanwhile) */
static void Tone(uint32_t hz, uint32_t ms)
{
    uint32_t period = 1000000u / hz;                /* in us */
    TIM3->ARR  = period - 1u;
    TIM3->CCR2 = period / 2u;                       /* square wave */
    TIM3->EGR  = TIM_EGR_UG;
    Delay_ms(ms);
    TIM3->CCR2 = 0;                                 /* silent */
}


/* =========================================================
   BLUETOOTH (USART1 on PA9 / PA10, as in the car program)
   ========================================================= */

static void Bluetooth_Init(void)
{
    RCC->APB2ENR |= RCC_APB2ENR_USART1EN;
    (void)RCC->APB2ENR;
    GPIOA->MODER  = (GPIOA->MODER & ~(0xFu << 18)) | (0xAu << 18);   /* AF */
    GPIOA->AFR[1] = (GPIOA->AFR[1] & ~(0xFFu << 4)) | (0x77u << 4); /* AF7 */
    USART1->BRR = (SYSTEM_CLOCK_HZ + BLUETOOTH_BAUD / 2u) / BLUETOOTH_BAUD;
    USART1->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE;
}

static void Bt_Char(char c)
{
    while (!(USART1->SR & USART_SR_TXE)) { }
    USART1->DR = (uint8_t)c;
}

static void Bt_Text(const char *s)
{
    while (*s)
        Bt_Char(*s++);
}

/* a number, right-aligned in `width` characters */
static void Bt_Number(uint32_t n, uint32_t width)
{
    char digits[10];
    uint32_t count = 0;
    do { digits[count++] = (char)('0' + n % 10u); n /= 10u; } while (n);
    while (width-- > count)
        Bt_Char(' ');
    while (count)
        Bt_Char(digits[--count]);
}


/* =========================================================
   ULTRASONIC
   ========================================================= */

/* One measurement. Returns the echo time in microseconds, or one of the
   SONAR_... codes. */
static int32_t Sonar_Measure(const Sonar *s)
{
    uint32_t start, rise;

    if (Pin_Read(s->echo_port, s->echo_pin))         /* high before we even ask */
    {
        start = Micros();
        while (Pin_Read(s->echo_port, s->echo_pin))  /* give it time to finish  */
            if (Micros() - start > ECHO_STUCK_US)
                return SONAR_STUCK_HIGH;
    }

    /* a 10 us pulse on TRIG starts a measurement */
    Pin_Write(s->trig_port, s->trig_pin, 1);
    Delay_us(10u);
    Pin_Write(s->trig_port, s->trig_pin, 0);

    /* the sensor answers by raising ECHO (normally after about 0.5 ms) */
    start = Micros();
    while (!Pin_Read(s->echo_port, s->echo_pin))
        if (Micros() - start > ECHO_START_US)
            return SONAR_NO_ECHO;

    /* ECHO stays high for as long as the sound took to go and come back */
    rise = Micros();
    while (Pin_Read(s->echo_port, s->echo_pin))
        if (Micros() - rise > ECHO_STUCK_US)
            return SONAR_STUCK_HIGH;

    if (Micros() - rise > ECHO_MAX_US)
        return SONAR_OUT_OF_RANGE;
    return (int32_t)(Micros() - rise);
}

/* Sends "L:  23.4 cm" or the problem. Returns 1 if the sensor answered. */
static uint32_t Sonar_Report(const Sonar *s, int32_t result)
{
    Bt_Text(s->name);
    Bt_Text(": ");

    if (result >= 0)
    {
        /* sound: 343 m/s, there and back -> 1 cm = 58.3 us */
        uint32_t mm = ((uint32_t)result * 343u) / 2000u;
        Bt_Number(mm / 10u, 3);
        Bt_Char('.');
        Bt_Number(mm % 10u, 1);
        Bt_Text(" cm");
        return 1;
    }
    if (result == SONAR_OUT_OF_RANGE)
    {
        Bt_Text("NOTHING IN RANGE");
        return 1;                                  /* it answered: wiring OK */
    }
    if (result == SONAR_STUCK_HIGH)
        Bt_Text("ECHO STUCK HIGH - check the ECHO wire");
    else
        Bt_Text("NO ECHO - check VCC (5 V), GND and TRIG");
    return 0;
}

/* 1 if the sensor answered (a distance, or nothing in range) */
static uint32_t Sonar_Answered(int32_t result)
{
    return result >= 0 || result == SONAR_OUT_OF_RANGE;
}

/* 1 if something is NEAR_CM or closer */
static uint32_t Sonar_Near(int32_t result)
{
    return result >= 0 && (uint32_t)result * 343u / 2000u <= NEAR_CM * 10u;   /* in mm */
}

/* Power-up check, by ear: a beep in the sensor's tone if it answers,
   a long buzz if it does not. Three tries, so one lost echo is forgiven. */
static void Sonar_SelfCheck(const Sonar *s, uint32_t tone_hz)
{
    uint32_t tries, answered = 0;
    for (tries = 0; tries < 3u && !answered; tries++)
    {
        answered = Sonar_Answered(Sonar_Measure(s));
        Delay_ms(GAP_MS);
    }
    if (answered)
        Tone(tone_hz, 200);
    else
        Tone(TONE_ERROR_HZ, 800);
    Delay_ms(250);
}

static void Sonar_Init(const Sonar *s)
{
    Pin_Write(s->trig_port, s->trig_pin, 0);
    Pin_Output(s->trig_port, s->trig_pin);
    Pin_InputPullDown(s->echo_port, s->echo_pin);
}


/* =========================================================
   MAIN
   ========================================================= */

int main(void)
{
    uint32_t blink = 0;

    Clock_Init();
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN | RCC_AHB1ENR_GPIOBEN | RCC_AHB1ENR_GPIOCEN;
    (void)RCC->AHB1ENR;

    Motors_Off();
    Led_Set(0);
    Pin_Output(GPIOC, LED_PIN);
    Bluetooth_Init();
    Speaker_Init();
    Sonar_Init(&left_sonar);
    Sonar_Init(&right_sonar);

    Delay_ms(100);                                 /* sensors power up */
    Bt_Text("\r\nUltrasonic test. LEFT: TRIG PA15, ECHO PB3. "
            "RIGHT: TRIG PA11, ECHO PA12.\r\n");

    Delay_ms(400);
    Sonar_SelfCheck(&left_sonar,  TONE_LEFT_HZ);   /* low beep or buzz  */
    Sonar_SelfCheck(&right_sonar, TONE_RIGHT_HZ);  /* high beep or buzz */

    while (1)
    {
        int32_t left, right;
        uint32_t ok;

        left = Sonar_Measure(&left_sonar);
        Delay_ms(GAP_MS);                          /* let the echoes die out */
        right = Sonar_Measure(&right_sonar);

        ok  = Sonar_Report(&left_sonar, left);
        Bt_Text("   ");
        ok &= Sonar_Report(&right_sonar, right);
        Bt_Text("\r\n");

        blink = !blink;
        Led_Set(ok ? 1u : blink);                  /* on = both sensors OK */

        /* silent, unless something is 10 cm or closer to either sensor */
        if (Sonar_Near(left) || Sonar_Near(right))
            Tone(TONE_ERROR_HZ, BUZZ_MS);

        Delay_ms(GAP_MS);
    }
}