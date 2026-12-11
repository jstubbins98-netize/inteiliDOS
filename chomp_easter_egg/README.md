# CHIP CHOMP

Type **CHOMP** at the inteiliDOS shell prompt (case-insensitive). The command
is a hidden Easter egg, so it is not listed by HELP. CHIP CHOMP is an original maze-chase game played in 80×25 VGA text mode. You
steer a hungry chip around a circuit-board maze, eating every **data bit**
while four **Glitches** hunt you. There are no ghosts; the Glitches take their
place and follow the same chase rules.

| Glitch | Colour | Behaviour |
| --- | --- | --- |
| BIT ROT | red | Heads straight for the chip; overclocks (speeds up and stops retreating) when 20 or fewer bits remain. |
| LAG | magenta | Aims four tiles ahead of the chip. |
| PACKET LOSS | cyan | Flanks: uses Bit Rot's position to cut the chip off. |
| STATIC | brown | Chases from a distance but drifts away when it gets close. |

The Glitches alternate between retreating to their home corners and chasing
(7/20/7/20/5/20/5 seconds on level 1, then chase permanently), reversing
direction at each change. They start in the **Recycle Bin** in the middle of
the maze and are released one at a time as bits are eaten, or after a few
seconds without eating.

## Scoring

| Item | Points |
| --- | ---: |
| Data bit | 10 |
| Patch disk | 50 |
| Quarantined Glitch | 200, 400, 800, 1600 in one patch |
| Bonus part | 100 (floppy disk) to 5000 (super chip) |

Eating one of the four flashing **patch disks** quarantines every Glitch: they
turn blue, reverse and wander at random until the patch wears off (they flash
white just before). A quarantined Glitch can be eaten; its eyes (`oo`) race
back to the Recycle Bin, where it reboots. Quarantine gets shorter on later
levels.

A bonus computer part appears below the Recycle Bin after 70 and 170 bits and
stays for 9.5 seconds. You start with three lives and earn one extra life at
10,000 points. Clearing every bit advances to a faster level. The high score
lasts until the computer is restarted.

## Controls

| Key | Action |
| --- | --- |
| Arrow keys or W/A/S/D | Steer (turns are remembered until a path opens) |
| P | Pause or resume |
| Enter | Play again after GAME OVER |
| Esc | Return to inteiliDOS |

Sound uses the PC speaker: an original start-up jingle, chomp, patch,
Glitch-eaten, bonus, extra-life, death and level-clear effects. VOLUME 0 mutes
the game. Exiting turns the speaker off and restores the shell screen, cursor
position, cursor shape and colours. The game never changes the video mode,
timer rate or keyboard interrupt handling.

## Source layout

- `chomp_game.c`/`chomp_game.h` — hardware-free rules (maze, movement,
  Glitch targeting, scoring, lives and levels). Integer-only; tested on the
  host.
- `chomp.c`/`chomp.h` — VGA text drawing, keyboard input, speaker sound and
  the `chomp_run()` entry point used by the CHOMP shell command.

## Build and verify

The regular OS CMake build includes both source files.

Run the host rule tests and the full in-OS QEMU test (boots inteiliDOS,
checks that GLADOS is gone, starts CHOMP, checks the maze, movement, pause and
Esc restoration):

```sh
python3 tests/run_chomp_test.py [--screenshot chomp.ppm]
```
