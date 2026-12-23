# Web controller

One self-contained HTML file that uses Chrome's **Web Serial API** to talk to the HC-05 modules. It needs no install or server code.

- **Car tab:**
  - a touch / mouse / arrow-key drive pad;
  - speed boost and slow-down buttons;
  - a live speed readout;
  - a full-screen **CAUGHT!** banner and a catch counter when the chaser catches the escaper.
- **Skee-ball tab:** a 60 s game with animated "+50" pop-ups, a countdown bar and a best score saved in the browser.
- **Air hockey tab:** a live scoreboard.
- **Goal tab:** "GOAL!", the 8 s timeout countdown and the goal count.
- **Boosts:** every `A` from the game board becomes a `+` to your car.

**Run it**
1. Pair the HC-05 modules in the device's Bluetooth settings. The PIN is usually `1234`.
2. Open the page from an `https://` address. GitHub Pages works: Settings › Pages › deploy from `main`, then open `/web/`.
3. Use Chrome on Android, or Chrome or Edge on a computer.
4. Press **Connect to car**, then **Connect game board** if you want arcade boosts.

**The chase game:** each player opens the page on their own device and connects to their own car.
