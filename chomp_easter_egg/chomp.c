/*
 * inteiliDOS -- chomp_easter_egg/chomp.c
 * VGA text-mode front end for CHIP CHOMP (rules live in chomp_game.c).
 *
 * Controls: arrows or WASD move, P pauses, Esc returns to inteiliShell.
 * Never changes the VGA mode, PIT channel 0 or keyboard IRQs. The screen,
 * cursor shape/position and PC speaker are restored on exit.
 */
#include "chomp.h"
#include "chomp_game.h"
#include "../kernel/timer.h"
#include "../kernel/keyboard.h"
#include "../kernel/vga.h"
#include "config.h"
#include <stdint.h>

#ifndef CONFIG_TIMER_HZ
#define CONFIG_TIMER_HZ 1000
#endif

#define SCREEN ((volatile uint16_t *)0xB8000)
#define MAZE_ROW 1
#define MAZE_COL 1
#define PANEL 60
#define CENTER_COL (MAZE_COL + CHOMP_W)   /* between tiles 13 and 14 */

static uint16_t frame[2000], shown[2000], saved[2000];
static uint32_t session_high;

static inline uint8_t inb(uint16_t port) {
    uint8_t v; __asm__ volatile("inb %1,%0" : "=a"(v) : "Nd"(port)); return v;
}
static inline void outb(uint16_t port, uint8_t v) {
    __asm__ volatile("outb %0,%1" :: "a"(v), "Nd"(port));
}

