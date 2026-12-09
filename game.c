#include "AI8051U.H"
#include "game.h"
#include "oled.h"
#include "assets.h"
#include <math.h>

#define STATE_TITLE 0
#define STATE_PLAY  1
#define STATE_DYING 2
#define STATE_OVER  3

#define PLAY_TOP   8
#define PLAYER_Y   54
#define PLAYER_W   11
#define PLAYER_H   8

#define ENEMY_MAX    8
#define PBULLET_MAX  18
#define EBULLET_MAX  12
#define PARTICLE_MAX 20
#define STAR_MAX     24

#define PU_W 7
#define PU_H 7

typedef struct
{
    unsigned char active;
    unsigned char type;
    unsigned char x;
    unsigned char base_x;
    unsigned char y;
    unsigned char hp;
    unsigned char t;
    unsigned char hit;
} Enemy;

typedef struct
{
    unsigned char active;
    unsigned char x;
    unsigned char y;
    signed char vx;
    signed char vy;
    unsigned char kind;   /* 0 = gun, 1 = homing missile, 2 = piercing (player only) */
} Bullet;

typedef struct
{
    unsigned char active;
    unsigned char x;
    unsigned char y;
    signed char vx;
    signed char vy;
    unsigned char life;
} Particle;

/* ---------------- text (code memory) ---------------- */

static char code s_score[]   = "SCORE";
static char code s_lv[]      = "LV";
static char code s_hi[]      = "HI";
static char code s_title[]   = "AI8051U";
static char code s_plane[]   = "PLANE WAR";
static char code s_move[]    = "P32/P33 MOVE";
static char code s_auto[]    = "AUTO FIRE";
static char code s_press[]   = "PRESS ANY KEY";
static char code s_over[]    = "GAME OVER";
static char code s_press2[]  = "PRESS KEY";

static unsigned char code enemy_w[4] = {7, 7, 13, 15};
static unsigned char code enemy_h[4] = {6, 6, 8, 8};
static unsigned char code enemy_score[4] = {10, 15, 40, 80};

/* ---------------- state ---------------- */

static unsigned char state;
static unsigned int state_timer;
static unsigned int frame;
static unsigned long score;
static unsigned long hi_score;

static unsigned char lives;
static unsigned char power;
static unsigned int power_timer;
static unsigned char invuln;
static unsigned char fire_cd;
static unsigned int mis_timer;
static unsigned char mis_cd;
static unsigned char mis_side;

static unsigned char edata px;
static unsigned char edata py;

static unsigned char key_left;
static unsigned char key_right;
static unsigned char key_any;
static unsigned char prev_key;
static unsigned char cnt_l;
static unsigned char cnt_r;

static Enemy edata enemies[ENEMY_MAX];
static Bullet edata pbul[PBULLET_MAX];
static Bullet edata ebul[EBULLET_MAX];
static Particle edata parts[PARTICLE_MAX];

static unsigned char pu_active;
static unsigned char pu_x;
static unsigned char pu_y;
static unsigned char pu_type;   /* 0 = weapon 'P', 1 = missile 'M' */

static unsigned char edata star_x[STAR_MAX];
static unsigned char edata star_y[STAR_MAX];
static unsigned char edata star_sp[STAR_MAX];

static unsigned int edata rnd_state;

static unsigned char boss_active;
static unsigned char boss_hp;
static unsigned char boss_max;
static unsigned char boss_hit;
static unsigned char boss_x;
static unsigned char boss_y;
static unsigned char boss_fire;
static unsigned int boss_t;

static unsigned long next_boss;
static unsigned char wave;
static unsigned char spawn_cd;
static unsigned char kills;

/* ---------------- small helpers ---------------- */

static unsigned char rnd(void)
{
    if (rnd_state & 1) {
        rnd_state = (unsigned int)((rnd_state >> 1) ^ 0xB400);
    } else {
        rnd_state >>= 1;
    }
    return (unsigned char)rnd_state;
}

static unsigned char rnd_x(unsigned char w)
{
    return (unsigned char)(rnd() % (unsigned int)(128 - w));
}

static unsigned char get_level(void)
{
    unsigned char lv;

    lv = (unsigned char)(score / 400UL) + 1;
    if (lv > 9) {
        lv = 9;
    }
    return lv;
}

