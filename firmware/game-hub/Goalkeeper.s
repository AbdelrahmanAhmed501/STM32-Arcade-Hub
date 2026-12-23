;=============================================================================
;  GOALKEEPER - ARM assembly, for the arcade game board
;  STM32F401 (Cortex-M4), Keil uVision 5, Arm syntax (armasm)
;
;  The goal is a small box. At the front, a servo swings a paper goalkeeper
;  from one end of its range to the other, all the time. Behind it, an IR
;  break-beam runs across the whole goal from side to side. A ball that gets
;  past the keeper breaks the beam: that is a goal. Then the keeper stops for
;  1.5 s, an 'A' (one car boost) is sent, and for 8 s no new goal is accepted
;  (the board LED stays lit for those 8 s). The beam must be clear again
;  before the next goal, so a ball resting in the beam counts only once.
;
;  Wiring: servo signal -> PB13, servo + -> 5 V, servo - -> GND.
;          IR module OUT -> PB14 (blocked = HIGH), VCC and GND like the other
;          IR modules. PC13 = the board's blue LED.
;
;  Called from the C board program (arcade_hub.c):
;    gk_init()     once at start-up, after the clock is set. It reads the
;                  real clock, so the servo gets 50 Hz at any clock speed.
;    gk_tick()     every 1 ms, from SysTick_Handler
;    gk_update()   every main-loop pass
;  It uses these from the C program:
;    ms                     milliseconds since power-up (a 32-bit variable)
;    bt_send_text(text)     queue a 0-terminated text for the HC-05, -> 1 if queued
;    bt_send_boost()        queue one 'A' (a car boost)
;    bt_num(dest, value)    write value in decimal at dest, -> the end
;
;  The web page gets "#G,state,goals[,left]\n": state P = playing, W = the
;  8 s timeout after a goal (no goal counts); left = seconds of the timeout
;  left, rounded up. Sent after every goal, every second during a timeout
;  and every 2 s otherwise.
;
;  Routines follow the normal Arm rules (AAPCS): arguments in r0-r3, result
;  in r0, r4-r11 kept. After every routine an LTORG holds its constants.
;=============================================================================

; ---------------------------------------------------------------------------
;  SETTINGS
; ---------------------------------------------------------------------------
GK_MIN_US           EQU     600     ; servo pulse at one end. Most servos: 500..2500;
GK_MAX_US           EQU     2400    ; if yours buzzes at an end, move these inwards
GK_SWEEP_MS         EQU     1200    ; time to swing from one end to the other
GK_BALL_MIN_MS      EQU     3       ; beam blocked this long = a ball (not noise)
GK_CLEAR_MS         EQU     50      ; beam clear this long before the next goal
GK_GOAL_PAUSE_MS    EQU     1500    ; keeper stops this long after a goal
GK_LOCKOUT_MS       EQU     8000    ; no new goal accepted this long after a goal
GK_BOOST_ON_GOAL    EQU     1       ; 1 = every goal is a car boost ('A')
GK_IR               EQU     14      ; PB14, IR module OUT
GK_SERVO            EQU     13      ; PB13, TIM1_CH1N
GK_LED              EQU     13      ; PC13, on when LOW
IR_BLOCKED_LEVEL    EQU     1       ; IR module OUT while the beam is blocked

; ---------------------------------------------------------------------------
;  REGISTERS
; ---------------------------------------------------------------------------
RCC_CFGR            EQU     0x40023808
RCC_AHB1ENR         EQU     0x40023830
RCC_APB2ENR         EQU     0x40023844
GPIOB_BASE          EQU     0x40020400
GPIOC_BASE          EQU     0x40020800
GPIO_MODER          EQU     0x00
GPIO_OTYPER         EQU     0x04
GPIO_PUPDR          EQU     0x0C
GPIO_IDR            EQU     0x10
GPIO_BSRR           EQU     0x18
GPIO_AFRL           EQU     0x20
TIM1_BASE           EQU     0x40010000
TIM_CR1             EQU     0x00
TIM_EGR             EQU     0x14
TIM_CCMR1           EQU     0x18
TIM_CCER            EQU     0x20
TIM_PSC             EQU     0x28
TIM_ARR             EQU     0x2C
TIM_CCR1            EQU     0x34
TIM_BDTR            EQU     0x44

