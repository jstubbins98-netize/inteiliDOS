/*
 * inteiliDOS -- chomp_easter_egg/chomp_game.c
 * CHIP CHOMP rules: a maze-chase game where a hungry chip clears data bits
 * while four Glitches hunt it. Patch disks quarantine the Glitches so the
 * chip can eat them; eaten Glitches return to the Recycle Bin and respawn.
 *
 * Freestanding: integer-only, no libc, no hardware access.
 */
#include "chomp_game.h"

/* Left half of the original maze; each row is mirrored to 28 tiles.
 * '#' wall, 'X' outside, '.' bit, 'o' patch disk, ' ' empty,
 * '-' Recycle Bin door, 'T' wraparound tunnel. */
static const char *const maze_left[CHOMP_H] = {
    "##############",
    "#............#",
    "#.####.#####.#",
    "#o####.#####.#",
    "#.............",
    "#.####.##.####",
    "#......##....#",
    "######.#####.#",
    "XXXXX#.##     ",
    "XXXXX#.## ###-",
    "TTTTTT.   #   ",
    "XXXXX#.## ####",
    "XXXXX#.##     ",
    "XXXXX#.## ####",
    "#............#",
    "#.####.#####.#",
    "#o..##........",
    "###.##.##.####",
    "#......##....#",
    "#.##########.#",
    "#.............",
    "##############",
};

const char *const chomp_glitch_names[CHOMP_GLITCHES] = {
    "BIT ROT", "LAG", "PACKET LOSS", "STATIC"
};

#define START_X 13
#define START_Y 16
#define DOOR_X 13
#define OUTSIDE_Y 8
#define PEN_Y 10
#define BONUS_Y 12

static const int DX[4] = { 0, -1, 0, 1 };
static const int DY[4] = { -1, 0, 1, 0 };
static const int start_x[CHOMP_GLITCHES] = { 13, 13, 11, 16 };
static const int start_y[CHOMP_GLITCHES] = { 8, 10, 10, 10 };
static const int corner_x[CHOMP_GLITCHES] = { 25, 2, 27, 0 };
static const int corner_y[CHOMP_GLITCHES] = { -3, -3, 23, 23 };

#define FOREVER 0xFFFFFFFFu
static const uint32_t schedule_1[8] =
    { 7000, 20000, 7000, 20000, 5000, 20000, 5000, FOREVER };
static const uint32_t schedule_n[8] =
    { 5000, 20000, 5000, 20000, 5000, 30000, 1000, FOREVER };

static int opposite(int dir) { return dir < 0 ? CHOMP_NONE : (dir + 2) & 3; }

static void sub(uint32_t *value, uint32_t ms) {
    *value = *value > ms ? *value - ms : 0;
}

static uint32_t random32(chomp_game_t *g) {
    uint32_t x = g->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return g->rng = x;
}

static int tile_at(const chomp_game_t *g, int x, int y) {
    if (y < 0 || y >= CHOMP_H) return CHOMP_VOID;
    x = (x % CHOMP_W + CHOMP_W) % CHOMP_W;
    return g->tile[y][x];
}

static int open_tile(const chomp_game_t *g, int x, int y) {
    int t = tile_at(g, x, y);
    return t != CHOMP_WALL && t != CHOMP_VOID && t != CHOMP_DOOR;
}

static void step_xy(int *x, int *y, int dir) {
    *x = ((*x + DX[dir]) % CHOMP_W + CHOMP_W) % CHOMP_W;
    *y += DY[dir];
}

uint32_t chomp_quarantine_time(int level) {
    static const uint16_t ms[18] = { 6000, 5000, 4000, 3000, 2000, 5000,
        2000, 2000, 1000, 5000, 2000, 1000, 1000, 3000, 1000, 1000, 0, 1000 };
    return level >= 1 && level <= 18 ? ms[level - 1] : 0;
}

uint32_t chomp_bonus_value(int level) {
    static const uint16_t value[8] = { 100, 300, 500, 700, 1000, 2000, 3000, 5000 };
    return value[level < 1 ? 0 : level > 8 ? 7 : level - 1];
}

static uint32_t mode_length(const chomp_game_t *g) {
    const uint32_t *table = g->level == 1 ? schedule_1 : schedule_n;
    return table[g->mode_phase < 7 ? g->mode_phase : 7];
}

int chomp_glitch_scatter(const chomp_game_t *g) { return !(g->mode_phase & 1); }

static int overclocked(const chomp_game_t *g) { return g->dots_left <= 20; }