static unsigned char overlap(unsigned char ax, unsigned char ay,
                             unsigned char aw, unsigned char ah,
                             unsigned char bx, unsigned char by,
                             unsigned char bw, unsigned char bh)
{
    if ((unsigned int)ax + aw <= bx) return 0;
    if ((unsigned int)bx + bw <= ax) return 0;
    if ((unsigned int)ay + ah <= by) return 0;
    if ((unsigned int)by + bh <= ay) return 0;
    return 1;
}

static void read_input(void)
{
    if (P32 == 0) {
        if (cnt_l < 3) cnt_l++;
    } else {
        cnt_l = 0;
    }
    if (P33 == 0) {
        if (cnt_r < 3) cnt_r++;
    } else {
        cnt_r = 0;
    }
    key_left = (cnt_l >= 2);
    key_right = (cnt_r >= 2);
    key_any = (unsigned char)(key_left || key_right);
}

/* ---------------- particles / powerup ---------------- */

static void burst(unsigned char x, unsigned char y, unsigned char n)
{
    unsigned char i;
    unsigned char j;
    float angle;

    for (i = 0; i < n; i++) {
        for (j = 0; j < PARTICLE_MAX; j++) {
            if (!parts[j].active) {
                parts[j].active = 1;
                parts[j].x = x;
                parts[j].y = y;
                parts[j].life = (unsigned char)(8 + (rnd() & 7));
                angle = (float)i * 6.2831853f / (float)n;
                parts[j].vx = (signed char)(cos(angle) * 2.2f);
                parts[j].vy = (signed char)(sin(angle) * 2.2f);
                break;
            }
        }
    }
}

static void powerup_drop(unsigned char x, unsigned char y, unsigned char type)
{
    if (pu_active) {
        return;     /* single slot: never teleport/re-type a falling item */
    }
    pu_active = 1;
    pu_type = type;
    pu_x = (x > 120) ? 120 : x;
    pu_y = (y > 54) ? 54 : y;
}

static void enemy_kill(unsigned char i)
{
    unsigned char type;
    unsigned char ex;
    unsigned char ey;

    type = enemies[i].type;
    ex = enemies[i].x;
    ey = enemies[i].y;
    enemies[i].active = 0;
    score += (unsigned long)enemy_score[type];
    kills++;
    burst((unsigned char)(ex + (enemy_w[type] >> 1)),
          (unsigned char)(ey + (enemy_h[type] >> 1)), 8);
    if (type == 3) {
        /* carrier: 25% each P / M / life / bomb */
        powerup_drop((unsigned char)(ex + 4), (unsigned char)(ey + 3),
                     (unsigned char)(rnd() & 3));
    } else if (type == 2) {
        if ((rnd() & 3) == 0) {
            powerup_drop((unsigned char)(ex + 4), (unsigned char)(ey + 3), 0);
        } else if ((rnd() & 7) == 0) {
            powerup_drop((unsigned char)(ex + 4), (unsigned char)(ey + 3), 1);
        }
    }
    if (kills >= 30) {
        kills = 0;
        powerup_drop(rnd_x(PU_W), PLAY_TOP,
                     ((rnd() & 3) == 3) ? ((lives < 5) ? 2 : 0)
                                       : (mis_timer ? 0 : 1));
    }
}

static void player_hit(void)
{
    unsigned char i;

    if (invuln || lives == 0) {
        return;
    }
    lives--;
    invuln = 90;
    power = 0;
    power_timer = 0;
    burst((unsigned char)(px + 5), (unsigned char)(py + 4), 10);
    for (i = 0; i < EBULLET_MAX; i++) {
        ebul[i].active = 0;
    }
    if (lives == 0) {
        state = STATE_DYING;
        state_timer = 0;
    } else {
        px = 58;
        py = PLAYER_Y;
    }
}

/* ---------------- spawning ---------------- */

static void enemy_spawn(unsigned char type, unsigned char x)
{
    unsigned char i;
    unsigned char hp;

    for (i = 0; i < ENEMY_MAX; i++) {
        if (!enemies[i].active) {
            enemies[i].active = 1;
            enemies[i].type = type;
            enemies[i].x = x;
            enemies[i].base_x = x;
            enemies[i].y = PLAY_TOP;
            enemies[i].t = 0;
            enemies[i].hit = 0;
            hp = (type == 3) ? 6 : ((type == 2) ? 4 : 1);
            if (get_level() >= 6 && type >= 2) {
                hp++;
            }
            enemies[i].hp = hp;
            return;
        }
    }
}