; ---------------------------------------------------------------------------
;  STATE
; ---------------------------------------------------------------------------
        AREA    |.data|, DATA, READWRITE, ALIGN=2

gk_phase            DCD     0       ; ms along the swing (0 .. 2 x GK_SWEEP_MS)
gk_hold_until       DCD     0       ; keeper stopped until then
gk_accept_at        DCD     0       ; goals accepted again from then
gk_block_ms         DCD     0       ; beam blocked for this many ms
gk_clear_ms         DCD     0       ; beam clear for this many ms
gk_armed            DCD     1       ; the beam has been clear: a goal can count
gk_goal             DCD     0       ; event from gk_tick to gk_update
gk_goals            DCD     0       ; goals since power-up
gk_reported_at      DCD     0       ; when the page last got a report
gk_led_until        DCD     0       ; LED lit until then
gk_was_waiting      DCD     0       ; a timeout was running
gk_said_hello       DCD     0       ; first report sent

; ---------------------------------------------------------------------------
;  CODE
; ---------------------------------------------------------------------------
        AREA    |.text|, CODE, READONLY, ALIGN=2
        THUMB
        PRESERVE8

        IMPORT  ms
        IMPORT  SystemCoreClock         ; in system_stm32f4xx.c
        IMPORT  SystemCoreClockUpdate
        IMPORT  bt_send_text
        IMPORT  bt_send_boost
        IMPORT  bt_num

        EXPORT  gk_init
        EXPORT  gk_tick
        EXPORT  gk_update

; -> r0 = 1 during the timeout after a goal, else 0
;    (int32_t)(ms - gk_accept_at) < 0
gk_waiting PROC
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r1, =gk_accept_at
        LDR     r1, [r1]
        SUBS    r0, r0, r1
        LSRS    r0, r0, #31                     ; the sign bit
        BX      lr
        ENDP
        LTORG

; Every 1 ms, from the SysTick interrupt
gk_tick PROC
        PUSH    {r4, lr}
        LDR     r4, =ms

        ; the keeper: a steady swing from end to end, unless it is stopped
        LDR     r0, [r4]
        LDR     r1, =gk_hold_until
        LDR     r1, [r1]
        SUBS    r0, r0, r1
        BMI     gk_tick_position                ; stopped after a goal
        LDR     r1, =gk_phase
        LDR     r2, [r1]
        ADDS    r2, r2, #1
        LDR     r3, =(2 * GK_SWEEP_MS)
        CMP     r2, r3
        BLO     gk_tick_phase_ok
        MOVS    r2, #0                          ; (phase + 1) % (2 x sweep)
gk_tick_phase_ok
        STR     r2, [r1]
gk_tick_position
        ; pos = phase < sweep ? phase : 2 x sweep - phase
        LDR     r1, =gk_phase
        LDR     r2, [r1]
        LDR     r3, =GK_SWEEP_MS
        CMP     r2, r3
        BLO     gk_tick_servo
        LDR     r3, =(2 * GK_SWEEP_MS)
        SUBS    r2, r3, r2
