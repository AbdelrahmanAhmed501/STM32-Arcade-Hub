/* RC car for the RC car website - the Bluetooth half, in C.
   The same program runs on both cars. Set CAR_ROLE below before building:
     CAR_ROLE_CHASER   car 1: two front ultrasonics, plays the chase game.
                       Build with Car_chase.c.
     CAR_ROLE_ESCAPER  car 2: no sensors. Leave Car_chase.c out of the build.
   In the chase, each player drives their own car from their own phone or
   laptop: both open the same web page and connect to their own car.

   The car is split in these files:
     Car_bluetooth.c   this file: main, the HC-05 link (USART1), reading the
                       commands and sending the replies
     Car_chase.c       the chase game: two front ultrasonics, beeps, "caught"
                       (chaser only)
     Car_motor.s       ARM assembly: clock, motors, driving, speed, the sound,
                       the 1 ms tick and the status light
     sound_data.s      the sound clip

   One byte per command (must match CMD in index.html):
     F  drive forward      D  drive backward
     L  pivot left         R  pivot right
     S  stop
     +  one speed step up, plus the sound      -  one speed step down
     ?  report the speed (the website uses this to check the connection)

   The car moves only while a direction button is held: the website repeats
   the byte and sends S on release. The car also stops by itself if it hears
   nothing for 1 s, for example when the Bluetooth signal is lost. */

#include "stm32f4xx.h"

/* =========================================================
   WHICH CAR
   ========================================================= */

#define CAR_ROLE_CHASER          1
#define CAR_ROLE_ESCAPER         2
#define CAR_ROLE                 CAR_ROLE_CHASER   /* change for car 2 */

/* =========================================================
   CONFIGURATION (the numbers must match Car_motor.s)
   ========================================================= */

#define SYSTEM_CLOCK_HZ          16000000u /* HSI, selected in System_Init */
#define BLUETOOTH_BAUD           9600u     /* HC-05 / HC-06 default */
#define RX_BUFFER_SIZE           32u       /* must be a power of 2 */

#define PWM_TIMER_PERIOD         999u      /* PWM_TIMER_PERIOD in Car_motor.s */
#define SPEED_MIN_MV             2500u     /* SPEED_MIN_MV in Car_motor.s */

/* Drive modes (DRIVE_... in Car_motor.s) */
#define DRIVE_STOP               0u
#define DRIVE_FORWARD            1u
#define DRIVE_BACKWARD           2u
#define DRIVE_LEFT               3u
#define DRIVE_RIGHT              4u


/* =========================================================
   THE ASSEMBLY HALF (Car_motor.s)
   ========================================================= */

extern volatile uint32_t ms_ticks;         /* counts milliseconds */
extern volatile uint32_t speed_mv;         /* current speed, in millivolts */
extern volatile uint32_t last_rx_ms;       /* for the status light */

void     System_Init(void);
void     Motor_Init(void);
void     Audio_Init(void);
void     Audio_PlayClip(void);
void     Led_Init(void);
void     Led_Update(void);
uint32_t Drive_Set(uint32_t mode);         /* 1 if the car changed what it does */
uint32_t Drive_Update(void);               /* 1 if it stopped because of no signal */
void     Speed_Up(void);
void     Speed_Down(void);
uint32_t Speed_Max(void);                  /* millivolts */
uint32_t Motor_VoltageToCCR(uint32_t millivolts);


/* =========================================================
   THE CHASE GAME (Car_chase.c)
   ========================================================= */

#if CAR_ROLE == CAR_ROLE_CHASER
void     Chase_Init(void);
void     Chase_Update(void);
uint32_t Chase_Frozen(void);               /* 1: caught tone playing, don't drive */
uint32_t Chase_SoundBusy(void);            /* 1: the game is using the speaker   */
#define  CAR_READY_TEXT "Chaser car ready for the website\r\n"
#else                                      /* the escaper has no chase sensors   */
static void     Chase_Init(void)      { }
static void     Chase_Update(void)    { }
static uint32_t Chase_Frozen(void)    { return 0; }
static uint32_t Chase_SoundBusy(void) { return 0; }
#define  CAR_READY_TEXT "Escaper car ready for the website\r\n"
#endif


/* =========================================================
   STATE
   ========================================================= */

static volatile char     rx_buffer[RX_BUFFER_SIZE];
static volatile uint32_t rx_head = 0;      /* written by the interrupt */
static uint32_t          rx_tail = 0;      /* read by the main loop */


/* =========================================================
   USART1 INITIALIZATION
   ========================================================= */

void USART1_Init(void)
{
    // Enable GPIOA clock
    RCC->AHB1ENR |= (1 << 0);

    // Enable USART1 clock
    RCC->APB2ENR |= (1 << 4);
    (void)RCC->APB2ENR;            // wait for the clock to be active

    // PA9 and PA10 = Alternate Function
    GPIOA->MODER &= ~(0xF << 18);
    GPIOA->MODER |=  (0xA << 18);

    // AF7 for PA9 and PA10
    GPIOA->AFR[1] &= ~(0xFF << 4);
    GPIOA->AFR[1] |=  (0x77 << 4);

    // Pull-up on PA10 (RX) so a loose wire does not look like data
    GPIOA->PUPDR &= ~(3 << 20);
    GPIOA->PUPDR |=  (1 << 20);

    // Baud rate divider, rounded to nearest (0x0683 for 9600 at 16 MHz)
    USART1->BRR = (SYSTEM_CLOCK_HZ + BLUETOOTH_BAUD / 2) / BLUETOOTH_BAUD;

    // Enable USART, transmitter, receiver and the receive interrupt
    USART1->CR1 = (1 << 13) | (1 << 5) | (1 << 3) | (1 << 2);
    NVIC_EnableIRQ(USART1_IRQn);
}


