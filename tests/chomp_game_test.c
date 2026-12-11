/* Host tests for CHIP CHOMP rules (no VGA, keyboard or speaker). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../chomp_easter_egg/chomp_game.h"

static chomp_game_t g;

static int walkable(int t) {
    return t != CHOMP_WALL && t != CHOMP_VOID && t != CHOMP_DOOR;
}

static void play(int ms) {
    while (ms > 0) { chomp_update(&g, 10, CHOMP_NONE); ms -= 10; }
}

static void start_playing(void) {
    chomp_new_game(&g, 1, 0);
    play(2600);
    assert(g.state == CHOMP_PLAYING);
}

static void maze_checks(void) {
    chomp_new_game(&g, 1, 0);
    int dots = 0, patches = 0;
    for (int y = 0; y < CHOMP_H; y++)
        for (int x = 0; x < CHOMP_W; x++) {
            assert(g.tile[y][x] == g.tile[y][CHOMP_W - 1 - x] ||
                   (y == 16 && (x == 13 || x == 14)));
            dots += g.tile[y][x] == CHOMP_DOT;
            patches += g.tile[y][x] == CHOMP_PATCH;
        }
    assert(patches == 4 && dots + patches == g.dots_left && dots > 150);
    /* Every bit and patch disk is reachable from the start without doors. */
    static unsigned char seen[CHOMP_H][CHOMP_W];
    int qx[CHOMP_H * CHOMP_W], qy[CHOMP_H * CHOMP_W], head = 0, tail = 0, found = 0;
    qx[tail] = 13; qy[tail++] = 16; seen[16][13] = 1;
    while (head < tail) {
        int x = qx[head], y = qy[head++];
        int t = g.tile[y][x];
        if (t == CHOMP_DOT || t == CHOMP_PATCH) found++;
        static const int dx[4] = {0,-1,0,1}, dy[4] = {-1,0,1,0};
        for (int d = 0; d < 4; d++) {
            int nx = (x + dx[d] + CHOMP_W) % CHOMP_W, ny = y + dy[d];
            if (ny < 0 || ny >= CHOMP_H || seen[ny][nx] || !walkable(g.tile[ny][nx])) continue;
            seen[ny][nx] = 1; qx[tail] = nx; qy[tail++] = ny;
        }
    }
    assert(found == g.dots_left);
    /* No dead ends outside the Recycle Bin: Glitches never get trapped. */
    for (int y = 0; y < CHOMP_H; y++)
        for (int x = 0; x < CHOMP_W; x++) {
            if (!seen[y][x]) continue;
            int exits = 0;
            static const int dx[4] = {0,-1,0,1}, dy[4] = {-1,0,1,0};
            for (int d = 0; d < 4; d++) {
                int nx = (x + dx[d] + CHOMP_W) % CHOMP_W, ny = y + dy[d];
                exits += ny >= 0 && ny < CHOMP_H && walkable(g.tile[ny][nx]);
            }
            assert(exits >= 2);
        }
    printf("PASS: mirrored maze, %d bits + 4 patch disks all reachable, no dead ends\n", dots);
}

static void movement_and_tunnel(void) {
    start_playing();
    assert(g.px == 13 && g.py == 16 && g.pdir == CHOMP_LEFT);
    uint32_t before = g.score;
    play(125);
    assert(g.px == 12 && g.score == before + 10);
    /* A buffered turn is taken at the first opening, not before. */
    chomp_update(&g, 1, CHOMP_DOWN);
    play(125 * 3);
    assert(g.px == 9 && g.py == 16 && g.pdir == CHOMP_LEFT);
    play(125);
    assert(g.px == 9 && g.py == 17 && g.pdir == CHOMP_DOWN);
    /* Tunnel: wrap from the left edge to the right edge. */
    g.state = CHOMP_PLAYING;
    for (int i = 0; i < CHOMP_GLITCHES; i++) g.g[i].state = GLITCH_PEN;
    g.px = 0; g.py = 10; g.pdir = CHOMP_LEFT; g.wanted = CHOMP_LEFT; g.pacc = 0;
    play(125);
    assert(g.px == 27 && g.py == 10);
    /* Walls stop the chip. */
    g.px = 1; g.py = 1; g.pdir = CHOMP_UP; g.wanted = CHOMP_UP; g.pacc = 0;
    play(500);
    assert(g.px == 1 && g.py == 1);
    printf("PASS: steering, buffered turns, walls, tunnel wrap, bit scoring\n");
}

