;=============================================================================
;  RC car for the RC car website - the motor, speed and sound half, in ARM
;  assembly. STM32F401 (Cortex-M4), Keil uVision 5, Arm syntax (armasm).
;
;  The car is split in two files:
;    Car_bluetooth.c   C: main, the HC-05 link (USART1), reading the commands
;                      and sending the replies
;    Car_motor.s       this file: clock, motors, driving, speed, the sound,
;                      the 1 ms tick and the status light
;    sound_data.s      the sound clip (SONG_PCM and SONG_SAMPLES)
;  plus the usual startup_stm32f401xc.s and system_stm32f4xx.c.
;
;  Routines the C file calls (the normal Arm rules: arguments in r0-r3, the
;  result in r0; r4-r11 are kept):
;    System_Init, Motor_Init, Audio_Init, Led_Init      set-up, in this order
;    Drive_Set(mode)      -> 1 if the car changed what it does, 0 if not
;    Drive_Update()       -> 1 if the car stopped by itself (no signal for 1 s)
;    Speed_Up, Speed_Down, Speed_Max() -> millivolts
;    Motor_VoltageToCCR(millivolts)    -> PWM value 0..1000
;    Audio_PlayClip, Led_Update
;    Audio_Tone(half)  a beep: a square wave that flips every `half` samples
;                      (8000 / (2 x half) Hz: 2 = 2000 Hz, 5 = 800 Hz). It
;                      replaces the clip until Audio_ToneOff or Audio_PlayClip.
;    Audio_ToneOff     silence
;  Variables the C file uses: ms_ticks, speed_mv, last_rx_ms.
;
;  Voltages are in millivolts (2.5 V = 2500), so no floating point is needed.
;
;  Status light (the board's blue LED on PC13):
;    a short blink every second   the program is running
;    on for 0.3 s                 a Bluetooth byte arrived
;    never lights                 the program is not running
;
;  Pins (unchanged):
;    PA0  TIM2_CH1  ENA, left motor speed     PB10 IN1   PB2 IN2  left motor
;    PA1  TIM2_CH2  ENB, right motor speed    PB1  IN3   PB0 IN4  right motor
;    PA7  TIM3_CH2  speaker                   PC13 status light
;    (PA9 / PA10, the HC-05, are set up by Car_bluetooth.c)
;=============================================================================

; =========================================================
;  MOTOR CONFIGURATION  (millivolts)
; =========================================================

MOTOR_MAX_MV            EQU     6000        ; 6.0 V
MOTOR_SUPPLY_MV         EQU     7400        ; 7.4 V, 2x 18650 nominal
H_BRIDGE_DROP_MV        EQU     2000        ; 2.0 V

SPEED_MIN_MV            EQU     2500        ; slowest speed, used at power-up (46%)
SPEED_STEP_MV           EQU     500         ; one press of speed boost / slow down
TURN_MV                 EQU     3000        ; turning needs more push than rolling

REVERSE_BRAKE_MS        EQU     300         ; brake time before changing direction
SIGNAL_TIMEOUT_MS       EQU     1000        ; stop if the phone goes silent

PWM_TIMER_PERIOD        EQU     999

SYSTEM_CLOCK_HZ         EQU     16000000    ; HSI, selected in System_Init

LED_PIN                 EQU     13          ; PC13, the board's blue LED (on when LOW)
LED_BLINK_MS            EQU     50          ; heartbeat: on this long ...
LED_PERIOD_MS           EQU     1000        ; ... once per this many ms
LED_RX_MS               EQU     300         ; on this long after a received byte

; =========================================================
;  SPEAKER CONFIGURATION
; =========================================================

SONG_SAMPLE_RATE        EQU     8000        ; samples per second
SPEAKER_PWM_PERIOD      EQU     255         ; 8-bit samples, 62.5 kHz carrier
SPEAKER_SILENCE         EQU     128         ; midpoint of an 8-bit sample

; =========================================================
;  DRIVE MODES (DriveMode in the C version)
; =========================================================

DRIVE_STOP              EQU     0
DRIVE_FORWARD           EQU     1
DRIVE_BACKWARD          EQU     2
DRIVE_LEFT              EQU     3
DRIVE_RIGHT             EQU     4

; =========================================================
;  REGISTER ADDRESSES (from the STM32F401 reference manual)
; =========================================================

RCC_BASE                EQU     0x40023800
RCC_CR                  EQU     RCC_BASE + 0x00
RCC_CFGR                EQU     RCC_BASE + 0x08
RCC_AHB1ENR             EQU     RCC_BASE + 0x30
RCC_APB1ENR             EQU     RCC_BASE + 0x40

GPIOA_BASE              EQU     0x40020000
GPIOB_BASE              EQU     0x40020400
GPIOC_BASE              EQU     0x40020800
GPIO_MODER              EQU     0x00        ; offsets inside a GPIO port
GPIO_OTYPER             EQU     0x04
GPIO_PUPDR              EQU     0x0C
GPIO_BSRR               EQU     0x18
GPIO_AFRL               EQU     0x20
GPIO_AFRH               EQU     0x24

TIM2_BASE               EQU     0x40000000
TIM3_BASE               EQU     0x40000400
TIM4_BASE               EQU     0x40000800
TIM_CR1                 EQU     0x00        ; offsets inside a timer
TIM_DIER                EQU     0x0C
TIM_SR                  EQU     0x10
TIM_EGR                 EQU     0x14
TIM_CCMR1               EQU     0x18
TIM_CCER                EQU     0x20
TIM_PSC                 EQU     0x28
TIM_ARR                 EQU     0x2C
TIM_CCR1                EQU     0x34
TIM_CCR2                EQU     0x38

NVIC_ISER0              EQU     0xE000E100  ; interrupts 0-31
TIM4_IRQ                EQU     30

; =========================================================
;  STATE
; =========================================================

        AREA    |.data|, DATA, READWRITE, ALIGN=2

ms_ticks        DCD     0               ; volatile: changed by SysTick_Handler
drive_mode      DCD     DRIVE_STOP      ; what the phone asked for last
last_command_ms DCD     0
wheels_backward DCD     0               ; last direction the wheels turned
last_moved_ms   DCD     0               ; when they were last driven
brake_active    DCD     0               ; braking before a direction change
speed_mv        DCD     SPEED_MIN_MV    ; speed_voltage in the C version
sample_idx      DCD     0               ; next sample of the clip to play
is_playing      DCD     0
tone_half       DCD     0               ; 0 = no tone, else samples per half wave
tone_count      DCD     0
tone_level      DCD     0               ; 0 or 255
last_rx_ms      DCD     0               ; set by the C receive interrupt

        EXPORT  ms_ticks
        EXPORT  speed_mv
        EXPORT  last_rx_ms

; =========================================================
;  CODE
; =========================================================

        AREA    |.text|, CODE, READONLY, ALIGN=2
        THUMB
        PRESERVE8

        IMPORT  SystemCoreClock         ; in system_stm32f4xx.c
        IMPORT  SONG_PCM                ; in sound_data.s
        IMPORT  SONG_SAMPLES

        EXPORT  SysTick_Handler
        EXPORT  TIM4_IRQHandler
        EXPORT  System_Init
        EXPORT  Motor_Init
        EXPORT  Audio_Init
        EXPORT  Audio_PlayClip
        EXPORT  Audio_Tone
        EXPORT  Audio_ToneOff
        EXPORT  Led_Init
        EXPORT  Led_Update
        EXPORT  Drive_Set
        EXPORT  Drive_Update
        EXPORT  Speed_Up
        EXPORT  Speed_Down
        EXPORT  Speed_Max
        EXPORT  Motor_VoltageToCCR

; =========================================================
;  SYSTICK (1 ms tick for all timing)
; =========================================================

SysTick_Handler PROC
        LDR     r0, =ms_ticks
        LDR     r1, [r0]
        ADDS    r1, r1, #1
        STR     r1, [r0]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  SYSTEM INITIALIZATION
;  Must be called first: everything below relies on it.
; =========================================================

System_Init PROC
        ; Enable the FPU, as the C version did (CPACR: full access to CP10, CP11)
        LDR     r0, =0xE000ED88
        LDR     r1, [r0]
        ORR     r1, r1, #(0xF << 20)
        STR     r1, [r0]
        DSB
        ISB

        ; Run from the 16 MHz internal oscillator (HSI)
        LDR     r0, =RCC_CR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 0)               ; HSION
        STR     r1, [r0]
