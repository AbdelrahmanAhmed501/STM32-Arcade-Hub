# Game hub: all four games on one STM32F401

| File | Language | What it does |
|---|---|---|
| `arcade_hub.c` | C, register level | clock (84 MHz), 1 ms SysTick input sampling, Bluetooth send queue, air hockey, skee-ball, arcade cabinet (16×16 screen, Memory, X-O) |
| `Goalkeeper.s` | ARM Thumb-2 assembly | servo sweep on TIM1, IR goal detection, 8 s lockout, `#G` reports |

**How it fits together:**
- Every input is sampled in `SysTick_Handler` once a millisecond, with integrating debouncers.
- `main()` then calls each game's update function in turn. No game ever waits, so all four run at the same time.
- Each game has its own name prefix (`ah_`, `sk_`, `ar_`, `gk_`) and its own state machine.

**Keil µVision 5:**
1. Create a new project with device **STM32F401CCUx**.
2. Under Run-Time Environment, tick **CMSIS › CORE** and **Device › Startup**.
3. Add `arcade_hub.c` and `Goalkeeper.s`.
4. Under Options › Debug, select ST-Link with port **SW**.
5. Build and flash.

The settings for each game are `#define`s at the top of its section: win score, pause times, boost switches and the MAX7219 chip map. Pinouts are listed in the file header and in [`docs/hardware.md`](../../docs/hardware.md).
