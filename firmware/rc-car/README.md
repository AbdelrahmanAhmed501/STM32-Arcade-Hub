# RC cars: one firmware, two roles

Both cars are STM32F401 Black Pills running this program. Set `CAR_ROLE` near the top of `Car_bluetooth.c`:

| Role | `CAR_ROLE` | Files in the Keil project |
|---|---|---|
| Car 1, the chaser | `CAR_ROLE_CHASER` | `Car_bluetooth.c`, `Car_chase.c`, `Car_motor.s`, `sound_data.s` |
| Car 2, the escaper | `CAR_ROLE_ESCAPER` | `Car_bluetooth.c`, `Car_motor.s`, `sound_data.s` |

| File | Language | What it does |
|---|---|---|
| `Car_motor.s` | ARM assembly | clock, GPIO, motor PWM (TIM2), drive modes with brake-before-reverse, speed in millivolts, 8 kHz sampled sound (TIM3 PWM fed by TIM4), 1 ms tick, status LED |
| `Car_bluetooth.c` | C | `main`, USART1 with an interrupt-driven receive ring buffer, the command parser and the replies |
| `Car_chase.c` | C | chaser only: two HC-SR04 sensors read in turn, the beep/catch state machine, `Caught!` |
| `sound_data.s` | data | the boost sound clip (8-bit PCM) |

**Keil:**
1. Create a project with device **STM32F401CCUx**.
2. Under Run-Time Environment, tick **CMSIS › CORE** and **Device › Startup**.
3. Add the files for the role, from the first table.

The protocol is in [`docs/protocol.md`](../../docs/protocol.md) and the pinout in [`docs/hardware.md`](../../docs/hardware.md).