static void spawn_wave(void)
{
    switch (wave) {
        case 0:
            enemy_spawn(0, rnd_x(7));
            break;
        case 1:
            enemy_spawn(0, 18);
            enemy_spawn(0, 60);
            enemy_spawn(0, 102);
            break;
        case 2:
            enemy_spawn(1, rnd_x(7));
            break;
        case 3:
            enemy_spawn(2, rnd_x(13));
            break;
        case 4:
            enemy_spawn(1, 20);
            enemy_spawn(1, 92);
            break;
        default:
            enemy_spawn(3, rnd_x(15));
            break;
    }
    wave++;
    if (wave >= 6) {
        wave = 0;
    }
}

static void pbullet_spawn(unsigned char x, unsigned char y,
                          signed char vx, signed char vy, unsigned char kind)
{
    unsigned char i;

    for (i = 0; i < PBULLET_MAX; i++) {
        if (!pbul[i].active) {
            pbul[i].active = 1;
            pbul[i].x = x;
            pbul[i].y = y;
            pbul[i].vx = vx;
            pbul[i].vy = vy;
            pbul[i].kind = kind;
            return;
        }
    }
}

static void missile_spawn(unsigned char x, unsigned char y)
{
    pbullet_spawn(x, y, 0, -3, 1);
}

static void ebullet_spawn(unsigned char x, unsigned char y, signed char vx, signed char vy)
{
    unsigned char i;

    if (x > 123) x = 123;
    if (y > 59) y = 59;
    for (i = 0; i < EBULLET_MAX; i++) {
        if (!ebul[i].active) {
            ebul[i].active = 1;
            ebul[i].x = x;
            ebul[i].y = y;
            ebul[i].vx = vx;
            ebul[i].vy = vy;
            ebul[i].kind = 0;
            return;
        }
    }
}

/* ---------------- boss ---------------- */

static void boss_start(void)
{
    boss_active = 1;
    boss_max = (unsigned char)(20 + (unsigned int)get_level() * 4);
    boss_hp = boss_max;
    boss_hit = 0;
    boss_x = 48;
    boss_y = 11;
    boss_fire = 80;
    boss_t = 0;
    spawn_cd = 60;
    next_boss = score + 1800UL;
}

static void boss_kill(void)
{
    boss_active = 0;
    score += 500UL;
    burst((unsigned char)(boss_x + 15), (unsigned char)(boss_y + 6), 16);
    powerup_drop((unsigned char)(boss_x + 12), (unsigned char)(boss_y + 10),
                 (lives < 5) ? 2 : ((power >= 3 && !mis_timer) ? 1 : 0));
    spawn_cd = 60;
    if (score > hi_score) {
        hi_score = score;
    }
}

/* ---------------- update ---------------- */

static void stars_init(void)
{
    unsigned char i;

    for (i = 0; i < STAR_MAX; i++) {
        star_x[i] = (unsigned char)(rnd() & 0x7F);
        star_y[i] = (unsigned char)(PLAY_TOP + (rnd() % 56));
        star_sp[i] = (unsigned char)(1 + (rnd() % 3));
    }
}

static void update_stars(void)
{
    unsigned char i;

    for (i = 0; i < STAR_MAX; i++) {
        star_y[i] = (unsigned char)(star_y[i] + star_sp[i]);
        if (star_y[i] > 63) {
            star_y[i] = (unsigned char)(PLAY_TOP + (rnd() & 3));
            star_x[i] = (unsigned char)(rnd() & 0x7F);
        }
    }
}

static void update_particles(void)
{
    unsigned char i;

    for (i = 0; i < PARTICLE_MAX; i++) {
        if (!parts[i].active) {
            continue;
        }
        parts[i].x = (unsigned char)(parts[i].x + parts[i].vx);
        parts[i].y = (unsigned char)(parts[i].y + parts[i].vy);
        if (parts[i].life) {
            parts[i].life--;
        }
        if (parts[i].life == 0 || parts[i].x > 127 || parts[i].y > 63) {
            parts[i].active = 0;
        }
    }
}