/* ---------------------------------------------------------------- drawing */
static void put(int row, int col, uint8_t ch, uint8_t attr) {
    if (row >= 0 && row < 25 && col >= 0 && col < 80)
        frame[row * 80 + col] = (uint16_t)(attr << 8 | ch);
}
static void text(int row, int col, const char *s, uint8_t attr) {
    while (*s) put(row, col++, (uint8_t)*s++, attr);
}
static void centered(int row, const char *s, uint8_t attr) {
    int n = 0; while (s[n]) n++;
    text(row, CENTER_COL - n / 2, s, attr);
}
static void number(char *out, uint32_t value) {
    char tmp[11]; int n = 0;
    do { tmp[n++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (n) *out++ = tmp[--n];
    *out = 0;
}
static void sprite(int x, int y, const char *two, uint8_t attr) {
    put(MAZE_ROW + y, MAZE_COL + 2 * x, (uint8_t)two[0], attr);
    put(MAZE_ROW + y, MAZE_COL + 2 * x + 1, (uint8_t)two[1], attr);
}

static const uint8_t glitch_color[CHOMP_GLITCHES] = { 0x0C, 0x0D, 0x0B, 0x06 };

typedef struct { const char *glyph, *name; uint8_t attr; } bonus_t;
static const bonus_t bonuses[8] = {
    { "[]", "FLOPPY DISK", 0x0D }, { "()", "CD-ROM", 0x0F },
    { "\x0E\x0E", "SOUND CARD", 0x0B }, { "\xF0\xF0", "RAM STICK", 0x0A },
    { "\x1E\x1E", "JOYSTICK", 0x0C }, { "$$", "GOLD CHIP", 0x0E },
    { "\x04\x04", "CRYSTAL", 0x0B }, { "\x0F\x0F", "SUPER CHIP", 0x0E },
};
static const bonus_t *bonus_for(int level) {
    return &bonuses[level < 1 ? 0 : level > 8 ? 7 : level - 1];
}

static const char *player_glyph(const chomp_game_t *g, uint32_t now) {
    static const char *open[4] = { "\\/", ">)", "/\\", "(<" };
    if (g->state == CHOMP_DYING) {
        static const char *death[7] = { "()", "{}", "<>", "--", "..", "**", "  " };
        uint32_t age = 1600 - g->state_ms;
        return age < 400 ? "()" : death[(age - 400) / 180 > 6 ? 6 : (age - 400) / 180];
    }
    if (g->state != CHOMP_PLAYING || g->pdir < 0 || (now / 110) & 1) return "()";
    return open[g->pdir];
}

static void draw(const chomp_game_t *g, uint32_t now, int paused, int first_ready) {
    char buf[16];
    for (int i = 0; i < 2000; i++) frame[i] = 0x0720;
    text(0, MAZE_COL + 19, "C H I P   C H O M P", 0x0E);

    int flash = g->state == CHOMP_CLEARED && (g->state_ms / 220) & 1;
    for (int y = 0; y < CHOMP_H; y++)
        for (int x = 0; x < CHOMP_W; x++) {
            int t = g->tile[y][x];
            int row = MAZE_ROW + y, col = MAZE_COL + 2 * x;
            if (t == CHOMP_WALL) {
                uint8_t attr = flash ? 0x0F : 0x02;
                put(row, col, 0xDB, attr); put(row, col + 1, 0xDB, attr);
            } else if (t == CHOMP_DOOR) {
                put(row, col, 0xC4, 0x0D); put(row, col + 1, 0xC4, 0x0D);
            } else if (t == CHOMP_DOT) {
                put(row, col, 0xF9, 0x07);
            } else if (t == CHOMP_PATCH && ((now / 250) & 1 || g->state != CHOMP_PLAYING)) {
                put(row, col, 0xFE, 0x0D);
            }
        }

    const bonus_t *bonus = bonus_for(g->level);
    if (g->bonus_on) {
        put(MAZE_ROW + 12, CENTER_COL - 1, (uint8_t)bonus->glyph[0], bonus->attr);
        put(MAZE_ROW + 12, CENTER_COL, (uint8_t)bonus->glyph[1], bonus->attr);
    }

    int show_glitches = g->state != CHOMP_CLEARED && g->state != CHOMP_GAME_OVER &&
        !(g->state == CHOMP_DYING && g->state_ms < 1200);
    for (int i = 0; show_glitches && i < CHOMP_GLITCHES; i++) {
        const chomp_glitch_t *gl = &g->g[i];
        if (g->freeze_ms && g->popup_ms && gl->x == g->popup_x && gl->y == g->popup_y &&
                gl->state == GLITCH_EATEN)
            continue; /* the score popup replaces the eaten Glitch */
        if (gl->state == GLITCH_EATEN || gl->state == GLITCH_ENTERING) {
            sprite(gl->x, gl->y, "oo", 0x0F);
        } else if (gl->quarantined) {
            int ending = g->quarantine_ms < 2000 && (now / 200) & 1;
            sprite(gl->x, gl->y, "\xB1\xB1", ending ? 0x7F : 0x19);
        } else {
            sprite(gl->x, gl->y, (now / 150 + (unsigned)i) & 1 ? "\xB2\xB1" : "\xB1\xB2",
                   glitch_color[i]);
        }
    }
    if (g->state != CHOMP_GAME_OVER && !(g->state == CHOMP_CLEARED && flash))
        sprite(g->px, g->py, player_glyph(g, now), 0x0E);
    if (g->popup_ms) {
        number(buf, g->popup_value);
        text(MAZE_ROW + g->popup_y, MAZE_COL + 2 * g->popup_x, buf, 0x0B);
    }

    if (g->state == CHOMP_READY) {
        if (first_ready) centered(MAZE_ROW + 8, "PLAYER ONE", 0x0B);
        centered(MAZE_ROW + 12, "READY!", 0x0E);
    } else if (g->state == CHOMP_GAME_OVER) {
        centered(MAZE_ROW + 12, "GAME  OVER", 0x0C);
    } else if (paused) {
        centered(MAZE_ROW + 12, "PAUSED", 0x0F);
    }

    text(1, PANEL, "CHIP CHOMP", 0x0E);
    text(2, PANEL, "Clear every bit!", 0x08);
    text(4, PANEL, "SCORE", 0x0F);
    number(buf, g->score); text(5, PANEL, buf, 0x0E);
    text(7, PANEL, "HIGH SCORE", 0x0F);
    number(buf, g->high); text(8, PANEL, buf, 0x0E);
    text(10, PANEL, "LEVEL", 0x0F);
    number(buf, (uint32_t)g->level); text(10, PANEL + 6, buf, 0x0E);
    text(11, PANEL, "LIVES", 0x0F);
    for (int i = 0; i < g->lives - 1 && i < 6; i++) text(11, PANEL + 6 + 3 * i, "(<", 0x0E);
    text(13, PANEL, "THE GLITCHES", 0x0F);
    for (int i = 0; i < CHOMP_GLITCHES; i++) {
        text(14 + i, PANEL, "\xB2\xB1", glitch_color[i]);
        text(14 + i, PANEL + 3, chomp_glitch_names[i], glitch_color[i]);
    }
    text(19, PANEL, "\xFE PATCH DISK:", 0x0D);
    text(20, PANEL, "  eat Glitches!", 0x07);
    text(22, PANEL, bonus->glyph, bonus->attr);
    text(22, PANEL + 3, bonus->name, bonus->attr);
    number(buf, chomp_bonus_value(g->level));
    text(23, PANEL + 3, buf, 0x07);
    text(23, PANEL + 3 + (buf[3] ? 5 : 4), "pts", 0x07);

    if (g->state == CHOMP_GAME_OVER)
        text(24, 1, "Enter: play again   Esc: return to inteiliDOS", 0x0F);
    else
        text(24, 1, "Arrows/WASD: move   P: pause   Esc: quit", 0x08);

    for (int i = 0; i < 2000; i++)
        if (frame[i] != shown[i]) SCREEN[i] = shown[i] = frame[i];
}

/* ------------------------------------------------------------------ sound */
typedef struct { uint16_t hz, ms; } note_t;
static const note_t intro[] = {
    {523,120},{659,120},{784,120},{1047,240},{0,60},{988,120},{784,120},
    {659,120},{784,240},{0,60},{587,120},{698,120},{880,120},{1175,240},
    {0,60},{1047,120},{880,120},{784,120},{1047,300}
};
static const note_t waka_a[] = { {660,30},{440,30} };
static const note_t waka_b[] = { {440,30},{660,30} };
static const note_t patch_fx[] = { {262,60},{330,60},{392,60},{523,90} };
static const note_t glitch_fx[] = { {300,30},{450,30},{600,30},{750,30},
    {900,30},{1050,30},{1200,30},{1500,40} };
static const note_t bonus_fx[] = { {1047,60},{1319,60},{1568,120} };
static const note_t life_fx[] = { {1568,80},{0,40},{1568,80},{0,40},{1568,80} };
static const note_t death_fx[] = { {0,400},{988,90},{932,90},{880,90},{831,90},
    {784,90},{698,90},{622,90},{554,90},{466,90},{392,90},{311,120},{0,80},
    {196,80},{0,40},{196,80} };
static const note_t clear_fx[] = { {523,90},{659,90},{784,90},{1047,180} };

static const note_t *fx;
static unsigned fx_len, fx_index, fx_priority;
static uint32_t fx_left, playing_hz;

static void play(const note_t *notes, unsigned count, unsigned priority) {
    if (fx && fx_priority > priority) return;
    fx = notes; fx_len = count; fx_index = 0; fx_left = notes[0].ms;
    fx_priority = priority;
}
#define PLAY(seq, priority) play(seq, sizeof(seq) / sizeof(seq[0]), priority)

static void sound_tick(const chomp_game_t *g, uint32_t ms, uint32_t now, int paused) {
    uint32_t hz = 0;
    while (fx && ms) {
        uint32_t used = ms < fx_left ? ms : fx_left;
        fx_left -= used; ms -= used;
        if (!fx_left) {
            if (++fx_index >= fx_len) { fx = 0; break; }
            fx_left = fx[fx_index].ms;
        }
    }
    if (fx) hz = fx[fx_index].hz;
    else if (g->state == CHOMP_PLAYING && g->quarantine_ms && !g->freeze_ms)
        hz = (now / 70) & 1 ? 196 : 247;   /* quarantine warble */
    if (paused || !speaker_get_volume()) hz = 0;
    if (hz != playing_hz) {
        if (hz) speaker_on(hz); else speaker_off();
        playing_hz = hz;
    }
}

static void react(const chomp_game_t *g, int *waka) {
    uint32_t e = g->events;
    if (e & CHOMP_EV_DEATH) PLAY(death_fx, 9);
    if (e & CHOMP_EV_CLEAR) PLAY(clear_fx, 8);
    if (e & CHOMP_EV_EXTRA_LIFE) PLAY(life_fx, 7);
    if (e & CHOMP_EV_GLITCH) PLAY(glitch_fx, 6);
    if (e & CHOMP_EV_BONUS) PLAY(bonus_fx, 5);
    if (e & CHOMP_EV_PATCH) PLAY(patch_fx, 4);
    if (e & CHOMP_EV_DOT) {
        if ((*waka ^= 1)) PLAY(waka_a, 1); else PLAY(waka_b, 1);
    }
}

/* ------------------------------------------------------------------- main */
static int direction_for(int key) {
    switch (key) {
    case KEY_UP: case 'w': case 'W': return CHOMP_UP;
    case KEY_LEFT: case 'a': case 'A': return CHOMP_LEFT;
    case KEY_DOWN: case 's': case 'S': return CHOMP_DOWN;
    case KEY_RIGHT: case 'd': case 'D': return CHOMP_RIGHT;
    default: return CHOMP_NONE;
    }
}

static chomp_game_t game;

static void start(uint32_t seed, int *first_ready) {
    chomp_new_game(&game, seed, session_high);
    *first_ready = 1;
    fx = 0;
    PLAY(intro, 10);
}

void chomp_run(void) {
    int saved_row, saved_col;
    vga_get_cursor(&saved_row, &saved_col);
    for (int i = 0; i < 2000; i++) saved[i] = shown[i] = SCREEN[i];
    uint8_t crtc_index = inb(0x3D4);
    outb(0x3D4, 0x0A);
    uint8_t cursor_shape = inb(0x3D5);
    outb(0x3D5, cursor_shape | 0x20);

    uint32_t last = timer_get_ticks(), remainder = 0, now_ms = 0;
    int first_ready, paused = 0, waka = 0;
    playing_hz = 0;
    start(last * 2654435761u ^ 0x9E3779B9u, &first_ready);

    for (;;) {
        int key, direction = CHOMP_NONE, quit = 0;
        while ((key = keyboard_poll()) >= 0) {
            if (key == KEY_ESCAPE) { quit = 1; break; }
            if (game.state == CHOMP_GAME_OVER) {
                if (key == KEY_ENTER || key == '\n' || key == ' ')
                    start(timer_get_ticks() * 2654435761u + game.score, &first_ready);
                continue;
            }
            if (key == 'p' || key == 'P') { paused = !paused; continue; }
            int d = direction_for(key);
            if (d != CHOMP_NONE) { direction = d; paused = 0; }
        }
        if (quit) break;

        uint32_t ticks = timer_get_ticks();
        remainder += (ticks - last) * 1000u;
        last = ticks;
        uint32_t ms = remainder / CONFIG_TIMER_HZ;
        remainder %= CONFIG_TIMER_HZ;
        if (ms > 250) ms = 250;            /* never fast-forward after stalls */
        if (!paused) {
            now_ms += ms;
            uint32_t left = ms;
            do {
                uint32_t chunk = left > 50 ? 50 : left;
                chomp_update(&game, chunk, direction);
                direction = CHOMP_NONE;
                if (game.events & CHOMP_EV_START) first_ready = 0;
                react(&game, &waka);
                left -= chunk;
            } while (left);
            if (game.high > session_high) session_high = game.high;
        }
        sound_tick(&game, paused ? 0 : ms, now_ms, paused);
        draw(&game, now_ms, paused, first_ready);
        __asm__ volatile("hlt");
    }

    speaker_off();
    fx = 0; playing_hz = 0;
    for (int i = 0; i < 2000; i++) SCREEN[i] = saved[i];
    outb(0x3D4, 0x0A); outb(0x3D5, cursor_shape); outb(0x3D4, crtc_index);
    vga_set_color(VGA_COLOR_LIGHT_GREY, VGA_COLOR_BLACK);
    vga_set_cursor(saved_row, saved_col);
}
