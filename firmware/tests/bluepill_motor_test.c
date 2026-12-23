/* Blue Pill (STM32F103C8) H-bridge test: no Bluetooth, no speaker.
   ENA = PA0 (TIM2_CH1), ENB = PA1 (TIM2_CH2)
   IN1 = PA6, IN2 = PA5 (left)    IN3 = PA4, IN4 = PA3 (right) */

#include "stm32f10x.h"

#define IN1_PIN   6
#define IN2_PIN   5
#define IN3_PIN   4
#define IN4_PIN   3

#define PWM_TOP   999      /* timer runs at 1 MHz, / 1000 = 1 kHz PWM */
#define SPEED     700      /* 70% duty, out of 1000 */

static void delay_ms(uint32_t ms)
{
    // SysTick on the core clock: SystemCoreClock / 1000 ticks = 1 ms
    SysTick->LOAD = (SystemCoreClock / 1000) - 1;
    SysTick->VAL  = 0;
    SysTick->CTRL = (1 << 2) | (1 << 0);        // core clock, enabled, no interrupt

    while (ms--)
        while (!(SysTick->CTRL & (1 << 16)));   // COUNTFLAG set every 1 ms
}

static void gpio_init(void)
{
    RCC->APB2ENR |= (1 << 2);                   // GPIOA clock

    // PA0, PA1 = alternate function push-pull (PWM)
    GPIOA->CRL &= ~((0xFu << 0) | (0xFu << 4));
    GPIOA->CRL |=  ((0xBu << 0) | (0xBu << 4));

    // PA3, PA4, PA5, PA6 = general-purpose push-pull outputs
    GPIOA->CRL &= ~((0xFu << 12) | (0xFu << 16) | (0xFu << 20) | (0xFu << 24));
    GPIOA->CRL |=  ((0x2u << 12) | (0x2u << 16) | (0x2u << 20) | (0x2u << 24));
}

static void pwm_init(void)
{
    RCC->APB1ENR |= (1 << 0);                   // TIM2 clock

    // Timer clock = SystemCoreClock here (72 MHz: APB1 is /2 and timers double it)
    TIM2->PSC  = (SystemCoreClock / 1000000) - 1;   // -> 1 MHz
    TIM2->ARR  = PWM_TOP;
    TIM2->CCR1 = 0;
    TIM2->CCR2 = 0;

    // Channel 1 and 2: PWM mode 1 + preload
    TIM2->CCMR1 = (6 << 4) | (1 << 3) | (6 << 12) | (1 << 11);
    TIM2->CCER  = (1 << 0) | (1 << 4);          // enable both outputs

    TIM2->EGR = (1 << 0);                       // load the registers
    TIM2->CR1 = (1 << 7) | (1 << 0);            // ARR preload, start
}

static void left_forward(void)   { GPIOA->BSRR = (1u << (IN1_PIN + 16)) | (1u << IN2_PIN); }
static void left_backward(void)  { GPIOA->BSRR = (1u << IN1_PIN) | (1u << (IN2_PIN + 16)); }
static void right_forward(void)  { GPIOA->BSRR = (1u << (IN3_PIN + 16)) | (1u << IN4_PIN); }
static void right_backward(void) { GPIOA->BSRR = (1u << IN3_PIN) | (1u << (IN4_PIN + 16)); }

static void left_brake(void)
{
    GPIOA->BSRR = (1u << (IN1_PIN + 16)) | (1u << (IN2_PIN + 16));
    TIM2->CCR1 = PWM_TOP + 1;                   // enable fully on = brake
}

static void right_brake(void)
{
    GPIOA->BSRR = (1u << (IN3_PIN + 16)) | (1u << (IN4_PIN + 16));
    TIM2->CCR2 = PWM_TOP + 1;
}

static void stop_all(void)
{
    left_brake();
    right_brake();
}

int main(void)
{
    gpio_init();
    pwm_init();
    stop_all();
    delay_ms(2000);                             // time to step back

    while (1)
    {
        // Forward
        left_forward();  right_forward();
        TIM2->CCR1 = SPEED;  TIM2->CCR2 = SPEED;
        delay_ms(2000);
        stop_all();      delay_ms(1000);

        // Backward
        left_backward(); right_backward();
        TIM2->CCR1 = SPEED;  TIM2->CCR2 = SPEED;
        delay_ms(2000);
        stop_all();      delay_ms(1000);

        // Left pivot: left wheel brakes, right wheel drives
        right_forward();
        TIM2->CCR2 = SPEED;
        left_brake();
        delay_ms(2000);
        stop_all();      delay_ms(1000);

        // Right pivot: right wheel brakes, left wheel drives
        left_forward();
        TIM2->CCR1 = SPEED;
        right_brake();
        delay_ms(2000);
        stop_all();      delay_ms(3000);
    }
}