static void update_player(void)
{
    if (key_left && !key_right) {
        if (px < 2) {
            px = 0;
        } else {
            px = (unsigned char)(px - 2);
        }
    } else if (key_right && !key_left) {
        if (px > 115) {
            px = 117;
        } else {
            px = (unsigned char)(px + 2);
        }
    }

    if (fire_cd) {
        fire_cd--;
    }
    if (fire_cd == 0) {
        if (power == 0) {
            fire_cd = 9;
            pbullet_spawn((unsigned char)(px + 5), (unsigned char)(py - 3), 0, -4, 0);
        } else if (power == 1) {
            fire_cd = 7;
            pbullet_spawn((unsigned char)(px + 2), (unsigned char)(py - 3), 0, -4, 0);
            pbullet_spawn((unsigned char)(px + 8), (unsigned char)(py - 3), 0, -4, 0);
        } else if (power == 2) {
            fire_cd = 6;
            pbullet_spawn((unsigned char)(px + 1), (unsigned char)(py - 3), 0, -4, 0);
            pbullet_spawn((unsigned char)(px + 5), (unsigned char)(py - 3), 0, -4, 0);
            pbullet_spawn((unsigned char)(px + 9), (unsigned char)(py - 3), 0, -4, 0);
        } else {
            fire_cd = 7;
            /* center shot is kind 2: piercing */
            pbullet_spawn((unsigned char)(px + 5), (unsigned char)(py - 3), 0, -4, 2);
            pbullet_spawn((unsigned char)(px + 1), (unsigned char)(py - 3), 0, -4, 0);
            pbullet_spawn((unsigned char)(px + 9), (unsigned char)(py - 3), 0, -4, 0);
            pbullet_spawn((unsigned char)(px + 3), (unsigned char)(py - 3), -1, -3, 0);
            pbullet_spawn((unsigned char)(px + 7), (unsigned char)(py - 3), 1, -3, 0);
        }
    }

    if (mis_timer) {
        if (mis_cd) {
            mis_cd--;
        }
        if (mis_cd == 0) {
            mis_cd = 45;
            missile_spawn((unsigned char)(px + (mis_side ? 9 : 1)),
                          (unsigned char)(py - 7));
            mis_side ^= 1;
        }
    }
}

static void update_pbullets(void)
{
    unsigned char i;
    unsigned char j;
    unsigned char bx;
    unsigned char by;
    unsigned char bw;
    unsigned char bh;
    unsigned char dmg;
    unsigned char tx;
    unsigned char best_y;
    int mc;

    for (i = 0; i < PBULLET_MAX; i++) {
        if (!pbul[i].active) {
            continue;
        }

        if (pbul[i].kind == 1) {
            /* Homing missile: steer toward the nearest enemy above,
               else the boss center. vx clamped to [-2, 2]. */
            tx = 0;
            best_y = 0;
            for (j = 0; j < ENEMY_MAX; j++) {
                if (enemies[j].active && enemies[j].y < pbul[i].y &&
                    enemies[j].y >= best_y) {
                    best_y = enemies[j].y;
                    tx = (unsigned char)(enemies[j].x + (enemy_w[enemies[j].type] >> 1));
                }
            }
            if (best_y == 0) {
                if (boss_active &&
                    (unsigned char)(boss_y + 12) < pbul[i].y) {
                    tx = (unsigned char)(boss_x + 15);
                } else {
                    tx = (unsigned char)(pbul[i].x + 2);
                }
            }
            mc = (int)pbul[i].x + 2;
            if (mc < (int)tx && pbul[i].vx < 2) {
                pbul[i].vx++;
            } else if (mc > (int)tx && pbul[i].vx > -2) {
                pbul[i].vx--;
            }
        }

        pbul[i].x = (unsigned char)(pbul[i].x + pbul[i].vx);
        pbul[i].y = (unsigned char)(pbul[i].y + pbul[i].vy);
        if (pbul[i].y < PLAY_TOP || pbul[i].y > 62 || pbul[i].x > 126) {
            pbul[i].active = 0;
            continue;
        }

        if (pbul[i].kind == 1) {
            bx = (unsigned char)(pbul[i].x + 1);
            by = (unsigned char)(pbul[i].y + 1);
            bw = 3;
            bh = 5;
            dmg = 3;
        } else {
            bx = pbul[i].x;
            by = pbul[i].y;
            bw = 2;
            bh = 4;
            dmg = 1;
        }

        for (j = 0; j < ENEMY_MAX; j++) {
            if (!enemies[j].active) {
                continue;
            }
            if (overlap(bx, by, bw, bh,
                        enemies[j].x, enemies[j].y,
                        enemy_w[enemies[j].type], enemy_h[enemies[j].type])) {
                if (pbul[i].kind == 2 && enemies[j].hit) {
                    continue;   /* piercing: each enemy damaged once per pass */
                }
                if (pbul[i].kind != 2) {
                    pbul[i].active = 0;
                }
                if (pbul[i].kind == 2) { enemies[j].hit = 4; }
                if (enemies[j].hp > dmg) {
                    enemies[j].hp = (unsigned char)(enemies[j].hp - dmg);
                } else {
                    enemies[j].hp = 0;
                }
                if (enemies[j].hp == 0) {
                    enemy_kill(j);
                }
                if (pbul[i].kind != 2) {
                    break;
                }
            }
        }

        if (pbul[i].active && boss_active) {
            if (overlap(bx, by, bw, bh, boss_x, boss_y, 31, 12) &&
                !(pbul[i].kind == 2 && boss_hit)) {
                if (pbul[i].kind != 2) {
                    pbul[i].active = 0;
                }
                if (pbul[i].kind == 2) {
                    boss_hit = 4;
                }
                if (boss_hp > dmg) {
                    boss_hp = (unsigned char)(boss_hp - dmg);
                } else {
                    boss_hp = 0;
                }
                if (boss_hp == 0) {
                    boss_kill();
                }
            }
        }
    }
}