void chomp_glitch_target(const chomp_game_t *g, int i, int *x, int *y) {
    int dir = g->pdir < 0 ? CHOMP_LEFT : g->pdir;
    if (chomp_glitch_scatter(g) && !(i == 0 && overclocked(g))) {
        *x = corner_x[i]; *y = corner_y[i];
        return;
    }
    switch (i) {
    case 0: /* Bit Rot: straight at the chip. */
        *x = g->px; *y = g->py; break;
    case 1: /* Lag: arrives where the chip is heading. */
        *x = g->px + 4 * DX[dir]; *y = g->py + 4 * DY[dir]; break;
    case 2: { /* Packet Loss: flanks using Bit Rot's position. */
        int ax = g->px + 2 * DX[dir], ay = g->py + 2 * DY[dir];
        *x = 2 * ax - g->g[0].x; *y = 2 * ay - g->g[0].y; break;
    }
    default: { /* Static: chases from afar, drifts away when close. */
        int dx = g->g[3].x - g->px, dy = g->g[3].y - g->py;
        if (dx * dx + dy * dy > 64) { *x = g->px; *y = g->py; }
        else { *x = corner_x[3]; *y = corner_y[3]; }
    }
    }
}

static uint32_t player_period(const chomp_game_t *g) {
    return g->level == 1 ? 125 : g->level <= 4 ? 115 : 105;
}

static uint32_t glitch_period(const chomp_game_t *g, int i) {
    const chomp_glitch_t *gl = &g->g[i];
    if (gl->state == GLITCH_EATEN) return 50;
    if (gl->state != GLITCH_ACTIVE) return 200;
    if (gl->quarantined) return 230;
    if (gl->y == 10 && (gl->x < 6 || gl->x > 21)) return 250;
    uint32_t base = g->level == 1 ? 135 : g->level <= 4 ? 125 : 115;
    if (i == 0 && g->dots_left <= 10) base -= 25;
    else if (i == 0 && overclocked(g)) base -= 15;
    return base;
}

static void reset_positions(chomp_game_t *g) {
    g->px = START_X; g->py = START_Y;
    g->pdir = CHOMP_LEFT; g->wanted = CHOMP_LEFT; g->pacc = 0;
    for (int i = 0; i < CHOMP_GLITCHES; i++) {
        chomp_glitch_t *gl = &g->g[i];
        gl->x = start_x[i]; gl->y = start_y[i];
        gl->dir = i == 0 ? CHOMP_LEFT : CHOMP_UP;
        gl->state = i == 0 ? GLITCH_ACTIVE : GLITCH_PEN;
        gl->quarantined = gl->reverse = 0;
        gl->acc = 0;
    }
    g->quarantine_ms = g->freeze_ms = 0;
    g->chain = 0;
    g->bonus_on = 0; g->bonus_ms = 0;
    g->mode_phase = 0; g->mode_ms = mode_length(g);
    g->idle_ms = 0; g->life_dots = 0;
    g->popup_ms = 0;
}

static void new_level(chomp_game_t *g) {
    g->dots_left = 0;
    for (int y = 0; y < CHOMP_H; y++)
        for (int x = 0; x < CHOMP_W; x++) {
            char c = maze_left[y][x < 14 ? x : CHOMP_W - 1 - x];
            int t = c == '#' ? CHOMP_WALL : c == 'X' ? CHOMP_VOID :
                    c == '.' ? CHOMP_DOT : c == 'o' ? CHOMP_PATCH :
                    c == '-' ? CHOMP_DOOR : c == 'T' ? CHOMP_TUNNEL : CHOMP_EMPTY;
            if (x == START_X && y == START_Y) t = CHOMP_EMPTY;
            g->tile[y][x] = (uint8_t)t;
            if (t == CHOMP_DOT || t == CHOMP_PATCH) g->dots_left++;
        }
    g->dots_eaten = 0; g->bonus_given = 0; g->after_death = 0;
    reset_positions(g);
}

void chomp_new_game(chomp_game_t *g, uint32_t seed, uint32_t high) {
    /* volatile: the freestanding kernel provides no implicit memset. */
    volatile uint8_t *raw = (volatile uint8_t *)g;
    for (unsigned i = 0; i < sizeof *g; i++) raw[i] = 0;
    g->rng = seed ? seed : 0x1234567u;
    g->high = high;
    g->lives = 3; g->level = 1;
    new_level(g);
    g->state = CHOMP_READY; g->state_ms = 2600;
}

static void add_score(chomp_game_t *g, uint32_t points) {
    g->score += points;
    if (!g->extra_awarded && g->score >= 10000) {
        g->extra_awarded = 1; g->lives++;
        g->events |= CHOMP_EV_EXTRA_LIFE;
    }
    if (g->score > g->high) g->high = g->score;
}

static void popup(chomp_game_t *g, int x, int y, uint32_t value) {
    g->popup_x = x; g->popup_y = y; g->popup_value = value; g->popup_ms = 1000;
}