gk_tick_servo
        ; servo pulse = min + (max - min) x pos / sweep
        LDR     r3, =(GK_MAX_US - GK_MIN_US)
        MUL     r2, r2, r3
        LDR     r3, =GK_SWEEP_MS
        UDIV    r2, r2, r3
        LDR     r3, =GK_MIN_US
        ADDS    r2, r2, r3
        LDR     r3, =TIM1_BASE
        STR     r2, [r3, #TIM_CCR1]

        ; the beam
        LDR     r1, =GPIOB_BASE
        LDR     r1, [r1, #GPIO_IDR]
        LSRS    r1, r1, #GK_IR
        AND     r1, r1, #1
        CMP     r1, #IR_BLOCKED_LEVEL
        BNE     gk_tick_clear

        ; blocked
        LDR     r1, =gk_clear_ms
        MOVS    r2, #0
        STR     r2, [r1]                        ; clear_ms = 0
        LDR     r1, =gk_block_ms
        LDR     r2, [r1]
        LDR     r3, =0xFFFF
        CMP     r2, r3
        BHS     gk_tick_blocked
        ADDS    r2, r2, #1
        STR     r2, [r1]                        ; block_ms++ (up to 65535)
gk_tick_blocked
        CMP     r2, #GK_BALL_MIN_MS
        BNE     gk_tick_done                    ; not exactly 3 ms yet / already counted

        ; a ball broke the beam: a goal if armed and not in the timeout
        LDR     r1, =gk_armed
        LDR     r1, [r1]
        CBZ     r1, gk_tick_disarm
        BL      gk_waiting
        CBNZ    r0, gk_tick_disarm
        LDR     r1, =gk_goal
        MOVS    r2, #1
        STR     r2, [r1]                        ; tell gk_update
        LDR     r0, [r4]
        LDR     r2, =GK_GOAL_PAUSE_MS
        ADDS    r1, r0, r2
        LDR     r2, =gk_hold_until
        STR     r1, [r2]                        ; keeper stops
        LDR     r2, =GK_LOCKOUT_MS
        ADDS    r1, r0, r2
        LDR     r2, =gk_accept_at
        STR     r1, [r2]                        ; 8 s before the next goal
gk_tick_disarm
        ; once per ball; a ball during the 8 s must leave the beam before
        ; the next one can count
        LDR     r1, =gk_armed
        MOVS    r2, #0
        STR     r2, [r1]
        B       gk_tick_done

gk_tick_clear
        LDR     r1, =gk_block_ms
        MOVS    r2, #0
        STR     r2, [r1]                        ; block_ms = 0
        LDR     r1, =gk_clear_ms
        LDR     r2, [r1]
        LDR     r3, =0xFFFF
        CMP     r2, r3
        BHS     gk_tick_cleared
        ADDS    r2, r2, #1
        STR     r2, [r1]                        ; clear_ms++ (up to 65535)
gk_tick_cleared
        CMP     r2, #GK_CLEAR_MS
        BLO     gk_tick_done
        LDR     r1, =gk_armed
        MOVS    r2, #1
        STR     r2, [r1]                        ; clear long enough: armed again
gk_tick_done
        POP     {r4, pc}
        ENDP
        LTORG

; Send "#G,state,goals[,left]\n" to the web page
gk_report PROC
        PUSH    {r4-r6, lr}
        SUB     sp, sp, #24                     ; char line[24]
        BL      gk_waiting
        MOV     r5, r0                          ; r5 = waiting
        MOV     r4, sp                          ; r4 = p

        MOVS    r0, #'#'
        STRB    r0, [r4], #1
        MOVS    r0, #'G'
        STRB    r0, [r4], #1
        MOVS    r0, #','
        STRB    r0, [r4], #1
        MOVS    r0, #'P'
        CBZ     r5, gk_report_state
        MOVS    r0, #'W'
gk_report_state
        STRB    r0, [r4], #1
        MOVS    r0, #','
        STRB    r0, [r4], #1

        MOV     r0, r4
        LDR     r1, =gk_goals
        LDR     r1, [r1]
        BL      bt_num                          ; the number of goals
        MOV     r4, r0

        CBZ     r5, gk_report_end
        MOVS    r0, #','
        STRB    r0, [r4], #1
        LDR     r1, =gk_accept_at               ; seconds left, rounded up
        LDR     r1, [r1]
        LDR     r2, =ms
        LDR     r2, [r2]
        SUBS    r1, r1, r2
        LDR     r2, =999
        ADDS    r1, r1, r2
        LDR     r2, =1000
        UDIV    r1, r1, r2
        MOV     r0, r4
        BL      bt_num
        MOV     r4, r0
gk_report_end
        MOVS    r0, #10                         ; '\n'
        STRB    r0, [r4], #1
        MOVS    r0, #0
        STRB    r0, [r4]

        MOV     r0, sp
        BL      bt_send_text
        CBZ     r0, gk_report_done              ; queue full: try again later
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r1, =gk_reported_at
        STR     r0, [r1]
gk_report_done
        ADD     sp, sp, #24
        POP     {r4-r6, pc}
        ENDP
        LTORG

; Every main-loop pass
gk_update PROC
        PUSH    {r4, lr}

        ; the first report, so the page knows the goalkeeper is there
        LDR     r0, =gk_said_hello
        LDR     r1, [r0]
        CBNZ    r1, gk_update_take
        MOVS    r1, #1
        STR     r1, [r0]
        BL      gk_report
gk_update_take
        ; take the goal event (interrupts off for a moment)
        LDR     r0, =gk_goal
        CPSID   i
        LDR     r4, [r0]
        MOVS    r1, #0
        STR     r1, [r0]
        CPSIE   i
        CBZ     r4, gk_update_no_goal

        ; a goal
        LDR     r0, =gk_goals
        LDR     r1, [r0]
        ADDS    r1, r1, #1
        STR     r1, [r0]                        ; goals++
        MOVS    r0, #GK_BOOST_ON_GOAL
        CBZ     r0, gk_update_reported
        BL      bt_send_boost                   ; 'A': one car boost
gk_update_reported
        BL      gk_report                       ; "#G,W,goals,8"
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r1, =GK_LOCKOUT_MS
        ADDS    r0, r0, r1
        LDR     r1, =gk_led_until
        STR     r0, [r1]                        ; LED lit for the 8 s
        LDR     r0, =gk_was_waiting
        MOVS    r1, #1
        STR     r1, [r0]
        B       gk_update_led

gk_update_no_goal
        ; the timeout just ended: tell the page at once ("#G,P,goals")
        LDR     r0, =gk_was_waiting
        LDR     r1, [r0]
        CBZ     r1, gk_update_led
        BL      gk_waiting
        CBNZ    r0, gk_update_led
        LDR     r0, =gk_was_waiting
        MOVS    r1, #0
        STR     r1, [r0]
        BL      gk_report

gk_update_led
        ; LED on (PC13 low) while ms is before led_until
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r1, =gk_led_until
        LDR     r1, [r1]
        LDR     r2, =GPIOC_BASE
        SUBS    r0, r0, r1
        BMI     gk_update_led_on
        MOV     r1, #(1 << GK_LED)              ; off: PC13 high
        STR     r1, [r2, #GPIO_BSRR]
        B       gk_update_periodic
gk_update_led_on
        MOV     r1, #(1 << (GK_LED + 16))       ; on: PC13 low
        STR     r1, [r2, #GPIO_BSRR]

gk_update_periodic
        ; a report every second during a timeout, every 2 s otherwise
        BL      gk_waiting
        LDR     r1, =2000
        CBZ     r0, gk_update_period
        LDR     r1, =1000
gk_update_period
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r2, =gk_reported_at
        LDR     r2, [r2]
        SUBS    r0, r0, r2
        CMP     r0, r1
        BLO     gk_update_done
        BL      gk_report
gk_update_done
        POP     {r4, pc}
        ENDP
        LTORG

; Set up one pin, like pin_setup() in the C program.
;   r0 = port base, r1 = pin, r2 = mode (0 input, 1 output, 2 alternate)
;   r3 = pull (bits 0-3: 0 none, 1 up, 2 down) + open-drain (bits 4-7)
;        + alternate function number (bits 8-11)
gk_pin_setup PROC
        PUSH    {r4-r7}

        ; OTYPER: open-drain bit
        UBFX    r4, r3, #4, #4
        LDR     r5, [r0, #GPIO_OTYPER]
        MOVS    r6, #1
        LSL     r6, r6, r1
        BIC     r5, r5, r6
        LSL     r4, r4, r1
        ORR     r5, r5, r4
        STR     r5, [r0, #GPIO_OTYPER]

        ; PUPDR: pull-up / pull-down, 2 bits per pin
        LSLS    r7, r1, #1
        AND     r4, r3, #0xF
        LDR     r5, [r0, #GPIO_PUPDR]
        MOVS    r6, #3
        LSL     r6, r6, r7
        BIC     r5, r5, r6
        LSL     r4, r4, r7
        ORR     r5, r5, r4
        STR     r5, [r0, #GPIO_PUPDR]

        ; AFR[pin / 8]: alternate function, 4 bits per pin
        LSRS    r6, r1, #3
        LSLS    r6, r6, #2
        ADDS    r6, r6, #GPIO_AFRL              ; offset of AFRL or AFRH
        AND     r7, r1, #7
        LSLS    r7, r7, #2
        UBFX    r4, r3, #8, #4
        LDR     r5, [r0, r6]
        MOV     r12, #0xF
        LSL     r12, r12, r7
        BIC     r5, r5, r12
        LSL     r4, r4, r7
        ORR     r5, r5, r4
        STR     r5, [r0, r6]

        ; MODER: mode, 2 bits per pin
        LSLS    r7, r1, #1
        LDR     r5, [r0, #GPIO_MODER]
        MOVS    r6, #3
        LSL     r6, r6, r7
        BIC     r5, r5, r6
        LSL     r4, r2, r7
        ORR     r5, r5, r4
        STR     r5, [r0, #GPIO_MODER]

        POP     {r4-r7}
        BX      lr
        ENDP
        LTORG

; -> r0 = the TIM1 prescaler for 1 us steps, from the real clock.
;    TIM1 runs on APB2: at the core clock if APB2 is not divided, else at
;    twice the APB2 clock.
gk_timer_prescaler PROC
        PUSH    {r4, lr}
        BL      SystemCoreClockUpdate           ; works out the clock from RCC
        LDR     r0, =SystemCoreClock
        LDR     r0, [r0]                        ; core (AHB) clock in Hz
        LDR     r1, =RCC_CFGR
        LDR     r1, [r1]
        UBFX    r1, r1, #13, #3                 ; PPRE2: the APB2 divider
        CMP     r1, #4
        BLO     gk_timer_prescaler_clock        ; 0xx: not divided
        SUBS    r1, r1, #3                      ; 100 = /2, 101 = /4, ...
        LSRS    r0, r0, r1                      ; APB2 clock
        LSLS    r0, r0, #1                      ; the timers get twice that
gk_timer_prescaler_clock
        LDR     r1, =1000000
        UDIV    r0, r0, r1                      ; timer MHz
        SUBS    r0, r0, #1                      ; prescaler = MHz - 1
        POP     {r4, pc}
        ENDP
        LTORG

; Once at start-up
gk_init PROC
        PUSH    {r4, lr}
        LDR     r0, =RCC_AHB1ENR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 2)               ; GPIOC
        STR     r1, [r0]
        LDR     r0, =RCC_APB2ENR
        LDR     r1, [r0]
        ORR     r1, r1, #(1 << 0)               ; TIM1
        STR     r1, [r0]
        LDR     r1, [r0]                        ; wait for the clock to be active

        ; servo: TIM1 channel 1N on PB13, 1 us steps, 20 ms period (50 Hz)
        LDR     r0, =GPIOB_BASE
        MOVS    r1, #GK_SERVO
        MOVS    r2, #2                          ; alternate function
        MOV     r3, #(1 << 8)                   ; AF1 = TIM1, no pull, push-pull
        BL      gk_pin_setup
        BL      gk_timer_prescaler              ; 1 us steps at any clock
        LDR     r1, =TIM1_BASE
        STR     r0, [r1, #TIM_PSC]
        LDR     r0, =TIM1_BASE
        LDR     r1, =(20000 - 1)
        STR     r1, [r0, #TIM_ARR]
        LDR     r1, =GK_MIN_US
        STR     r1, [r0, #TIM_CCR1]
        MOVS    r1, #((6 << 4) :OR: (1 << 3))   ; PWM mode 1, preload
        STR     r1, [r0, #TIM_CCMR1]
        MOVS    r1, #(1 << 2)                   ; output on CH1N (PB13)
        STR     r1, [r0, #TIM_CCER]
        MOV     r1, #(1 << 15)                  ; main output enable
        STR     r1, [r0, #TIM_BDTR]
        MOVS    r1, #1
        STR     r1, [r0, #TIM_EGR]              ; load the settings
        STR     r1, [r0, #TIM_CR1]              ; start

        ; IR beam on PB14: input with pull-down
        LDR     r0, =GPIOB_BASE
        MOVS    r1, #GK_IR
        MOVS    r2, #0
        MOVS    r3, #2
        BL      gk_pin_setup

        ; board LED off (PC13 high), then output
        LDR     r0, =ms
        LDR     r0, [r0]
        LDR     r1, =gk_led_until
        STR     r0, [r1]
        LDR     r0, =GPIOC_BASE
        MOV     r1, #(1 << GK_LED)
        STR     r1, [r0, #GPIO_BSRR]
        MOVS    r1, #GK_LED
        MOVS    r2, #1
        MOVS    r3, #0
        BL      gk_pin_setup
        POP     {r4, pc}
        ENDP
        LTORG

        ALIGN
        END
