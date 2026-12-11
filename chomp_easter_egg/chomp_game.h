#ifndef CHOMP_GAME_H
#define CHOMP_GAME_H
/*
 * inteiliDOS -- chomp_easter_egg/chomp_game.h
 * Hardware-free rules for CHIP CHOMP, the hidden maze-chase game.
 * The shell front end supplies elapsed milliseconds and keyboard directions;
 * this module never touches VGA, the keyboard, the PIT or the speaker.
 */
#include <stdint.h>

#define CHOMP_W 28
#define CHOMP_H 22
#define CHOMP_GLITCHES 4

enum { CHOMP_WALL, CHOMP_VOID, CHOMP_EMPTY, CHOMP_DOT, CHOMP_PATCH,
       CHOMP_DOOR, CHOMP_TUNNEL };
enum { CHOMP_UP, CHOMP_LEFT, CHOMP_DOWN, CHOMP_RIGHT, CHOMP_NONE = -1 };
enum { CHOMP_READY, CHOMP_PLAYING, CHOMP_DYING, CHOMP_CLEARED,
       CHOMP_GAME_OVER };
enum { GLITCH_PEN, GLITCH_LEAVING, GLITCH_ACTIVE, GLITCH_EATEN,
       GLITCH_ENTERING };

/* Sound/display events raised by the latest chomp_update call. */
#define CHOMP_EV_DOT        0x001u
#define CHOMP_EV_PATCH      0x002u
#define CHOMP_EV_GLITCH     0x004u
#define CHOMP_EV_DEATH      0x008u
#define CHOMP_EV_CLEAR      0x010u
#define CHOMP_EV_BONUS      0x020u
#define CHOMP_EV_EXTRA_LIFE 0x040u
#define CHOMP_EV_GAME_OVER  0x080u
#define CHOMP_EV_START      0x100u

typedef struct {
    int x, y, dir;
    int state;
    int quarantined;         /* frightened by a patch disk */
    int reverse;             /* reverse at the next tile step */
    uint32_t acc;
} chomp_glitch_t;

typedef struct {
    uint8_t tile[CHOMP_H][CHOMP_W];
    int px, py, pdir, wanted;
    uint32_t pacc;
    chomp_glitch_t g[CHOMP_GLITCHES];
    uint32_t score, high;
    int lives, level, extra_awarded;
    int state;
    uint32_t state_ms;       /* time remaining in READY/DYING/CLEARED */
    int dots_left, dots_eaten, life_dots;
    uint32_t idle_ms;        /* since the last dot, for pen release */
    int after_death;         /* use the shorter post-death release counts */
    int mode_phase;          /* even = scatter, odd = chase */
    uint32_t mode_ms;
    uint32_t quarantine_ms;
    int chain;               /* glitches eaten during one patch disk */
    uint32_t freeze_ms;      /* short pause after eating a glitch */
    int bonus_on, bonus_given;
    uint32_t bonus_ms;
    int popup_x, popup_y;
    uint32_t popup_value, popup_ms;
    uint32_t events;
    uint32_t rng;
} chomp_game_t;

extern const char *const chomp_glitch_names[CHOMP_GLITCHES];

void chomp_new_game(chomp_game_t *game, uint32_t seed, uint32_t high);
/* Advance by at most 50 ms. Direction is CHOMP_NONE or a held/pressed key. */
void chomp_update(chomp_game_t *game, uint32_t ms, int direction);
int chomp_glitch_scatter(const chomp_game_t *game);
void chomp_glitch_target(const chomp_game_t *game, int index, int *x, int *y);
uint32_t chomp_bonus_value(int level);
uint32_t chomp_quarantine_time(int level);

#endif