/* Returns nonzero when play must stop for this update. */
static int collisions(chomp_game_t *g) {
    for (int i = 0; i < CHOMP_GLITCHES; i++) {
        chomp_glitch_t *gl = &g->g[i];
        if ((gl->state != GLITCH_ACTIVE && gl->state != GLITCH_LEAVING)
                || gl->x != g->px || gl->y != g->py)
            continue;
        if (gl->quarantined) {
            uint32_t points = 200u << (g->chain < 3 ? g->chain : 3);
            g->chain++;
            add_score(g, points);
            popup(g, gl->x, gl->y, points);
            gl->state = GLITCH_EATEN; gl->quarantined = 0; gl->reverse = 0;
            g->freeze_ms = 600;
            g->events |= CHOMP_EV_GLITCH;
            return 1;
        }
        g->state = CHOMP_DYING; g->state_ms = 1600;
        g->events |= CHOMP_EV_DEATH;
        return 1;
    }
    return 0;
}

static void eat(chomp_game_t *g) {
    uint8_t *t = &g->tile[g->py][g->px];
    if (*t == CHOMP_DOT || *t == CHOMP_PATCH) {
        int patch = *t == CHOMP_PATCH;
        *t = CHOMP_EMPTY;
        g->dots_left--; g->dots_eaten++; g->life_dots++; g->idle_ms = 0;
        add_score(g, patch ? 50 : 10);
        g->events |= patch ? CHOMP_EV_PATCH : CHOMP_EV_DOT;
        if (patch) {
            g->quarantine_ms = chomp_quarantine_time(g->level);
            g->chain = 0;
            for (int i = 0; i < CHOMP_GLITCHES; i++) {
                chomp_glitch_t *gl = &g->g[i];
                if (gl->state == GLITCH_EATEN || gl->state == GLITCH_ENTERING) continue;
                if (gl->state == GLITCH_ACTIVE) gl->reverse = 1;
                gl->quarantined = g->quarantine_ms != 0;
            }
        }
        if ((g->dots_eaten == 70 && g->bonus_given == 0) ||
                (g->dots_eaten == 170 && g->bonus_given == 1)) {
            g->bonus_given++; g->bonus_on = 1; g->bonus_ms = 9500;
        }
        if (!g->dots_left) {
            g->state = CHOMP_CLEARED; g->state_ms = 2200;
            g->events |= CHOMP_EV_CLEAR;
        }
    }
    if (g->bonus_on && g->py == BONUS_Y && (g->px == 13 || g->px == 14)) {
        uint32_t value = chomp_bonus_value(g->level);
        g->bonus_on = 0;
        add_score(g, value);
        popup(g, 13, BONUS_Y, value);
        g->events |= CHOMP_EV_BONUS;
    }
}

static void move_player(chomp_game_t *g) {
    int x, y;
    if (g->wanted >= 0) {
        x = g->px; y = g->py; step_xy(&x, &y, g->wanted);
        if (open_tile(g, x, y)) g->pdir = g->wanted;
    }
    if (g->pdir < 0) return;
    x = g->px; y = g->py; step_xy(&x, &y, g->pdir);
    if (!open_tile(g, x, y)) return;
    g->px = x; g->py = y;
    eat(g);
}

static int choose(chomp_glitch_t *gl, chomp_game_t *g, int tx, int ty, int random) {
    int options[4], count = 0, best = CHOMP_NONE;
    int32_t best_distance = 0x7FFFFFFF;
    for (int d = 0; d < 4; d++) {
        int x = gl->x, y = gl->y;
        if (d == opposite(gl->dir)) continue;
        step_xy(&x, &y, d);
        if (!open_tile(g, x, y)) continue;
        options[count++] = d;
        int32_t dx = x - tx, dy = y - ty, distance = dx * dx + dy * dy;
        if (distance < best_distance) { best_distance = distance; best = d; }
    }
    if (!count) return opposite(gl->dir);
    return random ? options[random32(g) % (uint32_t)count] : best;
}