static void targeting(void) {
    start_playing();
    g.mode_phase = 1; /* chase */
    g.px = 6; g.py = 14; g.pdir = CHOMP_RIGHT;
    g.g[0].x = 1; g.g[0].y = 14;
    int x, y;
    chomp_glitch_target(&g, 0, &x, &y); assert(x == 6 && y == 14);
    chomp_glitch_target(&g, 1, &x, &y); assert(x == 10 && y == 14);
    chomp_glitch_target(&g, 2, &x, &y); assert(x == 15 && y == 14);
    g.g[3].x = 20; g.g[3].y = 20;
    chomp_glitch_target(&g, 3, &x, &y); assert(x == 6 && y == 14);
    g.g[3].x = 7; g.g[3].y = 14;
    chomp_glitch_target(&g, 3, &x, &y); assert(x == 0 && y == 23);
    g.mode_phase = 0;
    chomp_glitch_target(&g, 0, &x, &y); assert(x == 25 && y == -3);
    g.dots_left = 20; /* Bit Rot overclocks and ignores scatter */
    chomp_glitch_target(&g, 0, &x, &y); assert(x == 6 && y == 14);
    printf("PASS: four distinct Glitch personalities and scatter corners\n");
}

static void scatter_chase_reversal(void) {
    start_playing();
    assert(chomp_glitch_scatter(&g));
    int dir = g.g[0].dir;
    g.mode_ms = 5;
    g.g[0].acc = 0;
    chomp_update(&g, 10, CHOMP_NONE);
    assert(!chomp_glitch_scatter(&g) && g.g[0].reverse);
    (void)dir;
    printf("PASS: scatter/chase schedule reverses active Glitches\n");
}

static void release_order(void) {
    start_playing();
    chomp_update(&g, 1, CHOMP_NONE);
    assert(g.g[1].state != GLITCH_PEN);         /* Lag leaves immediately */
    assert(g.g[2].state == GLITCH_PEN && g.g[3].state == GLITCH_PEN);
    g.life_dots = 30; chomp_update(&g, 1, CHOMP_NONE);
    assert(g.g[2].state != GLITCH_PEN && g.g[3].state == GLITCH_PEN);
    /* Idle timer releases the next one when the chip stops eating. */
    g.life_dots = 31; g.idle_ms = 0;
    for (int i = 0; i < CHOMP_GLITCHES; i++) g.g[i].acc = 0;
    g.px = 1; g.py = 1; g.pdir = CHOMP_UP; g.wanted = CHOMP_UP;
    for (int i = 0; i < 4100 / 10; i++) {
        g.state = CHOMP_PLAYING;   /* ignore collisions; test only the idle timer */
        chomp_update(&g, 10, CHOMP_NONE);
    }
    assert(g.g[3].state != GLITCH_PEN);
    /* A leaving Glitch exits through the door and becomes active. */
    start_playing();
    play(3000);
    assert(g.g[1].state == GLITCH_ACTIVE);
    printf("PASS: Recycle Bin release order, dot limits, idle timer and exit path\n");
}

static void patch_and_eating(void) {
    start_playing();
    for (int i = 1; i < CHOMP_GLITCHES; i++) g.g[i].state = GLITCH_PEN;
    g.tile[1][2] = CHOMP_PATCH; g.dots_left++;
    g.px = 1; g.py = 1; g.pdir = CHOMP_RIGHT; g.wanted = CHOMP_RIGHT; g.pacc = 0;
    g.g[0].x = 5; g.g[0].y = 1; g.g[0].dir = CHOMP_LEFT; g.g[0].acc = 0;
    uint32_t score = g.score;
    play(125);
    assert(g.events & CHOMP_EV_PATCH);
    assert(g.score == score + 50 && g.quarantine_ms > 0 && g.g[0].quarantined);
    assert(g.g[0].reverse && g.g[1].quarantined);
    /* Catch the quarantined Glitch: 200, then the chain doubles. */
    g.g[0].reverse = 0; g.g[0].x = 3; g.g[0].y = 1;
    g.pacc = 0; score = g.score;
    for (int i = 0; i < 30 && g.g[0].state != GLITCH_EATEN; i++)
        chomp_update(&g, 10, CHOMP_NONE);
    assert(g.g[0].state == GLITCH_EATEN && g.score >= score + 200);
    assert(g.freeze_ms && g.popup_value == 200 && g.chain == 1);
    int px = g.px;
    play(500);
    assert(g.px == px);                          /* frozen while the score shows */
    g.g[1].state = GLITCH_ACTIVE; g.g[1].quarantined = 1;
    g.g[1].x = g.px + 1; g.g[1].y = g.py; g.g[1].dir = CHOMP_LEFT;
    g.freeze_ms = 0;
    for (int i = 0; i < 30 && g.g[1].state != GLITCH_EATEN; i++)
        chomp_update(&g, 10, CHOMP_NONE);
    assert(g.g[1].state == GLITCH_EATEN && g.popup_value == 400);
    /* Eaten Glitches return to the Recycle Bin and respawn. */
    g.freeze_ms = 0; g.quarantine_ms = 0;
    g.px = 1; g.py = 20; g.pdir = CHOMP_NONE; g.wanted = CHOMP_NONE;
    int respawned = 0;
    for (int i = 0; i < 1500 && !respawned; i++) {
        chomp_update(&g, 10, CHOMP_NONE);
        g.state = CHOMP_PLAYING;
        respawned = g.g[0].state == GLITCH_ACTIVE && !g.g[0].quarantined;
    }
    assert(respawned);
    printf("PASS: patch disks quarantine/reverse, 200-400 chain, freeze, eyes respawn\n");
}