System_Init_wait_hsi
        LDR     r1, [r0]
        TST     r1, #(1 << 1)                   ; HSIRDY
        BEQ     System_Init_wait_hsi

        LDR     r0, =RCC_CFGR
        LDR     r1, [r0]
        BIC     r1, r1, #(3 << 0)               ; SYSCLK = HSI
        STR     r1, [r0]
System_Init_wait_switch
        LDR     r1, [r0]
        TST     r1, #(3 << 2)                   ; wait until the switch is done
        BNE     System_Init_wait_switch

        ; No AHB, APB1 or APB2 division, so TIM2 and USART1 also get 16 MHz
        LDR     r1, [r0]
        LDR     r2, =((0xF << 4) :OR: (7 << 10) :OR: (7 << 13))
        BIC     r1, r1, r2
        STR     r1, [r0]

        LDR     r0, =SystemCoreClock
        LDR     r1, =SYSTEM_CLOCK_HZ
        STR     r1, [r0]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  GPIO INITIALIZATION
; =========================================================

GPIO_Init PROC
        LDR     r0, =RCC_AHB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #((1 << 0) :OR: (1 << 1))  ; GPIOA, GPIOB
        STR     r1, [r0]
        LDR     r1, [r0]                        ; wait for the clock to be active

        ; PA0 = TIM2_CH1 (ENA), PA1 = TIM2_CH2 (ENB), both AF1
        LDR     r0, =GPIOA_BASE
        LDR     r1, [r0, #GPIO_MODER]
        BIC     r1, r1, #(0xF << 0)
        ORR     r1, r1, #(0xA << 0)
        STR     r1, [r0, #GPIO_MODER]

        LDR     r1, [r0, #GPIO_AFRL]
        BIC     r1, r1, #(0xFF << 0)
        ORR     r1, r1, #(0x11 << 0)
        STR     r1, [r0, #GPIO_AFRL]

        ; PB0 (IN4), PB1 (IN3), PB2 (IN2), PB10 (IN1) = general-purpose outputs
        LDR     r0, =GPIOB_BASE
        LDR     r1, [r0, #GPIO_MODER]
        LDR     r2, =((3 << 0) :OR: (3 << 2) :OR: (3 << 4) :OR: (3 << 20))
        BIC     r1, r1, r2
        LDR     r2, =((1 << 0) :OR: (1 << 2) :OR: (1 << 4) :OR: (1 << 20))
        ORR     r1, r1, r2
        STR     r1, [r0, #GPIO_MODER]

        LDR     r1, [r0, #GPIO_OTYPER]          ; push-pull
        LDR     r2, =((1 << 0) :OR: (1 << 1) :OR: (1 << 2) :OR: (1 << 10))
        BIC     r1, r1, r2
        STR     r1, [r0, #GPIO_OTYPER]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  PWM INITIALIZATION
; =========================================================

PWM_Init PROC
        LDR     r0, =RCC_APB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 0)               ; TIM2
        STR     r1, [r0]
        LDR     r1, [r0]                        ; wait for the clock to be active

        ; TIM2 clock = 16 MHz (set in System_Init), so PWM = 1 kHz
        LDR     r0, =TIM2_BASE
        MOVS    r1, #15
        STR     r1, [r0, #TIM_PSC]
        LDR     r1, =PWM_TIMER_PERIOD
        STR     r1, [r0, #TIM_ARR]

        ; PWM Mode 1 with preload on channel 1 (left) and channel 2 (right)
        LDR     r1, [r0, #TIM_CCMR1]
        BIC     r1, r1, #(7 << 4)
        ORR     r1, r1, #((6 << 4) :OR: (1 << 3))
        BIC     r1, r1, #(7 << 12)
        ORR     r1, r1, #((6 << 12) :OR: (1 << 11))
        STR     r1, [r0, #TIM_CCMR1]

        ; Enable channels 1 and 2
        LDR     r1, [r0, #TIM_CCER]
        ORR     r1, r1, #((1 << 0) :OR: (1 << 4))
        STR     r1, [r0, #TIM_CCER]

        MOVS    r1, #0
        STR     r1, [r0, #TIM_CCR1]
        STR     r1, [r0, #TIM_CCR2]

        ; Enable ARR preload
        LDR     r1, [r0, #TIM_CR1]
        ORR     r1, r1, #(1 << 7)
        STR     r1, [r0, #TIM_CR1]

        ; Generate update event
        LDR     r1, [r0, #TIM_EGR]
        ORR     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_EGR]

        ; Start timer
        LDR     r1, [r0, #TIM_CR1]
        ORR     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_CR1]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  MOTOR DIRECTION
;  Left:  IN1 = PB10, IN2 = PB2
;  Right: IN3 = PB1,  IN4 = PB0
; =========================================================

Motor_Forward PROC
        LDR     r0, =GPIOB_BASE
        ; Left motor: IN1 low, IN2 high
        LDR     r1, =(1 << (10 + 16))
        STR     r1, [r0, #GPIO_BSRR]
        MOVS    r1, #(1 << 2)
        STR     r1, [r0, #GPIO_BSRR]
        ; Right motor: IN3 low, IN4 high
        LDR     r1, =(1 << (1 + 16))
        STR     r1, [r0, #GPIO_BSRR]
        MOVS    r1, #(1 << 0)
        STR     r1, [r0, #GPIO_BSRR]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

Motor_Backward PROC
        LDR     r0, =GPIOB_BASE
        ; Left motor: IN1 high, IN2 low
        MOV     r1, #(1 << 10)
        STR     r1, [r0, #GPIO_BSRR]
        LDR     r1, =(1 << (2 + 16))
        STR     r1, [r0, #GPIO_BSRR]
        ; Right motor: IN3 high, IN4 low
        MOVS    r1, #(1 << 1)
        STR     r1, [r0, #GPIO_BSRR]
        LDR     r1, =(1 << (0 + 16))
        STR     r1, [r0, #GPIO_BSRR]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Brake = both inputs low with the enable pin fully on. The H-bridge then
; shorts the motor, which holds the wheel instead of letting it coast.
Motor_BrakeLeft PROC
        LDR     r0, =GPIOB_BASE
        LDR     r1, =((1 << (10 + 16)) :OR: (1 << (2 + 16)))
        STR     r1, [r0, #GPIO_BSRR]
        LDR     r0, =TIM2_BASE
        LDR     r1, =(PWM_TIMER_PERIOD + 1)
        STR     r1, [r0, #TIM_CCR1]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

Motor_BrakeRight PROC
        LDR     r0, =GPIOB_BASE
        LDR     r1, =((1 << (1 + 16)) :OR: (1 << (0 + 16)))
        STR     r1, [r0, #GPIO_BSRR]
        LDR     r0, =TIM2_BASE
        LDR     r1, =(PWM_TIMER_PERIOD + 1)
        STR     r1, [r0, #TIM_CCR2]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  MOTOR VOLTAGE CONTROL
; =========================================================

; r0 = millivolts  ->  r0 = PWM compare value (0 .. PWM_TIMER_PERIOD + 1)
Motor_VoltageToCCR PROC
        ; Maximum effective motor voltage: 6 V
        LDR     r1, =MOTOR_MAX_MV
        CMP     r0, r1
        BLS     Motor_VoltageToCCR_ok
        MOV     r0, r1
Motor_VoltageToCCR_ok
        ; duty = voltage / (supply - H-bridge drop), at most 100 %
        LDR     r1, =(PWM_TIMER_PERIOD + 1)
        MUL     r0, r0, r1
        LDR     r2, =(MOTOR_SUPPLY_MV - H_BRIDGE_DROP_MV)
        UDIV    r0, r0, r2
        CMP     r0, r1
        BLS     Motor_VoltageToCCR_done
        MOV     r0, r1
Motor_VoltageToCCR_done
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Drive each wheel independently: r0 = left millivolts, r1 = right millivolts
Motor_ApplyVoltage PROC
        PUSH    {r4, lr}
        MOV     r4, r1
        BL      Motor_VoltageToCCR
        LDR     r1, =TIM2_BASE
        STR     r0, [r1, #TIM_CCR1]
        MOV     r0, r4
        BL      Motor_VoltageToCCR
        LDR     r1, =TIM2_BASE
        STR     r0, [r1, #TIM_CCR2]
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  DRIVING
; =========================================================

; Set both wheels to match drive_mode
Drive_Apply PROC
        PUSH    {r4, lr}
        LDR     r0, =drive_mode
        LDR     r4, [r0]

        CMP     r4, #DRIVE_FORWARD
        BEQ     Drive_Apply_forward
        CMP     r4, #DRIVE_BACKWARD
        BEQ     Drive_Apply_backward
        CMP     r4, #DRIVE_LEFT
        BEQ     Drive_Apply_turn
        CMP     r4, #DRIVE_RIGHT
        BEQ     Drive_Apply_turn

        ; DRIVE_STOP (and anything else): brake both wheels
        BL      Motor_BrakeLeft
        BL      Motor_BrakeRight
        POP     {r4, pc}

Drive_Apply_forward
        BL      Motor_Forward
        B       Drive_Apply_speed

Drive_Apply_backward
        BL      Motor_Backward
Drive_Apply_speed
        LDR     r0, =speed_mv
        LDR     r0, [r0]
        MOV     r1, r0
        BL      Motor_ApplyVoltage
        POP     {r4, pc}

Drive_Apply_turn                                ; one wheel brakes, the other drives
        BL      Motor_Forward
        LDR     r0, =TURN_MV
        MOV     r1, r0
        BL      Motor_ApplyVoltage
        CMP     r4, #DRIVE_LEFT
        BNE     Drive_Apply_right
        BL      Motor_BrakeLeft                 ; left wheel brakes, right wheel drives
        POP     {r4, pc}
Drive_Apply_right
        BL      Motor_BrakeRight                ; right wheel brakes, left wheel drives
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Start a movement, or stop. r0 = mode  ->  r0 = 0 if the car was already
; doing this, 1 if it changed. Reversing works from standstill: no speed has
; to be set first.
Drive_Set PROC
        PUSH    {r4-r6, lr}
        MOV     r4, r0                          ; r4 = mode
        MOVS    r5, #0                          ; r5 = backward
        CMP     r4, #DRIVE_BACKWARD
        BNE     Drive_Set_dir_known
        MOVS    r5, #1
Drive_Set_dir_known
        LDR     r6, =ms_ticks
        LDR     r0, [r6]
        LDR     r1, =last_command_ms
        STR     r0, [r1]                        ; last_command_ms = ms_ticks

        LDR     r1, =drive_mode
        LDR     r2, [r1]
        CMP     r2, r4
        BNE     Drive_Set_changed
        MOVS    r0, #0                          ; already doing this
        POP     {r4-r6, pc}

Drive_Set_changed
        ; if (drive_mode != DRIVE_STOP && !brake_active) last_moved_ms = ms_ticks
        CMP     r2, #DRIVE_STOP
        BEQ     Drive_Set_moved_done
        LDR     r0, =brake_active
        LDR     r0, [r0]
        CBNZ    r0, Drive_Set_moved_done
        LDR     r0, [r6]
        LDR     r3, =last_moved_ms
        STR     r0, [r3]
Drive_Set_moved_done
        STR     r4, [r1]                        ; drive_mode = mode

        ; Switching straight between forward and backward draws a very high
        ; current, so the wheels brake first if they were just turning the
        ; other way:
        ; brake_active = mode != STOP && backward != wheels_backward &&
        ;                ms_ticks - last_moved_ms < REVERSE_BRAKE_MS
        MOVS    r0, #0
        CMP     r4, #DRIVE_STOP
        BEQ     Drive_Set_brake_known
        LDR     r1, =wheels_backward
        LDR     r1, [r1]
        CMP     r5, r1
        BEQ     Drive_Set_brake_known
        LDR     r1, [r6]
        LDR     r2, =last_moved_ms
        LDR     r2, [r2]
        SUBS    r1, r1, r2
        CMP     r1, #REVERSE_BRAKE_MS
        BHS     Drive_Set_brake_known
        MOVS    r0, #1
Drive_Set_brake_known
        LDR     r1, =brake_active
        STR     r0, [r1]
        CBZ     r0, Drive_Set_go

        BL      Motor_BrakeLeft
        BL      Motor_BrakeRight
        MOVS    r0, #1
        POP     {r4-r6, pc}

Drive_Set_go
        CMP     r4, #DRIVE_STOP
        BEQ     Drive_Set_apply
        LDR     r1, =wheels_backward
        STR     r5, [r1]                        ; wheels_backward = backward
Drive_Set_apply
        BL      Drive_Apply
        MOVS    r0, #1
        POP     {r4-r6, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; The fastest speed the battery can deliver  ->  r0 = millivolts
Speed_Max PROC
        LDR     r0, =(MOTOR_SUPPLY_MV - H_BRIDGE_DROP_MV)
        LDR     r1, =MOTOR_MAX_MV
        CMP     r0, r1
        BLS     Speed_Max_done
        MOV     r0, r1
Speed_Max_done
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; r0 = new speed in millivolts
Speed_Set PROC
        PUSH    {r4, lr}
        LDR     r1, =speed_mv
        STR     r0, [r1]

        ; Use the new speed at once if the car is moving
        LDR     r1, =drive_mode
        LDR     r1, [r1]
        CMP     r1, #DRIVE_STOP
        BEQ     Speed_Set_done
        LDR     r1, =brake_active
        LDR     r1, [r1]
        CBNZ    r1, Speed_Set_done
        BL      Drive_Apply
Speed_Set_done
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; One step faster. It changes the speed but never starts a standing car.
Speed_Up PROC
        PUSH    {r4, lr}
        LDR     r4, =speed_mv
        LDR     r4, [r4]
        ADD     r4, r4, #SPEED_STEP_MV          ; faster
        BL      Speed_Max
        CMP     r4, r0
        BHI     Speed_Up_set                    ; faster than the maximum: use the maximum
        MOV     r0, r4
Speed_Up_set
        BL      Speed_Set
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; One step slower, down to the slowest speed
Speed_Down PROC
        LDR     r0, =SPEED_MIN_MV               ; slower
        LDR     r1, =speed_mv
        LDR     r1, [r1]
        SUBS    r1, r1, #10                     ; speed - 0.01 V

        ; Find the step just below the current speed
Speed_Down_loop
        ADD     r2, r0, #SPEED_STEP_MV
        CMP     r2, r1
        BHS     Speed_Down_set
        MOV     r0, r2
        B       Speed_Down_loop
Speed_Down_set
        B       Speed_Set                       ; Speed_Set(slower) returns for us
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Call every main-loop pass.  ->  r0 = 1 if the car stopped because the
; phone went silent, else 0.
Drive_Update PROC
        PUSH    {r4, lr}
        LDR     r4, =ms_ticks

        ; if (brake_active && ms_ticks - last_moved_ms >= REVERSE_BRAKE_MS)
        LDR     r0, =brake_active
        LDR     r0, [r0]
        CBZ     r0, Drive_Update_timeout
        LDR     r0, [r4]
        LDR     r1, =last_moved_ms
        LDR     r1, [r1]
        SUBS    r0, r0, r1
        CMP     r0, #REVERSE_BRAKE_MS
        BLO     Drive_Update_timeout
        LDR     r0, =brake_active
        MOVS    r1, #0
        STR     r1, [r0]                        ; brake_active = 0
        LDR     r0, =drive_mode
        LDR     r0, [r0]
        MOVS    r1, #0
        CMP     r0, #DRIVE_BACKWARD
        BNE     Drive_Update_dir
        MOVS    r1, #1
Drive_Update_dir
        LDR     r0, =wheels_backward
        STR     r1, [r0]                        ; wheels_backward = (mode == BACKWARD)
        BL      Drive_Apply

Drive_Update_timeout
        ; if (drive_mode != DRIVE_STOP && ms_ticks - last_command_ms >= SIGNAL_TIMEOUT_MS)
        LDR     r0, =drive_mode
        LDR     r0, [r0]
        CMP     r0, #DRIVE_STOP
        BEQ     Drive_Update_none
        LDR     r0, [r4]
        LDR     r1, =last_command_ms
        LDR     r1, [r1]
        SUBS    r0, r0, r1
        CMP     r0, #SIGNAL_TIMEOUT_MS
        BLO     Drive_Update_none
        MOVS    r0, #DRIVE_STOP
        BL      Drive_Set
        MOVS    r0, #1
        POP     {r4, pc}
Drive_Update_none
        MOVS    r0, #0
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  SPEAKER (PA7 = TIM3_CH2)
;  TIM3 makes the 62.5 kHz PWM, TIM4 loads a new sample 8000 times
;  per second. The clip plays in the background, so driving and
;  Bluetooth keep working while it plays.
; =========================================================

Audio_Init PROC
        LDR     r0, =RCC_AHB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 0)               ; GPIOA
        STR     r1, [r0]
        LDR     r0, =RCC_APB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #((1 << 1) :OR: (1 << 2))  ; TIM3, TIM4
        STR     r1, [r0]
        LDR     r1, [r0]                        ; wait for the clocks to be active

        ; PA7 = TIM3_CH2 (AF2)
        LDR     r0, =GPIOA_BASE
        LDR     r1, [r0, #GPIO_MODER]
        BIC     r1, r1, #(3 << 14)
        ORR     r1, r1, #(2 << 14)
        STR     r1, [r0, #GPIO_MODER]
        LDR     r1, [r0, #GPIO_AFRL]
        BIC     r1, r1, #(0xF << 28)
        ORR     r1, r1, #(2 << 28)
        STR     r1, [r0, #GPIO_AFRL]

        ; TIM3: 16 MHz / 256 = 62.5 kHz
        LDR     r0, =TIM3_BASE
        MOVS    r1, #0
        STR     r1, [r0, #TIM_PSC]
        MOVS    r1, #SPEAKER_PWM_PERIOD
        STR     r1, [r0, #TIM_ARR]
        MOVS    r1, #SPEAKER_SILENCE
        STR     r1, [r0, #TIM_CCR2]
        LDR     r1, =((6 << 12) :OR: (1 << 11))    ; channel 2 PWM mode 1 + preload
        STR     r1, [r0, #TIM_CCMR1]
        MOVS    r1, #(1 << 4)                   ; enable channel 2
        STR     r1, [r0, #TIM_CCER]
        MOVS    r1, #((1 << 7) :OR: (1 << 0))      ; ARR preload, start timer
        STR     r1, [r0, #TIM_CR1]

        ; TIM4: 16 MHz / 2000 = 8000 Hz, started by Audio_PlayClip
        LDR     r0, =TIM4_BASE
        MOVS    r1, #0
        STR     r1, [r0, #TIM_PSC]
        LDR     r1, =((SYSTEM_CLOCK_HZ / SONG_SAMPLE_RATE) - 1)
        STR     r1, [r0, #TIM_ARR]
        MOVS    r1, #(1 << 0)                   ; update interrupt
        STR     r1, [r0, #TIM_DIER]
        LDR     r0, =NVIC_ISER0                 ; NVIC_EnableIRQ(TIM4_IRQn)
        LDR     r1, =(1 << TIM4_IRQ)
        STR     r1, [r0]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Play the clip from the beginning (restarts it if it is already playing)
Audio_PlayClip PROC
        LDR     r0, =tone_half                  ; the clip replaces any tone
        MOVS    r1, #0
        STR     r1, [r0]
        LDR     r0, =sample_idx
        MOVS    r1, #0
        STR     r1, [r0]
        LDR     r0, =is_playing
        MOVS    r1, #1
        STR     r1, [r0]
        LDR     r0, =TIM4_BASE
        LDR     r1, [r0, #TIM_CR1]
        ORR     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_CR1]
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; Start a tone: r0 = samples per half wave (8000 / (2 x r0) Hz).
; It replaces the clip.
Audio_Tone PROC
        LDR     r1, =is_playing
        MOVS    r2, #0
        STR     r2, [r1]                        ; the clip stops
        LDR     r1, =tone_count
        STR     r2, [r1]
        LDR     r1, =tone_level
        STR     r2, [r1]
        LDR     r1, =tone_half
        STR     r0, [r1]
        LDR     r0, =TIM4_BASE                  ; 8000 samples per second
        LDR     r1, [r0, #TIM_CR1]
        ORR     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_CR1]
        BX      lr
        ENDP
        LTORG

; Silence: stop the tone (and the clip)
Audio_ToneOff PROC
        LDR     r0, =tone_half
        MOVS    r1, #0
        STR     r1, [r0]
        LDR     r0, =is_playing
        STR     r1, [r0]
        LDR     r0, =TIM4_BASE
        LDR     r1, [r0, #TIM_CR1]
        BIC     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_CR1]
        LDR     r0, =TIM3_BASE
        MOVS    r1, #SPEAKER_SILENCE
        STR     r1, [r0, #TIM_CCR2]
        BX      lr
        ENDP
        LTORG

; Runs 8000 times per second while the clip or a tone is playing
TIM4_IRQHandler PROC
        LDR     r0, =TIM4_BASE
        LDR     r1, [r0, #TIM_SR]
        TST     r1, #(1 << 0)
        BEQ     TIM4_IRQHandler_done
        BIC     r1, r1, #(1 << 0)               ; clear the update flag
        STR     r1, [r0, #TIM_SR]

        ; a tone: flip between 0 and 255 every tone_half samples
        LDR     r1, =tone_half
        LDR     r1, [r1]
        CBZ     r1, TIM4_IRQHandler_clip
        LDR     r2, =tone_count
        LDR     r3, [r2]
        ADDS    r3, r3, #1
        CMP     r3, r1
        BLO     TIM4_IRQHandler_count
        MOVS    r3, #0
        LDR     r1, =tone_level
        LDR     r12, [r1]
        EOR     r12, r12, #255
        STR     r12, [r1]
        LDR     r1, =TIM3_BASE
        STR     r12, [r1, #TIM_CCR2]
TIM4_IRQHandler_count
        STR     r3, [r2]
        BX      lr

TIM4_IRQHandler_clip

        ; if (is_playing && sample_idx < SONG_SAMPLES)
        LDR     r1, =is_playing
        LDR     r1, [r1]
        CBZ     r1, TIM4_IRQHandler_end
        LDR     r1, =sample_idx
        LDR     r2, [r1]
        LDR     r3, =SONG_SAMPLES
        LDR     r3, [r3]
        CMP     r2, r3
        BHS     TIM4_IRQHandler_end
        LDR     r3, =SONG_PCM
        LDRB    r3, [r3, r2]                    ; SONG_PCM[sample_idx]
        ADDS    r2, r2, #1
        STR     r2, [r1]                        ; sample_idx++
        LDR     r0, =TIM3_BASE
        STR     r3, [r0, #TIM_CCR2]
        BX      lr

TIM4_IRQHandler_end                             ; end of the clip: back to silence
        LDR     r1, =is_playing
        MOVS    r2, #0
        STR     r2, [r1]
        LDR     r1, =TIM3_BASE
        MOVS    r2, #SPEAKER_SILENCE
        STR     r2, [r1, #TIM_CCR2]
        LDR     r0, =TIM4_BASE
        LDR     r1, [r0, #TIM_CR1]
        BIC     r1, r1, #(1 << 0)
        STR     r1, [r0, #TIM_CR1]
TIM4_IRQHandler_done
        BX      lr
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

; =========================================================
;  STATUS LIGHT (PC13, the board's blue LED, on when LOW)
; =========================================================

Led_Init PROC
        LDR     r0, =RCC_AHB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 2)               ; GPIOC
        STR     r1, [r0]
        LDR     r1, [r0]                        ; wait for the clock to be active
        LDR     r0, =GPIOC_BASE
        MOV     r1, #(1 << LED_PIN)             ; off (high) first
        STR     r1, [r0, #GPIO_BSRR]
        LDR     r1, [r0, #GPIO_MODER]
        BIC     r1, r1, #(3 << (LED_PIN * 2))
        ORR     r1, r1, #(1 << (LED_PIN * 2))   ; output
        STR     r1, [r0, #GPIO_MODER]
        BX      lr
        ENDP
        LTORG

; Call every main-loop pass: on for a moment after each received byte,
; otherwise a short blink once a second
Led_Update PROC
        LDR     r0, =ms_ticks
        LDR     r0, [r0]
        LDR     r1, =last_rx_ms
        LDR     r1, [r1]
        SUBS    r1, r0, r1
        CMP     r1, #LED_RX_MS
        BLO     Led_Update_on                   ; a byte arrived just now
        LDR     r1, =LED_PERIOD_MS
        UDIV    r2, r0, r1
        MLS     r2, r2, r1, r0                  ; ms_ticks % 1000
        CMP     r2, #LED_BLINK_MS
        BLO     Led_Update_on
        LDR     r0, =GPIOC_BASE
        MOV     r1, #(1 << LED_PIN)             ; off: PC13 high
        STR     r1, [r0, #GPIO_BSRR]
        BX      lr
Led_Update_on
        LDR     r0, =GPIOC_BASE
        MOV     r1, #(1 << (LED_PIN + 16))      ; on: PC13 low
        STR     r1, [r0, #GPIO_BSRR]
        BX      lr
        ENDP
        LTORG

; =========================================================
;  MOTOR INITIALIZATION
; =========================================================

Motor_Init PROC
        PUSH    {r4, lr}
        BL      GPIO_Init
        BL      PWM_Init
        BL      Drive_Apply                     ; drive_mode starts as DRIVE_STOP
        POP     {r4, pc}
        ENDP
        LTORG                                   ; constants for the LDR rX, =... above

        ALIGN
        END