static void move_glitch(chomp_game_t *g, int i) {
    chomp_glitch_t *gl = &g->g[i];
    switch (gl->state) {
    case GLITCH_PEN:
        return;
    case GLITCH_LEAVING:
        if (gl->x < DOOR_X) { gl->x++; gl->dir = CHOMP_RIGHT; }
        else if (gl->x > DOOR_X) { gl->x--; gl->dir = CHOMP_LEFT; }
        else if (--gl->y <= OUTSIDE_Y) {
            gl->y = OUTSIDE_Y; gl->state = GLITCH_ACTIVE; gl->dir = CHOMP_LEFT;
        } else gl->dir = CHOMP_UP;
        return;
    case GLITCH_ENTERING:
        gl->dir = CHOMP_DOWN;
        if (++gl->y >= PEN_Y) { gl->y = PEN_Y; gl->state = GLITCH_LEAVING; }
        return;
    default:
        break;
    }
    if (gl->state == GLITCH_EATEN && gl->x == DOOR_X && gl->y == OUTSIDE_Y) {
        gl->state = GLITCH_ENTERING;
        return;
    }
    if (gl->reverse) {
        int x = gl->x, y = gl->y;
        gl->reverse = 0;
        gl->dir = opposite(gl->dir);
        step_xy(&x, &y, gl->dir);
        if (open_tile(g, x, y)) { gl->x = x; gl->y = y; return; }
    }
    int tx = DOOR_X, ty = OUTSIDE_Y;
    if (gl->state == GLITCH_ACTIVE) chomp_glitch_target(g, i, &tx, &ty);
    gl->dir = choose(gl, g, tx, ty, gl->state == GLITCH_ACTIVE && gl->quarantined);
    step_xy(&gl->x, &gl->y, gl->dir);
}

static void release_glitches(chomp_game_t *g) {
    static const int level1[CHOMP_GLITCHES] = { 0, 0, 30, 60 };
    static const int level2[CHOMP_GLITCHES] = { 0, 0, 0, 50 };
    static const int death[CHOMP_GLITCHES] = { 0, 0, 7, 17 };
    const int *limit = g->after_death ? death : g->level == 1 ? level1 :
                       g->level == 2 ? level2 : 0;
    uint32_t idle_limit = g->level < 5 ? 4000 : 3000;
    for (int i = 1; i < CHOMP_GLITCHES; i++) {
        if (g->g[i].state != GLITCH_PEN) continue;
        if (!limit || g->life_dots >= limit[i]) g->g[i].state = GLITCH_LEAVING;
        else if (g->idle_ms >= idle_limit) {
            g->g[i].state = GLITCH_LEAVING; g->idle_ms = 0;
        }
        return; /* Strict order: only the first waiting Glitch may leave. */
    }
}

void chomp_update(chomp_game_t *g, uint32_t ms, int direction) {
    g->events = 0;
    if (ms > 50) ms = 50;
    if (direction >= 0 && direction < 4) g->wanted = direction;
    sub(&g->popup_ms, ms);
    switch (g->state) {
    case CHOMP_READY:
        sub(&g->state_ms, ms);
        if (!g->state_ms) { g->state = CHOMP_PLAYING; g->events |= CHOMP_EV_START; }
        return;
    case CHOMP_DYING:
        sub(&g->state_ms, ms);
        if (g->state_ms) return;
        if (--g->lives <= 0) {
            g->lives = 0; g->state = CHOMP_GAME_OVER;
            g->events |= CHOMP_EV_GAME_OVER;
            return;
        }
        reset_positions(g); g->after_death = 1;
        g->state = CHOMP_READY; g->state_ms = 2000;
        return;
    case CHOMP_CLEARED:
        sub(&g->state_ms, ms);
        if (g->state_ms) return;
        g->level++;
        new_level(g);
        g->state = CHOMP_READY; g->state_ms = 2000;
        return;
    case CHOMP_GAME_OVER:
        return;
    default:
        break;
    }
    if (g->freeze_ms) { sub(&g->freeze_ms, ms); return; }
    if (g->bonus_on) { sub(&g->bonus_ms, ms); if (!g->bonus_ms) g->bonus_on = 0; }
    if (g->quarantine_ms) {
        sub(&g->quarantine_ms, ms);
        if (!g->quarantine_ms)
            for (int i = 0; i < CHOMP_GLITCHES; i++) g->g[i].quarantined = 0;
    } else if (g->mode_ms != FOREVER) {
        sub(&g->mode_ms, ms);
        if (!g->mode_ms) {
            g->mode_phase++;
            g->mode_ms = mode_length(g);
            for (int i = 0; i < CHOMP_GLITCHES; i++)
                if (g->g[i].state == GLITCH_ACTIVE) g->g[i].reverse = 1;
        }
    }
    g->idle_ms += ms;
    release_glitches(g);

    g->pacc += ms;
    while (g->pacc >= player_period(g)) {
        g->pacc -= player_period(g);
        move_player(g);
        if (collisions(g) || g->state != CHOMP_PLAYING) return;
    }
    for (int i = 0; i < CHOMP_GLITCHES; i++) {
        chomp_glitch_t *gl = &g->g[i];
        gl->acc += ms;
        while (gl->acc >= glitch_period(g, i)) {
            gl->acc -= glitch_period(g, i);
            move_glitch(g, i);
            if (collisions(g)) return;
        }
    }
}