static void death_and_lives(void) {
    start_playing();
    g.g[0].x = 11; g.g[0].y = 16; g.g[0].dir = CHOMP_RIGHT; g.g[0].acc = 0;
    g.g[0].quarantined = 0;
    for (int i = 0; i < 100 && g.state == CHOMP_PLAYING; i++) chomp_update(&g, 10, CHOMP_NONE);
    assert(g.state == CHOMP_DYING && (g.events & CHOMP_EV_DEATH));
    play(1600);
    assert(g.state == CHOMP_READY && g.lives == 2 && g.after_death);
    assert(g.px == 13 && g.py == 16 && g.g[2].state == GLITCH_PEN);
    g.lives = 1; g.state = CHOMP_DYING; g.state_ms = 10;
    chomp_update(&g, 10, CHOMP_NONE);
    assert(g.state == CHOMP_GAME_OVER && (g.events & CHOMP_EV_GAME_OVER));
    printf("PASS: collisions kill the chip, lives, respawn and game over\n");
}

static void level_bonus_extra(void) {
    start_playing();
    for (int i = 0; i < CHOMP_GLITCHES; i++) g.g[i].state = GLITCH_PEN;
    g.dots_eaten = 69; g.px = 13; g.py = 16; g.pacc = 0;
    g.pdir = CHOMP_LEFT; g.wanted = CHOMP_LEFT;
    play(125);
    assert(g.bonus_on && g.bonus_given == 1);
    g.px = 12; g.py = 12; g.pdir = CHOMP_RIGHT; g.wanted = CHOMP_RIGHT; g.pacc = 0;
    uint32_t score = g.score;
    play(125);
    assert(!g.bonus_on && g.score == score + 100 && (g.events & CHOMP_EV_BONUS));
    g.score = 9990; g.tile[1][2] = CHOMP_DOT; g.dots_left++;
    g.px = 1; g.py = 1; g.pdir = CHOMP_RIGHT; g.wanted = CHOMP_RIGHT; g.pacc = 0;
    int lives = g.lives;
    play(125);
    assert(g.lives == lives + 1 && g.extra_awarded && g.high >= 10000);
    /* Eat the last bit: level clears and the next level restocks. */
    for (int y = 0; y < CHOMP_H; y++)
        for (int x = 0; x < CHOMP_W; x++)
            if (g.tile[y][x] == CHOMP_DOT || g.tile[y][x] == CHOMP_PATCH)
                g.tile[y][x] = CHOMP_EMPTY;
    g.tile[1][3] = CHOMP_DOT; g.dots_left = 1;
    int cleared = 0;
    for (int i = 0; i < 13; i++) {
        chomp_update(&g, 10, CHOMP_NONE);
        cleared |= (g.events & CHOMP_EV_CLEAR) != 0;
    }
    assert(g.state == CHOMP_CLEARED && cleared);
    play(2200);
    assert(g.state == CHOMP_READY && g.level == 2 && g.dots_left > 150);
    assert(chomp_bonus_value(2) == 300 && chomp_quarantine_time(2) < chomp_quarantine_time(1));
    printf("PASS: bonus item, extra life at 10000, level clear and level 2\n");
}

static void autoplay_soak(void) {
    /* Random steering for many games: no crash, no out-of-maze positions. */
    for (unsigned seed = 1; seed <= 40; seed++) {
        chomp_new_game(&g, seed, 0);
        unsigned r = seed * 7919;
        for (int i = 0; i < 60000 && g.state != CHOMP_GAME_OVER; i++) {
            r = r * 1103515245u + 12345u;
            chomp_update(&g, 10, (r >> 16) % 9 < 4 ? (int)((r >> 20) & 3) : CHOMP_NONE);
            assert(walkable(g.tile[g.py][g.px]));
            for (int k = 0; k < CHOMP_GLITCHES; k++) {
                assert(g.g[k].x >= 0 && g.g[k].x < CHOMP_W && g.g[k].y >= 0 && g.g[k].y < CHOMP_H);
                assert(g.tile[g.g[k].y][g.g[k].x] != CHOMP_WALL);
            }
        }
    }
    printf("PASS: 40 randomized autoplay games stayed inside the maze\n");
}

int main(void) {
    maze_checks();
    movement_and_tunnel();
    targeting();
    scatter_chase_reversal();
    release_order();
    patch_and_eating();
    death_and_lives();
    level_bonus_extra();
    autoplay_soak();
    return 0;
}