/* =========================================================
   USART1 TRANSMISSION
   ========================================================= */

void USART1_Write(char c)
{
    // Wait until transmit data register is empty
    while (!(USART1->SR & (1 << 7)));

    USART1->DR = c;
}


/* Send an entire string to Bluetooth */

void USART1_SendString(const char *str)
{
    while (*str)
    {
        USART1_Write(*str);
        str++;
    }
}


/* Send an unsigned number as decimal text */

void USART1_SendNumber(uint32_t number)
{
    if (number >= 10)
        USART1_SendNumber(number / 10);

    USART1_Write('0' + (number % 10));
}


/* Send one byte as hex text, e.g. 0x41 */

void USART1_SendHex(uint8_t byte)
{
    const char digits[] = "0123456789ABCDEF";

    USART1_SendString("0x");
    USART1_Write(digits[byte >> 4]);
    USART1_Write(digits[byte & 0x0F]);
}


/* =========================================================
   USART1 RECEPTION
   ========================================================= */

// Stores every byte as it arrives, so a STOP is never lost while the car is
// busy sending a reply
void USART1_IRQHandler(void)
{
    if (USART1->SR & ((1 << 5) | (1 << 3)))    // byte received, or overrun
    {
        char received = (char)USART1->DR;      // reading DR clears both flags

        rx_buffer[rx_head & (RX_BUFFER_SIZE - 1)] = received;
        rx_head++;
        last_rx_ms = ms_ticks;                 // for the status light
    }
}

// Fetch the next byte. Returns 0 if there is none.
uint8_t USART1_Read(char *received)
{
    // Too far behind: skip to the newest bytes
    if (rx_head - rx_tail > RX_BUFFER_SIZE)
        rx_tail = rx_head - RX_BUFFER_SIZE;

    if (rx_tail == rx_head)
        return 0;

    *received = rx_buffer[rx_tail & (RX_BUFFER_SIZE - 1)];
    rx_tail++;
    return 1;
}


/* =========================================================
   BLUETOOTH COMMAND PROCESSING
   The car acts first and replies afterwards. Repeated bytes from a held
   button are not answered.
   ========================================================= */

static void Bluetooth_Drive(uint32_t mode, const char *reply)
{
    if (Chase_Frozen())            // just caught: the chaser stays braked
    {
        Drive_Set(DRIVE_STOP);
        return;
    }

    if (Drive_Set(mode))
        USART1_SendString(reply);
}

// For example "Speed 46% min". The website reads this line.
static void Bluetooth_ReportSpeed(void)
{
    uint32_t speed = speed_mv;

    USART1_SendString("Speed ");
    USART1_SendNumber((Motor_VoltageToCCR(speed) * 100) / (PWM_TIMER_PERIOD + 1));

    if (speed >= Speed_Max())
        USART1_SendString("% max\r\n");
    else if (speed <= SPEED_MIN_MV)
        USART1_SendString("% min\r\n");
    else
        USART1_SendString("%\r\n");
}

void Bluetooth_ProcessCommand(char command)
{
    switch (command)
    {
    case 'F': Bluetooth_Drive(DRIVE_FORWARD,  "Forward\r\n");    break;
    case 'D': Bluetooth_Drive(DRIVE_BACKWARD, "Backward\r\n");   break;
    case 'L': Bluetooth_Drive(DRIVE_LEFT,     "Left\r\n");       break;
    case 'R': Bluetooth_Drive(DRIVE_RIGHT,    "Right\r\n");      break;

    case 'S':
        Drive_Set(DRIVE_STOP);
        USART1_SendString("Stopped\r\n");
        break;

    case '+':
        Speed_Up();
        if (!Chase_SoundBusy())    // don't cut off the chase beeps
            Audio_PlayClip();
        Bluetooth_ReportSpeed();
        break;

    case '-':
        Speed_Down();
        Bluetooth_ReportSpeed();
        break;

    case '?':
        Bluetooth_ReportSpeed();
        break;

    case '\r':                     // line endings from a terminal app
    case '\n':
        break;

    default:
        USART1_SendString("Unknown command ");
        USART1_SendHex((uint8_t)command);
        USART1_SendString("\r\n");
        break;
    }
}


/* =========================================================
   MAIN
   ========================================================= */

int main(void)
{
    char received;

    System_Init();                 // assembly: clock, FPU

    Motor_Init();                  // assembly: motor pins and PWM

    Audio_Init();                  // assembly: speaker

    USART1_Init();                 // C: the HC-05

    Led_Init();                    // assembly: status light

    Chase_Init();                  // C: the front ultrasonics (chaser only)

    // 1 ms SysTick for all timing
    SysTick_Config(SystemCoreClock / 1000);

    // Sent once at every power-up or reset
    USART1_SendString(CAR_READY_TEXT);

    // Continuously monitor Bluetooth
    while (1)
    {
        Led_Update();

        while (USART1_Read(&received))
            Bluetooth_ProcessCommand(received);

        if (Drive_Update())
            USART1_SendString("No signal, stopped\r\n");

        Chase_Update();
    }
}