static void update_enemies(void)
{
    unsigned char i;
    unsigned char lv;
    int nx;
    int dx;
    signed char avx;
    float s;

    lv = get_level();
    for (i = 0; i < ENEMY_MAX; i++) {
        if (!enemies[i].active) {
            continue;
        }
        enemies[i].t++;

        switch (enemies[i].type) {
            case 0:
                enemies[i].y = (unsigned char)(enemies[i].y + ((lv >= 5) ? 2 : 1));
                break;
            case 1:
                enemies[i].y++;
                s = sin((float)enemies[i].t * 0.16f);
                nx = (int)enemies[i].base_x + (int)(s * 9.0f);
                if (nx < 0) {
                    nx = 0;
                }
                if (nx > 120) {
                    nx = 120;
                }
                enemies[i].x = (unsigned char)nx;
                break;
            case 2:
                if ((enemies[i].t & 1) == 0) {
                    enemies[i].y++;
                }
                if (enemies[i].t > 40 && (enemies[i].t % 60) == 0) {
                    /* tank aims at the player */
                    dx = (int)(px + 5) - (int)(enemies[i].x + 6);
                    avx = (dx > 8) ? 1 : ((dx < -8) ? -1 : 0);
                    ebullet_spawn((unsigned char)(enemies[i].x + 6),
                                  (unsigned char)(enemies[i].y + 8), avx, 2);
                }
                break;
            default:
                if ((enemies[i].t & 3) == 0) {
                    enemies[i].y++;
                }
                if (enemies[i].t > 50 && (enemies[i].t % 90) == 0) {
                    ebullet_spawn((unsigned char)(enemies[i].x + 7),
                                  (unsigned char)(enemies[i].y + 8), -1, 2);
                    ebullet_spawn((unsigned char)(enemies[i].x + 7),
                                  (unsigned char)(enemies[i].y + 8), 0, 3);
                    ebullet_spawn((unsigned char)(enemies[i].x + 7),
                                  (unsigned char)(enemies[i].y + 8), 1, 2);
                }
                break;
        }

        if (enemies[i].hit) {
            enemies[i].hit--;
        }
        if (enemies[i].y >= 64) {
            enemies[i].active = 0;
            continue;
        }
        if (overlap((unsigned char)(px + 2), (unsigned char)(py + 1), 7, 6,
                    enemies[i].x, enemies[i].y,
                    enemy_w[enemies[i].type], enemy_h[enemies[i].type])) {
            enemy_kill(i);
            player_hit();
        }
    }
}

static void update_ebullets(void)
{
    unsigned char i;

    for (i = 0; i < EBULLET_MAX; i++) {
        if (!ebul[i].active) {
            continue;
        }
        ebul[i].x = (unsigned char)(ebul[i].x + ebul[i].vx);
        ebul[i].y = (unsigned char)(ebul[i].y + ebul[i].vy);
        if (ebul[i].x > 127 || ebul[i].y > 63) {
            ebul[i].active = 0;
            continue;
        }
        /* 5x5 ring sprite, forgiving 3x3 center hitbox */
        if (overlap((unsigned char)(ebul[i].x + 1), (unsigned char)(ebul[i].y + 1), 3, 3,
                    (unsigned char)(px + 2), (unsigned char)(py + 1), 7, 6)) {
            ebul[i].active = 0;
            player_hit();
            if (state != STATE_PLAY) {
                break;
            }
        }
    }
}

