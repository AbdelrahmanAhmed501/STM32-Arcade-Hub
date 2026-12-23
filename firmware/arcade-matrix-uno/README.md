# 16×16 screen + Memory / X-O on an Arduino Uno

A standalone version of the arcade cabinet's games. We used it to bring up and test the hand-built 16×16 screen on its own high-current supply before it moved onto the game hub. (The same games run on the hub, in `firmware/game-hub/arcade_hub.c`.)

- **Screen:** DIN 11, CLK 13, CS 10. Four MAX7219s in a chain, powered from a separate 5 V supply rated for 2 A or more, with grounds joined.
- **Buttons:** rows on pins 2, 3, 4 and columns on 5, 6, 7. START is on 8 and RESET on 9, each to GND.
- **Optional:** pin 1 (TX) to an HC-05. It sends `A`, one car boost, for every solved Memory round.

Open `ArcadeMatrix_Uno/ArcadeMatrix_Uno.ino` in the Arduino IDE, choose **Arduino Uno** and upload. Unplug the HC-05 from pin 1 while uploading.
