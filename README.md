<p align="center"><img src="media/banner.jpg" width="100%" alt="STM32 Arcade Hub: an arcade cabinet, air hockey, skee-ball, a hand-built 16×16 LED matrix and a Bluetooth RC car"></p>

<div align="center">

![STM32F401](https://img.shields.io/badge/MCU-STM32F401%20Black%20Pill-03234B?logo=stmicroelectronics&logoColor=white)
![ARM assembly](https://img.shields.io/badge/ARM-Thumb--2%20assembly-0091BD?logo=arm&logoColor=white)
![C](https://img.shields.io/badge/C-register%20level-A8B9CC?logo=c&logoColor=white)
![Keil](https://img.shields.io/badge/IDE-Keil%20%C2%B5Vision%205-1f6feb)
![Web Serial](https://img.shields.io/badge/Web-Web%20Serial%20API-4285F4?logo=googlechrome&logoColor=white)
![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)

**[Project website](https://abdelrahmanahmed501.github.io/STM32-Arcade-Hub/)** &nbsp;·&nbsp; **[Web controller](https://abdelrahmanahmed501.github.io/STM32-Arcade-Hub/web/)** &nbsp;·&nbsp; **[3D enclosure viewer](https://abdelrahmanahmed501.github.io/STM32-Arcade-Hub/cad/viewer/)** &nbsp;·&nbsp; **[Demo video](https://youtube.com/shorts/1wsWyJH2WA8)**

*Cairo University, Faculty of Engineering · CMPS201 Microprocessors · Fall 2026*

</div>

---

## What it is

The project is a small arcade built around **one STM32F401 "Black Pill" that runs all four games at once**, fed from **one central power hub**:

| | Game | Built with |
|---|---|---|
| 🏒 | **Air hockey** | IR goal beams, an OLED scoreboard, a relay-switched 12 V air fan |
| 🎳 | **Skee-ball** | One IR beam per scoring hole and its own OLED |
| 🕹️ | **Arcade cabinet** | Memory and X-O on a hand-built **16×16 LED screen**, played with a 3×3 button matrix |
| 🥅 | **Goalkeeper** | A servo keeper sweeping in front of an IR beam, **written in ARM assembly** |

Next to the arcade are **two RC cars**, each with its own Black Pill, Bluetooth module and batteries. They are the only parts with their own boards, because they have to move. Both are driven from the same web page. In the **chase game**, the chaser hunts the escaper and uses two front ultrasonic sensors to detect a catch.

**What ties it together:** every achievement in the arcade sends a boost over Bluetooth, and the web page passes it on to the car. A skee-ball hit, a solved Memory round or a goal past the keeper each speeds your car up. So you play the arcade to win the race.

<p align="center">
<img src="media/gifs/air-hockey.gif" height="230" alt="An air hockey match on the table">
<img src="media/gifs/skee-ball.gif" height="230" alt="A skee-ball throw scoring">
</p>

## Demo video

<p align="center"><a href="https://youtube.com/shorts/1wsWyJH2WA8"><img src="media/video-thumbnail.jpg" width="720" alt="Watch the STM32 Arcade Hub demo on YouTube"></a></p>

## Skills demonstrated

| Area | What we did |
|---|---|
| **Embedded C** | Register-level drivers with no HAL: clocks, GPIO, timers, USART, I2C, SysTick and interrupts on an STM32F401 |
| **ARM assembly** | The cars' motors, PWM, speed control, 8 kHz audio playback and 1 ms tick, and the whole goalkeeper game, in Thumb-2 assembly that interoperates with C through the AAPCS |
| **Real-time design** | Four games on one MCU: 1 ms interrupt-driven input sampling, debouncing and non-blocking state machines |
| **Hardware design** | A 256-LED matrix built from four chained MAX7219 modules on one 3-wire bus, home-made IR break-beam sensors, a central power hub and relay drive for a 12 V fan |
| **Communication** | A Bluetooth (HC-05) protocol between the game hub, a browser and two cars, with ring buffers, a send queue and fail-safe timeouts |
| **Sensors and control** | Two-ultrasonic catch detection with dropout tolerance, servo control with hardware PWM, and motor control with brake-before-reverse |
| **Web** | A single-page controller using the Web Serial API: touch driving, live scoreboards and animations |
| **Mechanical / CAD** | A parametric Python generator for laser-cut enclosures: finger joints, kerf compensation and nested DXF/SVG sheets |
| **Teamwork** | Four engineers splitting hardware, firmware, web and fabrication, then integrating everything into one system |

## Contents

- [Skills demonstrated](#skills-demonstrated)
- [System architecture](#system-architecture)
- [The games](#the-games)
- [The cars and the chase game](#the-cars-and-the-chase-game)
- [Arcade points boost the cars](#arcade-points-boost-the-cars)
- [Components we built ourselves](#components-we-built-ourselves)
- [Engineering highlights](#engineering-highlights)
- [Repository layout](#repository-layout)
- [Build and run](#build-and-run)
- [Gallery](#gallery)
- [Team](#team)

---

## System architecture

<p align="center"><img src="docs/img/architecture.svg" width="900" alt="System architecture: the power hub feeds the STM32 game hub and its custom parts; the hub sends boosts and scores to the web controller over Bluetooth; the web controller drives two RC cars"></p>

- **One central power hub** feeds every game. It has a 12 V rail for the air-hockey fan, a 5 V rail for the logic and a separate high-current 5 V feed for the LED matrix.
- **One STM32F401 runs all four games.** No game has its own microcontroller. Inputs are sampled in a 1 ms interrupt. Each game is its own non-blocking state machine, so a puck in air hockey never makes a skee-ball throw wait.
- **An HC-05 on the game hub** streams scores and boosts to the **web controller**, a single HTML page that uses Chrome's Web Serial API.
- **The same page drives both cars.** Each car has its own HC-05, and both run the same firmware. In the chase game each player opens the page on their own phone or laptop and connects to their own car.

## The games

### Air hockey
<img src="media/photos/air-hockey-top-view.jpg" width="300" align="right" alt="Air hockey table with its control panel">

- 500 × 280 mm acrylic table with a laser-cut MDF frame and a 120 mm 12 V fan underneath.
- A home-made **IR break-beam across each goal** detects the puck. A goal counts after the beam is blocked for 3 ms.
- An SSD1306 OLED on hardware I2C shows a countdown, the score, "GOAL!" and the winner. First to 7 wins.
- The **START** switch turns the fan on through a relay. The fan runs on for 3 s after game over.
- **Winning a match sends one car boost.**
- The relay module is active-LOW and wants 5 V. The STM32 drives it from an **open-drain, 5 V-tolerant pin**, so it releases cleanly without a level shifter.
- Sends `#H,state,p1,p2` to the web page.

<br clear="right">

### Skee-ball
<img src="media/photos/air-hockey-and-skee-ball.jpg" width="300" align="right" alt="Skee-ball ramp next to the air hockey table">

- A tabletop ramp with a 10° slope and laser-engraved hole scores (10, 20, 50, 100).
- **One IR beam per hole.** Both 100-point holes share a single beam. Each hole ignores a second ball for 300 ms, so one ball is never counted twice.
- Its own OLED runs on two GPIO pins with **software (bit-banged) I2C**. That keeps it independent of the air-hockey display. Frames are sent one strip at a time (about 7 ms each), so no other game is held up.
- **Every ball in a hole sends one car boost.** Scores stream as `#S,state,score,points,left,total,best`. The web page shows "+50" pop-ups and keeps the game timer.

<br clear="right">

### Arcade cabinet: Memory and X-O
<img src="media/photos/arcade-cabinet.jpg" width="300" align="right" alt="Arcade cabinet with the LED grid and green buttons">

- A laser-cut mini cabinet with a **custom 16×16 LED screen** ([how it is built](#the-16x16-led-screen)) and a 3×3 matrix of arcade buttons.
- **Memory:** four cells flash in sequence and you repeat them. Each correct round is faster than the last **and sends a car boost**.
- **X-O:** two-player tic-tac-toe. The winning line blinks.
- The 3×3 matrix is scanned one row per millisecond and debounced in software, with no extra resistors.
- The games run on the hub STM32 alongside the other three. While we were building the screen, we developed and tested it on an **Arduino Uno with its own supply**, because the 256 LEDs draw a lot of current. That standalone version is in [`firmware/arcade-matrix-uno`](firmware/arcade-matrix-uno).

<br clear="right">

### Goalkeeper, in ARM assembly
- A servo swings a paper goalkeeper from side to side. Its 600 → 2400 µs pulse is generated by **TIM1 in hardware PWM**.
- An IR beam runs behind the keeper, across the whole goal. A ball that gets past breaks the beam, and that is a goal.
- After a goal the keeper freezes for 1.5 s and **one car boost** is sent. No new goal counts for 8 s, and the board LED stays lit for that time. The beam must clear before the next goal, so a ball resting in the goal counts only once.
- The logic is deliberately simple, and it is all written in **Thumb-2 assembly** (`Goalkeeper.s`): the servo sweep, beam debouncing, the lockout timer and the decimal formatting of the `#G` report. It follows the AAPCS calling convention and calls into the C hub's Bluetooth queue.

## The cars and the chase game

<img src="media/photos/car-chaser-ultrasonics.jpg" width="360" align="right" alt="The chaser car with two ultrasonic sensors at the front">

Both cars run **the same firmware** ([`firmware/rc-car`](firmware/rc-car)) on an STM32F401 Black Pill. One line, `CAR_ROLE`, picks the car:

| | **Car 1: chaser** | **Car 2: escaper** |
|---|---|---|
| Motors, PWM, speed, sound, 1 ms tick | **ARM assembly** (`Car_motor.s`) | **ARM assembly** (`Car_motor.s`) |
| Bluetooth link and commands | C (`Car_bluetooth.c`) | C (`Car_bluetooth.c`) |
| Sensors | **two front HC-SR04** (`Car_chase.c`) | none |
| Driven from | player 1's phone or laptop | player 2's phone or laptop |

**The chase game.** Each player opens the web page on their own device and connects to their own car, the chaser on one side and the escaper on the other. When either of the chaser's front sensors sees the escaper within **15 cm**, the chaser starts beeping, and the beeps get faster the longer it stays close. If it holds that distance for **2 s**, the escaper is **caught**:

- the chaser plays a long tone,
- it sends `Caught!`, and the chaser's page shows a full-screen **CAUGHT!** with a catch counter,
- it brakes and ignores the drive buttons for 2.5 s, so it doesn't ram the other car.

The next round starts once the escaper is more than 15 cm away for 1 s. Ultrasonic echoes off a moving car drop out now and then, so a dropout shorter than 0.3 s doesn't reset the timer. The two sensors fire in turn, 50 ms apart, so their echoes never mix.

**Driving.** A car moves only while a direction button is held: the page repeats the command and sends `S` on release. A car also **stops by itself after 1 s of silence**, for example when the Bluetooth link drops. Before reversing, a car brakes first to protect the H-bridge and the gearboxes. Speed is controlled in millivolts against the battery voltage, so the code needs no floating point. A speed boost plays a sampled sound clip from the car's speaker.

<p align="center"><img src="media/screenshots/web-controller.png" width="430" alt="The web controller: drive pad and speed buttons"> <img src="media/screenshots/web-caught.png" width="430" alt="The chaser's page when its car catches the escaper"></p>

<br clear="right">

## Arcade points boost the cars

All the links run at 9600 baud over an HC-05 Bluetooth module (full spec in [`docs/protocol.md`](docs/protocol.md)).

| From → to | Message | Meaning |
|---|---|---|
| game hub → page | `A` | one speed boost: a skee-ball hit, a won air-hockey match, a solved Memory round or a goal past the keeper |
| game hub → page | `#S,state,score,points,left,total,best` | skee-ball scoreboard |
| game hub → page | `#H,state,p1,p2` | air-hockey scoreboard |
| game hub → page | `#G,state,goals[,left]` | goalkeeper: `P` playing, `W` timeout with seconds left |
| page → car | `F` `D` `L` `R` `S` | forward, back, pivot left / right, stop |
| page → car | `+` `-` `?` | speed up (boost), slow down, report speed |
| car → page | `Speed 64%` · `Speed 100% max` | the speed shown on the page |
| chaser → page | `Caught!` | the escaper was caught |

## Components we built ourselves

We built several parts ourselves when an off-the-shelf part didn't fit, or didn't exist.

### Split IR break-beam sensors
A standard FC-51 IR module has its emitter and receiver side by side, so it can only detect reflections. We **desoldered both LEDs and moved them onto wires**, so they face each other across a goal or a hole. That turns a cheap obstacle sensor into a **break-beam sensor**. The output goes HIGH when anything crosses the beam. With pull-downs on the inputs, an unplugged sensor reads "clear" instead of scoring goals. The same sensor is used in the air-hockey goals, all four skee-ball holes and the goalkeeper.

### The 16×16 LED screen
<p align="center"><img src="docs/img/matrix-chain.svg" width="820" alt="Four 8x8 MAX7219 modules daisy-chained on a single DIN/CLK/CS bus with a per-chip mapping table"></p>

<img src="media/photos/led-matrix-16x16-board.jpg" width="260" align="right" alt="The finished 16x16 LED matrix on perfboard, lit">

We built the cabinet's screen ourselves, and it was the hardest part of the project. It uses **four 8×8 LED matrices, each with its own MAX7219**, soldered onto one perfboard and **daisy-chained**: DOUT of each chip feeds DIN of the next. The whole 256-LED screen is driven with **only three wires (DIN, CLK and CS)**.

The modules didn't end up in a neat order or orientation on the board. So instead of rewiring, the firmware has a **mapping table**: each chip gets one line, `{ x0, y0, turn, mirror }`. The code then builds a lookup table from every LED in every chip to its screen pixel. A 3-second power-up test draws each chip's number and an "up" arrow in its corner, which makes any wrong entry obvious. Only rows that changed are re-sent, so the screen stays fast on a single bus. It draws more current than a board's regulator can give, so it runs from its own 5 V supply rated for 2 A or more.

<br clear="right">

### The central power hub
<img src="media/photos/arcade-cabinet-inside.jpg" width="300" align="right" alt="Inside the cabinet: wiring harness and perfboards">

Instead of one adapter and one controller per game, there is **one power and control box** for the whole arcade. Every game runs from it and from the single game-hub STM32; only the cars carry their own batteries and boards:

- a 12 V rail for the air-hockey fan, switched by the relay;
- a 5 V rail for the boards, IR sensors, OLEDs, servo and Bluetooth;
- a separate high-current 5 V feed for the LED screen.

All the grounds are joined, so every game can share the game hub's signals.

<br clear="right">

### Laser-cut enclosures from code
All three enclosures were designed in a **parametric Python generator** ([`cad/arcadecad`](cad/arcadecad)). Change a dimension in `params.py`, run one command, and it regenerates every panel: finger joints, button holes with clearance, 0.15 mm kerf compensation, START/RESET engravings and the nested cutting sheets. The output is three 900 × 600 mm MDF sheets plus one acrylic sheet, as DXF, SVG and PNG, with a cut list and laser-time estimate. A browser-based 3D assembly viewer is in [`cad/viewer`](cad/viewer).

<p align="center"><img src="cad/sheets/Sheet_MDF-1_struct_MAP.png" width="640" alt="Nested laser-cut sheet with labelled parts"></p>

## Engineering highlights

- **Register-level throughout.** There is no HAL: clocks, GPIO, timers, USART, I2C and SysTick are configured directly from the reference manual, with CMSIS headers only.
- **Mixed C and assembly** with a clean interface. The cars' motors, PWM, speed control, 8 kHz sampled sound playback, 1 ms tick and status LED are all in assembly (`Car_motor.s`), and so is the whole goalkeeper. C handles only the Bluetooth parts. Both follow the AAPCS rules, so C calls assembly and assembly calls back into C.
- **Four games, one CPU, no blocking.** Inputs are sampled every 1 ms in an interrupt with integrating debouncers. The main loop updates each game's state machine in turn. Bluetooth output goes through a 256-byte queue that the USART interrupt drains in the background.
- **Robust links.** The cars stop by themselves when the signal is lost. A ring buffer means a STOP is never dropped while a reply is being sent. Score lines never contain a boost character, so they can't be misread as one.
- **Hardware details handled in firmware:**
    - open-drain drive for a 5 V active-LOW relay;
    - bit-banged I2C for a second display on spare pins;
    - pull-downs, so a missing sensor fails safe;
    - a brake before every reversal.

## Repository layout

```
STM32-Arcade-Hub/
├── firmware/
│   ├── game-hub/              STM32F401 · all four games
│   │   ├── arcade_hub.c         air hockey, skee-ball, arcade, Bluetooth (C)
│   │   └── Goalkeeper.s         goalkeeper (ARM assembly)
│   ├── rc-car/                STM32F401 · both cars (CAR_ROLE picks chaser or escaper)
│   │   ├── Car_bluetooth.c      main, HC-05, commands (C)
│   │   ├── Car_chase.c          two front ultrasonics, catch logic (C, chaser only)
│   │   ├── Car_motor.s          clock, motors, PWM, speed, sound, tick (ARM assembly)
│   │   └── sound_data.s         the boost sound sample
│   ├── arcade-matrix-uno/     Arduino Uno · standalone 16×16 screen + Memory/X-O
│   └── tests/                 bring-up test programs
├── web/                       the web controller (one HTML file)
├── cad/                       laser-cut sheets, the Python generator, 3D viewer
├── docs/                      pinouts, wiring, protocol, diagrams
└── media/                     photos, GIFs and videos
```

## Build and run

| Part | Tool | Steps |
|---|---|---|
| Game hub | Keil µVision 5, Arm Compiler 6 | Create a project for **STM32F401CCUx**. Under Run-Time Environment, tick **CMSIS › CORE** and **Device › Startup**. Add `arcade_hub.c` and `Goalkeeper.s`. Build, then flash over ST-Link (SW). |
| Chaser car | Keil µVision 5 | Same device. Add the four files in `firmware/rc-car`, with `CAR_ROLE` set to `CAR_ROLE_CHASER`. |
| Escaper car | Keil µVision 5 | Same device. Set `CAR_ROLE` to `CAR_ROLE_ESCAPER` and leave `Car_chase.c` out of the build. |
| Standalone matrix (optional) | Arduino IDE | Open `ArcadeMatrix_Uno.ino` and select board **Arduino Uno**. |
| Web controller | Chrome on Android, or Chrome / Edge on a computer | Pair the HC-05 in the device's Bluetooth settings (PIN `1234`). Open `web/index.html` from an `https://` address (GitHub Pages works). Connect to your car, then optionally to the game board. |
| Enclosures | Python 3 | `cd cad && python3 -m arcadecad.build out` |

All C sources compile with **zero warnings** (`-Wall -Wextra`) for the Cortex-M4 against Keil's STM32F4 device headers, and every symbol shared between the C and assembly files resolves.

Full pinouts and wiring are in [`docs/hardware.md`](docs/hardware.md).

## Gallery

<table>
<tr>
<td width="33%"><img src="media/photos/overview-top-down.jpg" alt="The whole arcade and both cars from above"></td>
<td width="33%"><img src="media/photos/overview-setup.jpg" alt="The full setup with the laptop, both cars and the games"></td>
<td width="33%"><img src="media/photos/overview-outdoor.jpg" alt="The arcade assembled for the demo"></td>
</tr>
<tr>
<td><img src="media/photos/air-hockey-demo-day.jpg" alt="Air hockey next to the skee-ball and the cabinet"></td>
<td><img src="media/photos/car-chaser-side.jpg" alt="The chaser car on top of the skee-ball"></td>
<td><img src="media/photos/arcade-cabinet-controls-uno.jpg" alt="Arcade cabinet controls and wiring"></td>
</tr>
</table>

**Videos:**

- [Full demo on YouTube](https://youtube.com/shorts/1wsWyJH2WA8)
- [START / RESET and the fan](media/videos/air-hockey-start-reset.mp4)
- [Skee-ball](media/videos/skee-ball-demo.mp4)

## Team

Built by:

- **Abdelrahman Ahmed**
- **Abdelruhman Salama**
- **Ali Tobal**
- **Aly Tamer**

Cairo University, Faculty of Engineering · CMPS201 Microprocessors · Fall 2026

## License

[MIT](LICENSE) © 2026 Abdelrahman Ahmed, Abdelruhman Salama, Ali Tobal, Aly Tamer
