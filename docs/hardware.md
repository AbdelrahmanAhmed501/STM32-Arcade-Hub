# Hardware and wiring

All pin numbers are the ones in the firmware. Change the `#define`s at the top of each file if yours are different.

## Power

```
            ┌──────────────────── central power hub ─────────────────────┐
 12 V in ──►│ 12 V rail ── relay (PB8, active-LOW) ── air-hockey fan      │
            │ 5 V rail ─── game-hub Black Pill · IR beams · OLEDs ·      │
            │              HC-05 · goalkeeper servo · relay module        │
            │ 5 V ≥ 2 A ── 16×16 LED screen (4 × MAX7219)                 │
            │ all grounds joined                                          │
            └─────────────────────────────────────────────────────────────┘
 Cars: each has its own 2 × 18650 pack (7.4 V) and its own Black Pill.
```

- The LED screen can draw well over 1 A with many LEDs lit. Never run it from a board's 5 V pin.
- The servo also draws current spikes. Give it the 5 V rail directly, not the Black Pill's 3.3 V regulator.
- Join every ground. The game hub reads the IR sensors and drives the relay, so it needs a common reference with them.

## Game hub: STM32F401CCU6 Black Pill

| Game | Pin | Connection |
|---|---|---|
| **Air hockey** | PA1 | START switch to GND (internal pull-up) |
| | PA2 | RESET button to GND (pull-up). A long press stops the game |
| | PB4 | IR OUT, goal at player 1's end (pull-down) |
| | PB5 | IR OUT, goal at player 2's end (pull-down) |
| | PB6 / PB7 | I2C1 SCL / SDA to SSD1306 OLED, address 0x3C |
| | PB8 | relay module IN. Active-LOW, open-drain, 5 V tolerant |
| **Skee-ball** | PA3 | START switch to GND (pull-up) |
| | PA4 / PA5 / PA6 / PA7 | IR OUT for holes 10 / 20 / 50 / 100 (both 100 holes share one beam) |
| | PA0 / PC15 | software-I2C SCL / SDA to the second SSD1306 (VCC 3.3 V) |
| **Arcade** | PB0 / PB10 / PB1 | MAX7219 DIN / CLK / CS (chip 1's DIN) |
| | PA8 / PA10 / PA15 | button rows 0–2 (open-drain scan outputs) |
| | PB3 / PB9 / PB15 | button columns 0–2 (inputs, pull-up) |
| **Goalkeeper** | PB13 | servo signal, TIM1_CH1N, 50 Hz |
| | PB14 | IR OUT, beam across the goal behind the keeper (pull-down) |
| | PC13 | on-board LED, lit during the 8 s timeout after a goal |
| **Bluetooth** | PA9 | USART1 TX to HC-05 RXD (9600 8N1) |

- **Free:** PB12.
- **Don't use:** PA13/PA14 (SWD), PB2 (BOOT1), PC14 (crystal), PA11/PA12 (USB).
- Don't press the board's KEY button while running: it is on PA0, the skee-ball OLED's clock.

## RC cars: STM32F401 Black Pill (both cars)

| Pin | Connection |
|---|---|
| PA0 (TIM2_CH1) | H-bridge ENA, left motor speed |
| PA1 (TIM2_CH2) | H-bridge ENB, right motor speed |
| PB10 / PB2 | IN1 / IN2, left motor direction |
| PB1 / PB0 | IN3 / IN4, right motor direction |
| PA7 (TIM3_CH2) | speaker (8-bit PWM audio at 62.5 kHz, through a small amplifier or transistor) |
| PA9 / PA10 | USART1 TX / RX to HC-05 RXD / TXD |
| PC13 | status LED: blinks once a second while running, lit for 0.3 s after each Bluetooth byte |
| **Chaser only:** PA15 / PB3 | left HC-SR04 TRIG / ECHO |
| **Chaser only:** PA11 / PA12 | right HC-SR04 TRIG / ECHO |

- The HC-SR04 ECHO outputs are 5 V. PB3 and PA12 are 5 V tolerant, so they connect directly.
- PA11/PA12 are the USB pins. On the chaser, run from the battery, not from the USB port.
- A flat card about 10 × 6 cm across the escaper's back, at sensor height, gives much steadier echoes than a curved car body.

## Split IR break-beam sensors (FC-51 modified)

1. Desolder the IR LED and the photodiode from an FC-51 board.
2. Extend both on twisted wires, about 20–40 cm.
3. Mount them facing each other across the gap you want to watch: a goal mouth, a skee-ball hole or the goal behind the keeper.
4. Keep the comparator on the board and set its potentiometer so the output is LOW with the beam clear and HIGH when blocked.
5. Wire VCC to 5 V, GND to GND and OUT to the input pin. The firmware enables a pull-down, so a disconnected sensor reads "clear".

Clear acrylic pucks let IR through. Tape or paint the edge of each puck black.

## 16×16 LED screen

- Four 8×8 LED matrix modules, each with its own MAX7219 driver, soldered onto one perfboard.
- Chain: MCU DIN → chip 1 DIN, chip 1 DOUT → chip 2 DIN → chip 3 → chip 4. CLK and CS go to all four chips in parallel.
- The whole board runs from the high-current 5 V feed. Its ground is joined to the controller's ground.
- Placement is described in software. Each chip gets one line `{ x0, y0, turn, mirror }`:
  - `x0` / `y0` is the corner it sits in (0 or 8);
  - `turn` is the number of quarter turns clockwise;
  - `mirror` is 1 if the module is mirrored.
- At power-up, each chip shows its number and an "up" arrow for 3 s. If one looks wrong, fix its line. See the comments at the top of [`ArcadeMatrix_Uno.ino`](../firmware/arcade-matrix-uno/ArcadeMatrix_Uno/ArcadeMatrix_Uno.ino), or the `ar_chip` table in [`arcade_hub.c`](../firmware/game-hub/arcade_hub.c).
