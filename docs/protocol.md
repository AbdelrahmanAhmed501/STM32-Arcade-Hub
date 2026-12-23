# Bluetooth protocol

All three Bluetooth links use an **HC-05 at 9600 baud, 8N1**. The web page (`web/index.html`) opens them with the Web Serial API.

```
 game hub ──(A, #S, #H, #G)──►  web page  ──(F D L R S + - ?)──►  car
                                          ◄──(Speed…, Caught!)──
```

## Game hub → web page

The hub only transmits. Boosts are single bytes. Scores are lines that start with `#` and end with `\n`. A score line never contains `A` or `B`, so the page can't mistake one for a boost.

| Message | When | Fields |
|---|---|---|
| `A` | a skee-ball hit, a won air-hockey match, a solved Memory round, a goal past the keeper | one car boost. The page sends `+` to the car |
| `#S,state,score,points,left,total,best` | after every ball, every change and once a second | `state` I idle / P playing / O over · `points` the ball just scored (0 otherwise) · `left`/`total` game seconds (0 = no limit; the page runs a 60 s game) · `best` best score |
| `#H,state,p1,p2` | after every change and every 2 s | `state` I idle / C countdown / P playing / G goal pause / O game over |
| `#G,state,goals[,left]` | after every goal, every second during a timeout and every 2 s otherwise | `state` P playing / W 8 s timeout after a goal · `left` seconds of the timeout left, rounded up |

## Web page → car

One byte per command. Both cars use the same set.

| Byte | Action |
|---|---|
| `F` / `D` | drive forward / backward |
| `L` / `R` | pivot left / right |
| `S` | stop |
| `+` | one speed step up, with the boost sound |
| `-` | one speed step down |
| `?` | report the speed |

A held arrow is repeated every 250 ms, and `S` is sent on release. The car stops by itself if it hears nothing for 1 s. Repeats of a held command get no reply.

## Car → web page

Lines ending in `\r\n`.

| Line | Meaning |
|---|---|
| `Chaser car ready for the website` / `Escaper car ready for the website` | sent at power-up or reset |
| `Speed 46% min` · `Speed 64%` · `Speed 100% max` | the current speed, after `+`, `-` or `?` |
| `Forward` `Backward` `Left` `Right` `Stopped` | the car changed what it does |
| `No signal, stopped` | nothing was heard for 1 s |
| `Caught!` | chaser only: the escaper was within 15 cm for 2 s |
| `Unknown command 0x..` | a byte that is not in the table |

## The chase game

Each player uses their own phone or laptop: open the page, press **Connect to car** and pick your own car's HC-05. Only one device can hold a Bluetooth link at a time, so one of the two players can also press **Connect game board**. Arcade boosts then go to that player's car.