static void update_powerup(void)
{
    unsigned char i;
    unsigned char pt;

    if (!pu_active) {
        return;
    }
    if (pu_y < 56) {
        pu_y++;
    } else {
        pu_active = 0;
        return;
    }
    if (overlap(pu_x, pu_y, PU_W, PU_H,
                (unsigned char)(px + 2), (unsigned char)(py + 1), 7, 6)) {
        pu_active = 0;
        pt = pu_type;
        if (pt == 1) {
            mis_timer = 1500;
            mis_cd = 10;
            mis_side = 0;
        } else if (pt == 2) {
            if (lives < 5) {
                lives++;
            } else {
                score += 200UL;
            }
        } else if (pt == 3) {
            /* bomb: clear enemy bullets, kill all normal enemies, 10 dmg to boss */
            for (i = 0; i < EBULLET_MAX; i++) {
                ebul[i].active = 0;
            }
            for (i = 0; i < ENEMY_MAX; i++) {
                if (enemies[i].active) {
                    enemy_kill(i);
                }
            }
            if (boss_active) {
                if (boss_hp <= 10) {
                    boss_hp = 0;
                    boss_kill();
                } else {
                    boss_hp = (unsigned char)(boss_hp - 10);
                    boss_hit = 4;
                }
            }
            score += 100UL;
        } else {
            if (power < 3) {
                power++;
            }
            power_timer = 900;
        }
        if (pt == 0 || pt == 1) {
            score += 50UL;
        }
        burst((unsigned char)(px + 5), (unsigned char)(py + 4), 8);
    }
}

static void update_boss(void)
{
    unsigned char i;
    float a;

    if (!boss_active) {
        return;
    }
    boss_t++;
    boss_x = (unsigned char)(48 + (int)(sin((float)boss_t * 0.04f) * 40.0f));
    boss_y = (unsigned char)(11 + (int)(sin((float)boss_t * 0.11f) * 2.0f));

    if (boss_hit) {
        boss_hit--;
    }
    if (boss_fire) {
        boss_fire--;
    } else {
        for (i = 0; i < 5; i++) {
            a = ((float)i - 2.0f) * 0.35f;
            ebullet_spawn((unsigned char)(boss_x + 15), (unsigned char)(boss_y + 11),
                          (signed char)(sin(a) * 2.5f),
                          (signed char)(cos(a) * 2.5f));
        }
        boss_fire = 55;
    }

    if (overlap((unsigned char)(px + 2), (unsigned char)(py + 1), 7, 6,
                boss_x, boss_y, 31, 12)) {
        player_hit();
    }
}

static void update_play(void)
{
    unsigned char lv;

    state_timer++;
    if (invuln) {
        invuln--;
    }
    if (power_timer) {
        power_timer--;
        if (power_timer == 0) {
            power = 0;
        }
    }
    if (mis_timer) {
        mis_timer--;
    }

    update_player();
    update_pbullets();
    update_enemies();
    if (state != STATE_PLAY) {
        return;
    }
    update_ebullets();
    if (state != STATE_PLAY) {
        return;
    }
    update_powerup();
    update_particles();
    update_boss();
    if (state != STATE_PLAY) {
        return;
    }

    if (!boss_active) {
        if (score >= next_boss) {
            boss_start();
        } else if (spawn_cd) {
            spawn_cd--;
        } else {
            spawn_wave();
            lv = get_level();
            if (lv >= 9) {
                spawn_cd = 16;
            } else {
                spawn_cd = (unsigned char)(50 - lv * 4);
            }
        }
    }

    if (score > hi_score) {
        hi_score = score;
    }
}

/* ---------------- draw ---------------- */

static void draw_stars(void)
{
    unsigned char i;

    for (i = 0; i < STAR_MAX; i++) {
        oled_pixel(star_x[i], star_y[i], 1);
        if (star_sp[i] >= 3) {
            oled_pixel(star_x[i], (unsigned char)(star_y[i] + 1), 1);
        }
    }
}

static void draw_powerup(void)
{
    if (!pu_active) {
        return;
    }
    oled_rect(pu_x, pu_y, (unsigned char)(pu_x + 6), (unsigned char)(pu_y + 6));
    if (pu_type == 2) {
        oled_bitmap((unsigned char)(pu_x + 1), (unsigned char)(pu_y + 1), 5, 5, spr_life);
    } else {
        oled_char((unsigned char)(pu_x + 1), (unsigned char)(pu_y + 1),
                  pu_type == 1 ? 'M' : (pu_type == 3 ? 'B' : 'P'));
    }
}

