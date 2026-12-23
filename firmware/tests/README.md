# Bring-up tests

Small stand-alone programs that we used to check each piece of hardware before it went into the real firmware.

| File | Board | Tests |
|---|---|---|
| `ultrasonic_pair_test.c` | STM32F401 (chaser car) | both front HC-SR04 sensors. Distances are reported over Bluetooth, with beeps on the speaker |
| `bluepill_motor_test.c` | STM32F103 Blue Pill | the second car's H-bridge: forward, back, left and right in a loop |