static void draw_enemies(void)
{
    unsigned char i;

    for (i = 0; i < ENEMY_MAX; i++) {
        if (!enemies[i].active) {
            continue;
        }
        if (enemies[i].hit && (frame & 1)) {
            continue;
        }
        switch (enemies[i].type) {
            case 0:
                oled_bitmap(enemies[i].x, enemies[i].y, 7, 6, spr_grunt);
                break;
            case 1:
                oled_bitmap(enemies[i].x, enemies[i].y, 7, 6, spr_zig);
                break;
            case 2:
                oled_bitmap(enemies[i].x, enemies[i].y, 13, 8, spr_tank);
                break;
            default:
                oled_bitmap(enemies[i].x, enemies[i].y, 15, 8, spr_carrier);
                break;
        }
    }
}

static void draw_bullets(void)
{
    unsigned char i;

    for (i = 0; i < PBULLET_MAX; i++) {
        if (pbul[i].active) {
            if (pbul[i].kind == 1) {
                oled_bitmap(pbul[i].x, pbul[i].y, 5, 7, spr_missile);
            } else if (pbul[i].kind == 2) {
                oled_vline(pbul[i].x, pbul[i].y, (unsigned char)(pbul[i].y + 4));
                if (pbul[i].x < 127) {
                    oled_vline((unsigned char)(pbul[i].x + 1), pbul[i].y,
                               (unsigned char)(pbul[i].y + 4));
                }
            } else {
                oled_vline(pbul[i].x, pbul[i].y, (unsigned char)(pbul[i].y + 3));
            }
        }
    }
    for (i = 0; i < EBULLET_MAX; i++) {
        if (ebul[i].active) {
            oled_bitmap(ebul[i].x, ebul[i].y, 5, 5, spr_bullet_e);
        }
    }
}

static void draw_player(void)
{
    if (invuln && (frame & 4)) {
        return;
    }
    oled_bitmap(px, py, PLAYER_W, PLAYER_H, spr_player);
    if (frame & 1) {
        oled_pixel((unsigned char)(px + 4), (unsigned char)(py + 8), 1);
        oled_pixel((unsigned char)(px + 6), (unsigned char)(py + 8), 1);
    } else {
        oled_pixel((unsigned char)(px + 5), (unsigned char)(py + 8), 1);
    }
}

static void draw_particles(void)
{
    unsigned char i;

    for (i = 0; i < PARTICLE_MAX; i++) {
        if (parts[i].active) {
            oled_pixel(parts[i].x, parts[i].y, 1);
        }
    }
}

static void draw_boss(void)
{
    if (!boss_active) {
        return;
    }
    if (boss_hit && (frame & 1)) {
        oled_fill_rect((unsigned char)(boss_x + 8), boss_y,
                       (unsigned char)(boss_x + 23), (unsigned char)(boss_y + 11));
        return;
    }
    oled_rect(boss_x, (unsigned char)(boss_y + 3),
              (unsigned char)(boss_x + 30), (unsigned char)(boss_y + 7));
    oled_rect((unsigned char)(boss_x + 8), boss_y,
              (unsigned char)(boss_x + 23), (unsigned char)(boss_y + 11));
    oled_fill_rect((unsigned char)(boss_x + 13), (unsigned char)(boss_y + 2),
                   (unsigned char)(boss_x + 18), (unsigned char)(boss_y + 4));
    oled_hline((unsigned char)(boss_x + 2), (unsigned char)(boss_x + 8),
               (unsigned char)(boss_y + 5));
    oled_hline((unsigned char)(boss_x + 23), (unsigned char)(boss_x + 29),
               (unsigned char)(boss_y + 5));
    oled_vline((unsigned char)(boss_x + 4), (unsigned char)(boss_y + 8),
               (unsigned char)(boss_y + 10));
    oled_vline((unsigned char)(boss_x + 27), (unsigned char)(boss_y + 8),
               (unsigned char)(boss_y + 10));
}

static void draw_boss_bar(void)
{
    unsigned int w;

    if (!boss_active) {
        return;
    }
    oled_rect(13, 8, 114, 11);
    if (boss_hp && boss_max) {
        w = ((unsigned int)boss_hp * 98U) / (unsigned int)boss_max;
        if (w) {
            oled_fill_rect(15, 9, (unsigned char)(14 + w), 10);
        }
    }
}

static void draw_hud(void)
{
    unsigned char i;

    oled_text(0, 0, s_score);
    oled_num(31, 0, score, 6);
    oled_text(70, 0, s_lv);
    oled_num(82, 0, (unsigned long)get_level(), 1);
    for (i = 0; i < lives && i < 5; i++) {
        oled_bitmap((unsigned char)(90 + i * 6), 1, 5, 5, spr_life);
    }
    if (power && mis_timer) {
        oled_char(121, 0, ((frame >> 5) & 1) ? 'M' : 'P');
    } else if (power) {
        if (lives >= 5) {
            oled_char(121, 0, 'P');
        } else {
            oled_char(117, 0, 'P');
            oled_char(123, 0, (char)('0' + power));
        }
    } else if (mis_timer) {
        oled_char(121, 0, 'M');
    }
}

static void draw_play(void)
{
    oled_clear();
    draw_stars();
    draw_powerup();
    draw_enemies();
    draw_bullets();
    if (state == STATE_PLAY) {
        draw_player();
    }
    draw_boss();
    draw_particles();
    draw_boss_bar();
    draw_hud();
}

static void draw_title(void)
{
    oled_clear();
    draw_stars();
    oled_text(43, 2, s_title);
    oled_text2(10, 12, s_plane);
    oled_text(37, 30, s_hi);
    oled_num(49, 30, hi_score, 6);
    oled_text(28, 40, s_move);
    oled_text(37, 48, s_auto);
    if ((state_timer >> 4) & 1) {
        oled_text(25, 56, s_press);
    }
}

static void draw_over(void)
{
    oled_clear();
    draw_stars();
    oled_text2(10, 8, s_over);
    oled_text(28, 30, s_score);
    oled_num(64, 30, score, 6);
    oled_text(37, 42, s_hi);
    oled_num(49, 42, hi_score, 6);
    if (state_timer > 30 && ((state_timer >> 4) & 1)) {
        oled_text(37, 56, s_press2);
    }
}

/* ---------------- public ---------------- */

static void clear_entities(void)
{
    unsigned char i;

    for (i = 0; i < ENEMY_MAX; i++) {
        enemies[i].active = 0;
    }
    for (i = 0; i < PBULLET_MAX; i++) {
        pbul[i].active = 0;
    }
    for (i = 0; i < EBULLET_MAX; i++) {
        ebul[i].active = 0;
    }
    for (i = 0; i < PARTICLE_MAX; i++) {
        parts[i].active = 0;
    }
}

static void game_start(void)
{
    clear_entities();
    score = 0;
    lives = 3;
    power = 0;
    power_timer = 0;
    mis_timer = 0;
    mis_cd = 0;
    mis_side = 0;
    pu_type = 0;
    invuln = 60;
    fire_cd = 0;
    px = 58;
    py = PLAYER_Y;
    pu_active = 0;
    boss_active = 0;
    next_boss = 1200UL;
    wave = 0;
    spawn_cd = 40;
    kills = 0;
    state = STATE_PLAY;
    state_timer = 0;
}

void game_init(unsigned int seed)
{
    rnd_state = (unsigned int)(seed | 1);
    frame = 0;
    score = 0;
    hi_score = 0;
    lives = 3;
    power = 0;
    power_timer = 0;
    mis_timer = 0;
    mis_cd = 0;
    mis_side = 0;
    pu_type = 0;
    invuln = 0;
    fire_cd = 0;
    px = 58;
    py = PLAYER_Y;
    pu_active = 0;
    boss_active = 0;
    next_boss = 1200UL;
    wave = 0;
    spawn_cd = 40;
    kills = 0;
    state = STATE_TITLE;
    state_timer = 0;
    prev_key = 0;
    cnt_l = 0;
    cnt_r = 0;
    key_left = 0;
    key_right = 0;
    key_any = 0;
    stars_init();
    clear_entities();
}

void game_update(void)
{
    read_input();
    frame++;
    update_stars();

    switch (state) {
        case STATE_TITLE:
            state_timer++;
            if (state_timer > 8 && key_any && !prev_key) {
                game_start();
            }
            break;
        case STATE_PLAY:
            update_play();
            break;
        case STATE_DYING:
            state_timer++;
            update_particles();
            if (state_timer > 40) {
                if (score > hi_score) {
                    hi_score = score;
                }
                state = STATE_OVER;
                state_timer = 0;
            }
            break;
        default:
            state_timer++;
            update_particles();
            if (state_timer > 30 && key_any && !prev_key) {
                game_start();
            }
            break;
    }

    prev_key = key_any;
}

void game_draw(void)
{
    switch (state) {
        case STATE_TITLE:
            draw_title();
            break;
        case STATE_OVER:
            draw_over();
            break;
        default:
            draw_play();
            break;
    }
}
