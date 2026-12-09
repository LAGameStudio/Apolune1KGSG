/*
 * main.c - Apolune 1K GSG cart entry: title, run, pause, results, initials and
 * the local top-ten board, plus the 2x present onto the GameStation Go screen.
 *
 * Controls
 *   Paddle                                  aim: knob position sets heading outright
 *   D-pad left/right                        turn
 *   D-pad up / down                         thrust / brake (double tap: jump, from echelon 10)
 *   Trackball                               strafe in screen space
 *   A or R1 / B or L1                       fire primary / secondary
 *   X or Y (hold)                           shield
 *   R2 / L2                                 cycle primary / secondary gun
 *   Keypad 0-9                              fire slot gun;  * key: random gun;  # key NN: gun NN
 *   Select / Start (play)                   choose special / fire it
 *   Coin                                    pause;  Start or Coin resumes, Select in pause ends the run
 *   Start or Coin (title)                   start a run
 *   Home                                    settings and controls guide
 */
#include "apo.h"
#include <stdio.h>

#define APO_MAGIC 0x41503157u /* "AP1W" */
#define BOARD_FILE "apolune1k_gsg_board.txt"
#define SETTINGS_FILE "apolune1k_gsg_settings.txt"
#define ATTRACT_ECHELON 6
#define GUIDE_PAGES 7

/* ---- settings ------------------------------------------------------------------ */
static void settings_defaults(apo_settings *c)
{
    c->music = 8; c->effects = 10; c->paddle_aim = 1; c->strafe = 3; c->shake = 1; c->trackball = 1; c->hit_flash = 1;
}

static void settings_load(apo_state *s, const gsg_host *host)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", host->data_dir ? host->data_dir : ".", SETTINGS_FILE);
    settings_defaults(&s->cfg);
    FILE *f = fopen(path, "r");
    if (!f) return;
    char name[32];
    int v;
    while (fscanf(f, "%31s %d", name, &v) == 2) {
        if (!strcmp(name, "music")) s->cfg.music = imin(10, imax(0, v));
        else if (!strcmp(name, "effects")) s->cfg.effects = imin(10, imax(0, v));
        else if (!strcmp(name, "paddle_aim")) s->cfg.paddle_aim = v != 0;
        else if (!strcmp(name, "strafe")) s->cfg.strafe = imin(5, imax(0, v));
        else if (!strcmp(name, "shake")) s->cfg.shake = v != 0;
        else if (!strcmp(name, "trackball")) s->cfg.trackball = v != 0;
        else if (!strcmp(name, "hit_flash")) s->cfg.hit_flash = v != 0;
    }
    fclose(f);
}

static void settings_save(apo_state *s, const gsg_host *host)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s", host->data_dir ? host->data_dir : ".", SETTINGS_FILE);
    FILE *f = fopen(path, "w");
    if (!f) { host->log("could not write %s", path); return; }
    fprintf(f, "music %d\neffects %d\npaddle_aim %d\ntrackball %d\nstrafe %d\nshake %d\nhit_flash %d\n",
            s->cfg.music, s->cfg.effects, s->cfg.paddle_aim, s->cfg.trackball, s->cfg.strafe, s->cfg.shake, s->cfg.hit_flash);
    fclose(f);
}

enum { SET_MUSIC, SET_EFFECTS, SET_PADDLE, SET_TRACKBALL, SET_STRAFE, SET_SHAKE, SET_HITFLASH, SET_GUIDE, SET_CLOSE, SET_COUNT };

static void open_settings(apo_state *s)
{
    s->settings_from = s->mode;
    s->mode = MODE_SETTINGS;
    s->settings_sel = 0;
    s->settings_page = 0;
    s->mode_t = 0;
    sfx(s, SFX_MENU, 1.1f);
}

static void close_settings(apo_state *s, const gsg_host *host)
{
    if (s->settings_dirty) settings_save(s, host), s->settings_dirty = 0;
    s->mode = s->settings_from;
    s->mode_t = 0;
    sfx(s, SFX_MENU, 0.9f);
}

static void settings_input(apo_state *s, const gsg_host *host, const gsg_input *in)
{
    uint32_t pr = in->pressed;
    if (pr & GSG_BTN_HOME) { close_settings(s, host); return; }
    if (s->settings_page > 0) {
        /* Controls guide: left / right turn pages, B returns to the list. */
        if (pr & (GSG_BTN_RIGHT | GSG_BTN_R2 | GSG_BTN_A)) {
            if (s->settings_page < GUIDE_PAGES) s->settings_page++, sfx(s, SFX_MENU, 1.2f);
            else if (pr & GSG_BTN_A) s->settings_page = 0, sfx(s, SFX_MENU, 1.f);
        }
        if ((pr & (GSG_BTN_LEFT | GSG_BTN_L2)) && s->settings_page > 1) s->settings_page--, sfx(s, SFX_MENU, 1.1f);
        if (pr & (GSG_BTN_B | GSG_BTN_START)) s->settings_page = 0, sfx(s, SFX_MENU, 1.f);
        return;
    }
    if (pr & GSG_BTN_UP) s->settings_sel = (s->settings_sel + SET_COUNT - 1) % SET_COUNT, sfx(s, SFX_MENU, 1.2f);
    if (pr & GSG_BTN_DOWN) s->settings_sel = (s->settings_sel + 1) % SET_COUNT, sfx(s, SFX_MENU, 1.2f);
    int step = (pr & GSG_BTN_RIGHT) ? 1 : (pr & GSG_BTN_LEFT) ? -1 : 0;
    int confirm = (pr & (GSG_BTN_A | GSG_BTN_START)) != 0;
    if (pr & GSG_BTN_B) { close_settings(s, host); return; }
    apo_settings *c = &s->cfg;
    int changed = 0;
    switch (s->settings_sel) {
    case SET_MUSIC: if (step) c->music = imin(10, imax(0, c->music + step)), changed = 1; break;
    case SET_EFFECTS: if (step) c->effects = imin(10, imax(0, c->effects + step)), changed = 1; break;
    case SET_PADDLE: if (step || confirm) c->paddle_aim = !c->paddle_aim, changed = 1; break;
    case SET_TRACKBALL: if (step || confirm) c->trackball = !c->trackball, changed = 1; break;
    case SET_STRAFE: if (step && c->trackball) c->strafe = imin(5, imax(0, c->strafe + step)), changed = 1; break;
    case SET_SHAKE: if (step || confirm) c->shake = !c->shake, changed = 1; break;
    case SET_HITFLASH: if (step || confirm) c->hit_flash = !c->hit_flash, changed = 1; break;
    case SET_GUIDE: if (confirm || step > 0) s->settings_page = 1, sfx(s, SFX_MENU, 1.2f); break;
    case SET_CLOSE: if (confirm) { close_settings(s, host); return; } break;
    }
    if (changed) s->settings_dirty = 1, sfx(s, SFX_SWITCH, 1.f + 0.04f * c->effects);
}

static void board_path(const gsg_host *host, char *out, size_t n)
{
    const char *dir = host->data_dir ? host->data_dir : ".";
    snprintf(out, n, "%s/%s", dir, BOARD_FILE);
}

static void board_load(apo_state *s, const gsg_host *host)
{
    char path[512];
    board_path(host, path, sizeof path);
    memset(s->board, 0, sizeof s->board);
    FILE *f = fopen(path, "r");
    if (f) {
        for (int i = 0; i < BOARD_SIZE; i++) {
            char ini[8] = {0};
            int sc, k, e;
            if (fscanf(f, "%3s %d %d %d", ini, &sc, &k, &e) != 4) break;
            memcpy(s->board[i].init, ini, 3);
            s->board[i].score = sc; s->board[i].kills = k; s->board[i].echelon = e;
        }
        fclose(f);
    }
    s->board_loaded = 1;
}

static void board_save(apo_state *s, const gsg_host *host)
{
    char path[512];
    board_path(host, path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) { host->log("could not write %s", path); return; }
    for (int i = 0; i < BOARD_SIZE; i++)
        if (s->board[i].score > 0)
            fprintf(f, "%s %d %d %d\n", s->board[i].init, s->board[i].score, s->board[i].kills, s->board[i].echelon);
    fclose(f);
}

static int board_rank(apo_state *s, int score)
{
    if (score <= 0) return -1;
    for (int i = 0; i < BOARD_SIZE; i++)
        if (score > s->board[i].score) return i;
    return -1;
}

static void start_attract(apo_state *s)
{
    s->attract = 1;
    sim_reset(s, ATTRACT_ECHELON);
    s->banner_t = 0;
}

static void enter_title(apo_state *s)
{
    s->mode = MODE_TITLE;
    s->mode_t = 0;
    s->practice_echelon = 0;
    s->practice_digits = 0;
    start_attract(s);
    s->title_biome = (int)(apo_rand(s) % (uint32_t)APO_BIOME_COUNT);
    s->biome = s->title_biome;
}

static void init(const gsg_host *host, void *mem)
{
    apo_state *s = (apo_state *)mem;
    s->magic = APO_MAGIC;
    s->rng = 0x1F2E3D4Cu;
    board_load(s, host);
    settings_load(s, host);
    enter_title(s);
    /* Boot opens on the credits; the title waits behind them. */
    s->mode = MODE_CREDITS;
    s->mode_t = 0;
    host->log("Apolune 1K GSG: D-pad flies, trackball strafes, A/B fire, X/Y shield, paddle aims, keypad fires slots, Home opens Settings");
    GSG_WATCH(host, apo_state, mode, GSG_WATCH_I32);
    host->watch("kills", GSG_WATCH_I32, offsetof(apo_state, p) + offsetof(apo_player, kills));
    host->watch("echelon", GSG_WATCH_I32, offsetof(apo_state, p) + offsetof(apo_player, echelon));
    host->watch("score", GSG_WATCH_I32, offsetof(apo_state, p) + offsetof(apo_player, score));
    host->watch("hull", GSG_WATCH_F32, offsetof(apo_state, p) + offsetof(apo_player, hull));
    host->watch("energy", GSG_WATCH_F32, offsetof(apo_state, p) + offsetof(apo_player, energy));
    GSG_WATCH(host, apo_state, rng, GSG_WATCH_HEX32);
}

static void reload(const gsg_host *host, void *mem)
{
    apo_state *s = (apo_state *)mem;
    if (s->magic != APO_MAGIC) init(host, mem);
}

/* ---- screens ------------------------------------------------------------------ */
static void draw_panel(gsgfx *g, int x, int y, int w, int h, uint16_t edge)
{
    gsgfx_rect(g, x, y, w, h, gsg_rgb(4, 6, 14), 215);
    gsgfx_frame(g, x, y, w, h, edge);
}

static void draw_title(apo_state *s, gsgfx *g)
{
    uint16_t accent = rgb565(APO_BIOMES[s->biome].accent);
    gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(0, 0, 0), 120);
    float t = s->elapsed;
    /* Logo, with the spore-to-summit ship drawn growing beside it. */
    int lvl = ((int)(t * 1.5f)) % 21;
    draw_player_ship(g, APO_W / 2, 58, -PI_F * 0.5f + sinf(t) * 0.2f, lvl, (1.f + fminf(0.9f, lvl * 0.055f)) * 1.6f, 0, 1, t);
    text_center(g, 86, 3, gsg_rgb(235, 245, 255), "APOLUNE 1K");
    text_center(g, 112, 2, accent, "GSG");
    text_center(g, 134, 1, gsg_rgb(150, 170, 200), "A PROCEDURAL EVOLUTIONARY SHOOT-EM-UP");
    if ((s->mode_t / 30) % 2 == 0) text_center(g, 158, 1, gsg_rgb(255, 255, 255), "PRESS START");
    char buf[64];
    if (s->practice_digits > 0) {
        snprintf(buf, sizeof buf, "PRACTICE FROM ECHELON %d", s->practice_echelon);
        text_center(g, 172, 1, gsg_rgb(255, 200, 120), buf);
    } else text_center(g, 172, 1, gsg_rgb(110, 125, 150), "KEYPAD: TYPE AN ECHELON TO PRACTICE");
    int y = 192;
    text_center(g, y, 1, gsg_rgb(170, 190, 215), "PADDLE AIMS   D-PAD FLIES   TRACKBALL STRAFES");
    text_center(g, y + 11, 1, gsg_rgb(170, 190, 215), "A B FIRE   X Y SHIELD   KEYPAD FIRES GUN SLOTS");
    text_center(g, y + 22, 1, gsg_rgb(170, 190, 215), "SELECT PICKS A SPECIAL   START FIRES IT   COIN PAUSES");
    if (s->board[0].score > 0) {
        snprintf(buf, sizeof buf, "BEST %s %d", s->board[0].init, s->board[0].score);
        text_center(g, y + 38, 1, gsg_rgb(255, 220, 100), buf);
    }
    text_center(g, APO_H - 12, 1, gsg_rgb(90, 100, 120), "HOME: SETTINGS AND CONTROLS   SELECT: LEADERBOARD");
}

static void draw_results(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    char buf[64];
    int a = s->dead_t < 150 ? 0 : 255;
    if (!a) return;
    draw_panel(g, 110, 50, 260, 170, rgb565(APO_BIOMES[s->biome].accent));
    text_center(g, 62, 2, gsg_rgb(255, 120, 110), "SHIP LOST");
    snprintf(buf, sizeof buf, "SCORE   %d", p->score); text_shadow(g, 140, 92, 1, gsg_rgb(255, 255, 255), buf);
    snprintf(buf, sizeof buf, "KILLS   %d", p->kills); text_shadow(g, 140, 106, 1, gsg_rgb(220, 230, 250), buf);
    snprintf(buf, sizeof buf, "ECHELON %d %s", p->echelon, APO_TITLES[imin(p->echelon, MAX_ECHELON)]); text_shadow(g, 140, 120, 1, gsg_rgb(220, 230, 250), buf);
    snprintf(buf, sizeof buf, "HULLS   %d", p->shells_lost); text_shadow(g, 140, 134, 1, gsg_rgb(220, 230, 250), buf);
    snprintf(buf, sizeof buf, "COINS   %d", p->coins); text_shadow(g, 140, 148, 1, gsg_rgb(255, 220, 100), buf);
    snprintf(buf, sizeof buf, "TIME    %d:%02d", (int)p->time_alive / 60, (int)p->time_alive % 60); text_shadow(g, 140, 162, 1, gsg_rgb(220, 230, 250), buf);
    if (p->practice) text_center(g, 182, 1, gsg_rgb(150, 160, 180), "PRACTICE RUN: NOT RANKED");
    if ((s->mode_t / 30) % 2 == 0) text_center(g, 200, 1, gsg_rgb(255, 255, 255), "PRESS START");
}

static void draw_initials(apo_state *s, gsgfx *g)
{
    char buf[32];
    draw_panel(g, 120, 70, 240, 120, rgb565(APO_BIOMES[s->biome].accent));
    text_center(g, 82, 1, gsg_rgb(255, 220, 100), "NEW HIGH SCORE");
    snprintf(buf, sizeof buf, "RANK %d   %d", s->board_new_rank + 1, s->p.score);
    text_center(g, 96, 1, gsg_rgb(230, 240, 255), buf);
    for (int i = 0; i < 3; i++) {
        char c[2] = {s->initials[i], 0};
        int x = APO_W / 2 - 40 + i * 30;
        text_shadow(g, x, 120, 3, i == s->initials_pos ? gsg_rgb(255, 255, 255) : gsg_rgb(140, 160, 190), c);
        if (i == s->initials_pos && (s->mode_t / 15) % 2 == 0) gsgfx_rect(g, x, 146, 24, 2, gsg_rgb(255, 255, 255), 255);
    }
    text_center(g, 166, 1, gsg_rgb(150, 170, 200), "UP DOWN LETTER   A CONFIRM");
}

static void draw_board(apo_state *s, gsgfx *g)
{
    char buf[64];
    gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(0, 0, 0), 140);
    draw_panel(g, 80, 24, 320, 222, rgb565(APO_BIOMES[s->biome].accent));
    text_center(g, 34, 2, gsg_rgb(235, 245, 255), "LEADERBOARD");
    text_shadow(g, 96, 58, 1, gsg_rgb(120, 140, 170), "RANK  NAME   SCORE   KILLS  ECH");
    for (int i = 0; i < BOARD_SIZE; i++) {
        apo_entry *e = &s->board[i];
        uint16_t c = i == s->board_new_rank ? gsg_rgb(255, 230, 120) : gsg_rgb(220, 230, 250);
        if (e->score > 0) snprintf(buf, sizeof buf, "%2d    %-3s %8d %7d %4d", i + 1, e->init, e->score, e->kills, e->echelon);
        else snprintf(buf, sizeof buf, "%2d    ---        -       -    -", i + 1);
        text_shadow(g, 96, 74 + i * 15, 1, c, buf);
    }
    text_center(g, 230, 1, gsg_rgb(130, 140, 160), "LOCAL   PRESS START");
}

/* Controls guide: a GameStation Go schematic with each page's controls lit
 * and its text on the drawn screen. */
static const struct { const char *title; unsigned hi; const char *lines[9]; } GUIDE[GUIDE_PAGES] = {
    {"AIM AND FLY", CT_PADDLE | CT_DPAD, {
        "Turn paddle and your ship faces where",
        "it points at once, with centre pointing",
        "up. D-pad left and right turn it more",
        "gradually, while up and down thrust and",
        "brake.",
        "",
        "From echelon 10, double tap up to jump",
        "forward. Down, left and right jumps",
        "follow at echelons 14 and 20."}},
    {"STRAFE", CT_BALL, {
        "Roll trackball and your ship slides",
        "whichever way it rolls without turning,",
        "so you can dodge and keep your aim.",
        "",
        "Settings sets strafe speed, or turns",
        "TRACKBALL off to ignore the ball and",
        "its click entirely.", "", ""}},
    {"FIRE AND SHIELD", CT_FACE | CT_SHOULDER, {
        "A or R1 fires your primary gun, and B",
        "or L1 fires your secondary gun. Hold X",
        "or Y to raise a shield. It spends energy",
        "only on hits it absorbs.",
        "",
        "R2 steps your primary gun and L2 steps",
        "your secondary gun through every gun",
        "your hull carries.", ""}},
    {"KEYPAD GUN SLOTS", CT_KEYPAD, {
        "Keys 0 to 9 hold your ten best guns,",
        "and holding a key fires its gun.",
        "Press * then a key to load that slot",
        "with a random gun. Press # then a key",
        "and a code from 01 to 45 to load a",
        "chosen gun. Press * or # again to",
        "abort, or press both together to",
        "restore your ten best guns.",
        "Codes appear on each slot in play."}},
    {"SPECIALS", CT_SELECT | CT_START, {
        "Select steps through specials you",
        "carry; Start fires the one shown.",
        "Chain lightning hits every alien.",
        "Boarding spike takes nearest alien,",
        "which fights for you for 14 s.",
        "Giant Homer turns alien fire home.",
        "Fatman sweeps the field clean.",
        "Heavy hulls drop lightning and homers;",
        "crates carry fatmen and spikes."}},
    {"STAR MERCHANT", CT_DPAD | CT_PADDLE | CT_KEYPAD | CT_FACE, {
        "A merchant stops after rungs 5, 10,",
        "15, 20 and every ten to 90, for 30",
        "seconds. D-pad, paddle or a keypad",
        "digit picks a ware; hold A 3 seconds",
        "to buy it, and B sends it on.",
        "Guns sell ahead of their echelon.",
        "Ram and drill fit your nose. One of",
        "overshield, fatman or UFOs per visit."}},
    {"PAUSE AND SETTINGS", CT_START | CT_SELECT | CT_HOME | CT_COIN, {
        "Coin pauses play, and Start or Coin",
        "resumes it. Select ends a paused run.",
        "",
        "Home opens Settings from title, play or",
        "pause, and closes it again.",
        "",
        "On title, type an echelon on keypad to",
        "start a practice run from there.", ""}},
};

static void draw_guide(apo_state *s, gsgfx *g)
{
    int page = s->settings_page - 1;
    int scr[4];
    gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(0, 0, 0), 225);
    draw_controller(g, 35, 6, GUIDE[page].hi, s->elapsed + s->mode_t / 60.f, scr);
    uint16_t accent = rgb565(APO_BIOMES[s->biome].accent);
    pf_text(g, scr[0] + 6, scr[1] + 6, 1, accent, GUIDE[page].title);
    char buf[32];
    snprintf(buf, sizeof buf, "%d/%d", page + 1, GUIDE_PAGES);
    pf_text(g, scr[0] + scr[2] - 6 - pf_width(buf, 1), scr[1] + 6, 1, gsg_rgb(110, 125, 150), buf);
    gsgfx_rect(g, scr[0] + 6, scr[1] + 16, scr[2] - 12, 1, gsgfx_scale(accent, 90), 255);
    for (int i = 0; i < 9; i++)
        if (GUIDE[page].lines[i] && GUIDE[page].lines[i][0])
            pf_text(g, scr[0] + 6, scr[1] + 22 + i * 13, 1, gsg_rgb(220, 230, 250), GUIDE[page].lines[i]);
    text_center(g, APO_H - 26, 1, gsg_rgb(170, 190, 215), "LEFT RIGHT TURN PAGES   B BACK   HOME CLOSE");
    text_center(g, APO_H - 14, 1, gsg_rgb(90, 100, 120), "CONTROLS GUIDE");
}

static void draw_settings(apo_state *s, gsgfx *g)
{
    if (s->settings_page > 0) { draw_guide(s, g); return; }
    apo_settings *c = &s->cfg;
    char buf[64];
    gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(0, 0, 0), 150);
    draw_panel(g, 100, 30, 280, 200, rgb565(APO_BIOMES[s->biome].accent));
    text_center(g, 42, 2, gsg_rgb(235, 245, 255), "SETTINGS");
    static const char *names[SET_COUNT] = {"MUSIC", "EFFECTS", "PADDLE AIM", "TRACKBALL", "STRAFE SPEED", "SCREEN SHAKE", "HIT FLASH", "CONTROLS GUIDE", "CLOSE"};
    for (int i = 0; i < SET_COUNT; i++) {
        int y = 70 + i * 15 + (i >= SET_GUIDE ? 6 : 0);
        int sel = i == s->settings_sel;
        int grey = i == SET_STRAFE && !c->trackball;   /* strafe speed means nothing with the ball off */
        uint16_t c1 = grey ? gsg_rgb(70, 78, 96) : sel ? gsg_rgb(255, 255, 255) : gsg_rgb(150, 165, 195);
        if (sel) gsgfx_rect(g, 110, y - 4, 260, 15, rgb565(APO_BIOMES[s->biome].accent), 60);
        text_shadow(g, 120, y, 1, c1, names[i]);
        buf[0] = 0;
        switch (i) {
        case SET_MUSIC: snprintf(buf, sizeof buf, "< %d >", c->music); break;
        case SET_EFFECTS: snprintf(buf, sizeof buf, "< %d >", c->effects); break;
        case SET_PADDLE: snprintf(buf, sizeof buf, "%s", c->paddle_aim ? "ON" : "OFF"); break;
        case SET_TRACKBALL: snprintf(buf, sizeof buf, "%s", c->trackball ? "ON" : "OFF"); break;
        case SET_STRAFE: if (c->strafe) snprintf(buf, sizeof buf, "< %d >", c->strafe); else snprintf(buf, sizeof buf, "< OFF >"); break;
        case SET_SHAKE: snprintf(buf, sizeof buf, "%s", c->shake ? "ON" : "OFF"); break;
        case SET_HITFLASH: snprintf(buf, sizeof buf, "%s", c->hit_flash ? "ON" : "OFF"); break;
        }
        if (buf[0]) text_shadow(g, 360 - pf_width(buf, 1), y, 1, c1, buf);
        if (i <= SET_STRAFE && i != SET_PADDLE && i != SET_TRACKBALL && !grey) {
            int v = i == SET_MUSIC ? c->music : i == SET_EFFECTS ? c->effects : c->strafe * 2;
            gsgfx_rect(g, 230, y + 2, 60, 3, gsg_rgb(30, 36, 50), 255);
            gsgfx_rect(g, 230, y + 2, v * 6, 3, rgb565(APO_BIOMES[s->biome].accent), 255);
        }
    }
    text_center(g, 214, 1, gsg_rgb(110, 125, 150), "D-PAD CHOOSES AND CHANGES   HOME CLOSES");
}

/* ---- present: 480x270 doubled onto 1024x600, centred, with a lit frame ---------- */
static void present(apo_state *s, const gsg_host *host)
{
    uint16_t *fb = host->fb;
    int pitch = host->pitch;
    float sx = 0, sy = 0;
    if (s->shake > 0.05f && s->cfg.shake) {
        sx = apo_frand(s, -s->shake, s->shake);
        sy = apo_frand(s, -s->shake, s->shake);
    }
    int ox = APO_OX + (int)sx * 2, oy = APO_OY + (int)sy * 2;
    for (int y = 0; y < GSG_SCREEN_H; y++) {
        uint16_t *row = fb + y * pitch;
        for (int x = 0; x < GSG_SCREEN_W; x++) row[x] = 0;
    }
    for (int y = 0; y < APO_H; y++) {
        int dy = oy + y * 2;
        if (dy < 0 || dy + 1 >= GSG_SCREEN_H) continue;
        const uint16_t *src = s->screen + y * APO_W;
        uint16_t *d0 = fb + dy * pitch, *d1 = d0 + pitch;
        for (int x = 0; x < APO_W; x++) {
            int dx = ox + x * 2;
            if (dx < 0 || dx + 1 >= GSG_SCREEN_W) continue;
            uint16_t c = src[x];
            d0[dx] = d0[dx + 1] = d1[dx] = d1[dx + 1] = c;
        }
    }
    uint16_t edge = gsgfx_scale(rgb565(APO_BIOMES[s->biome].accent), 70);
    gsgfx g = gsgfx_from_host(host);
    gsgfx_frame(&g, APO_OX - 3, APO_OY - 3, APO_W * 2 + 6, APO_H * 2 + 6, edge);
}

static void lights(apo_state *s, const gsg_host *host)
{
    apo_player *p = &s->p;
    int play = s->mode == MODE_PLAY;
    int pulse = 128 + (int)(127 * sinf(s->elapsed * 4.f));
    /* Hit flash: a wave enters the device on the side the hit came from and
     * sweeps across it in 15 ticks (0.25 s). Each light stays dark until the
     * wave reaches it, then blinks slowly, lit first: on and off 10 to 12
     * ticks each (2.5 to 3 Hz), with period and arrival jittered per light
     * from a per-hit hash (sim RNG untouched). Whole effect is LED_FLASH_S
     * (1 s): the last light, reached by tick 17, still blinks almost twice. A hit with
     * no side (source on the ship) bursts from the centre outward. The
     * trackball ring is included: gsgrun dims it to 1 rather than 0, which
     * keeps the built-in trackball powered. Settings can turn this off. */
    if (play && !s->attract && s->cfg.hit_flash && p->led_flash > 0) {
        /* Light positions on AGSGE's 1640 x 820 device skin; shoulders and
         * Start/Select span two places, and the wave lights them at the
         * nearer one. */
        static const float pos[GSG_LED_COUNT][2][2] = {
            [GSG_LED_DPAD]         = {{154, 430}, {154, 430}},
            [GSG_LED_ABXY]         = {{1486, 215}, {1486, 215}},
            [GSG_LED_SHOULDERS]    = {{205, 34}, {1435, 34}},
            [GSG_LED_KEYPAD]       = {{1480, 520}, {1480, 520}},
            [GSG_LED_TRACKBALL]    = {{154, 662}, {154, 662}},
            [GSG_LED_PADDLE]       = {{154, 200}, {154, 200}},
            [GSG_LED_START_SELECT] = {{565, 755}, {735, 755}},
            [GSG_LED_COIN]         = {{1075, 755}, {1075, 755}},
        };
        int side = p->led_dx != 0.f || p->led_dy != 0.f;
        float key[GSG_LED_COUNT], lo = 1e9f, hi = -1e9f;
        for (int i = 0; i < GSG_LED_COUNT; i++) {
            key[i] = 1e9f;
            for (int e = 0; e < 2; e++) {
                float x = pos[i][e][0] - 820.f, y = pos[i][e][1] - 410.f;
                /* Lights nearest the hit side come first: lowest key. */
                float k = side ? -(x * p->led_dx + y * p->led_dy) : sqrtf(x * x + y * y);
                key[i] = fminf(key[i], k);
            }
            lo = fminf(lo, key[i]); hi = fmaxf(hi, key[i]);
        }
        int t = (int)((LED_FLASH_S - p->led_flash) * 60.f + 0.5f);
        for (int i = 0; i < GSG_LED_COUNT; i++) {
            uint32_t h = hash32(p->led_seed + (uint32_t)i * 0x9E3779B9u);
            int half = 10 + (int)(h % 3);
            int arrive = (int)(15.f * (key[i] - lo) / fmaxf(hi - lo, 1.f) + 0.5f) + (int)((h >> 8) % 3);
            int u = t - arrive;
            host->led_set(i, u >= 0 && (u / half) % 2 == 0 ? 255 : 0);
        }
        return;
    }
    int hit = (int)(p->hit_flash * 600);
    int climb = (int)(s->flash * 255);
    int lo = p->alive && p->hull < p->hull_max * 0.3f;
    #define CL(v) ((uint8_t)((v) < 0 ? 0 : (v) > 255 ? 255 : (v)))
    host->led_set(GSG_LED_DPAD, CL(play ? 180 + climb : 40));
    host->led_set(GSG_LED_ABXY, CL(play ? (lo ? pulse : 180) + hit + climb : 60));
    host->led_set(GSG_LED_SHOULDERS, CL(play ? 140 + climb : 0));
    /* Keypad always fires slots in play, and pulses while reprogramming. */
    host->led_set(GSG_LED_KEYPAD, CL(play ? (p->kp_mode ? pulse : 90) + climb : (s->mode == MODE_TITLE ? 70 : 0)));
    host->led_set(GSG_LED_TRACKBALL, CL(play && s->cfg.trackball && s->cfg.strafe ? 70 + climb : 0));
    host->led_set(GSG_LED_PADDLE, CL(play && s->cfg.paddle_aim ? 70 + climb : 0));
    int specials = 0;
    for (int k = 0; k < SP_COUNT; k++) specials += p->sp[k];
    host->led_set(GSG_LED_START_SELECT, CL(play ? (specials ? 150 + climb : 30) : pulse));
    host->led_set(GSG_LED_COIN, CL(play ? 30 : s->mode == MODE_PAUSE || s->mode == MODE_CREDITS ? pulse : 0));
    #undef CL
}

static void frame(const gsg_host *host, void *mem, const gsg_input *in)
{
    apo_state *s = (apo_state *)mem;
    /* Trackball OFF: drop its motion and its buttons before anything reads
     * them. Hosts also report the ball's left click as A (GSG_AUX_BALL_LEFT
     * marks it), so A is masked only while that click is down. */
    gsg_input masked;
    if (!s->cfg.trackball) {
        masked = *in;
        masked.trackball_dx = masked.trackball_dy = 0;
        if (masked.aux_held & GSG_AUX_BALL_LEFT) masked.held &= ~(uint32_t)GSG_BTN_A;
        if (masked.aux_pressed & GSG_AUX_BALL_LEFT) masked.pressed &= ~(uint32_t)GSG_BTN_A;
        if (masked.aux_released & GSG_AUX_BALL_LEFT) masked.released &= ~(uint32_t)GSG_BTN_A;
        uint16_t ball = GSG_AUX_BALL_LEFT | GSG_AUX_BALL_RIGHT | GSG_AUX_BALL_MIDDLE;
        masked.aux_held &= (uint16_t)~ball; masked.aux_pressed &= (uint16_t)~ball; masked.aux_released &= (uint16_t)~ball;
        in = &masked;
    }
    s->mode_t++;
    uint32_t pr = in->pressed;
    /* Home opens Settings from title, play or pause; play stays paused while
     * it is open. Settings handles Home itself to close. */
    if ((pr & GSG_BTN_HOME) && (s->mode == MODE_TITLE || s->mode == MODE_PLAY || s->mode == MODE_PAUSE)) {
        open_settings(s);
        pr = 0;
    }
    switch (s->mode) {
    case MODE_CREDITS:
        /* A soft chime once the text has decoded. */
        if (s->mode_t == CREDITS_SETTLED_TICKS) sfx(s, SFX_SP_SELECT, 1.5f);
        /* Start, Select, Home or Coin goes on to the title; the press is spent
         * here, so the title does not act on it too. */
        if (pr & (GSG_BTN_START | GSG_BTN_SELECT | GSG_BTN_HOME | GSG_BTN_COIN)) {
            s->mode = MODE_TITLE;
            s->mode_t = 0;
            sfx(s, SFX_MENU, 1.f);
        }
        break;
    case MODE_SETTINGS:
        if (pr) settings_input(s, host, in);
        break;
    case MODE_TITLE:
        sim_step(s, in, host);
        if (!s->p.alive || s->p.echelon > ATTRACT_ECHELON + 3) start_attract(s), s->biome = s->title_biome;
        for (int k = 0; k <= 9; k++)
            if (in->keys_pressed & GSG_KEY(k)) {
                if (s->practice_digits >= 2) s->practice_echelon = 0, s->practice_digits = 0;
                s->practice_echelon = s->practice_echelon * 10 + k;
                if (s->practice_echelon > MAX_ECHELON) s->practice_echelon = MAX_ECHELON;
                s->practice_digits++;
                sfx(s, SFX_MENU, 1.f + k * 0.05f);
            }
        if (in->keys_pressed & (GSG_KEY_STAR | GSG_KEY_POUND)) s->practice_echelon = 0, s->practice_digits = 0;
        if (pr & GSG_BTN_SELECT) { s->mode = MODE_BOARD; s->board_new_rank = -1; s->mode_t = 0; sfx(s, SFX_MENU, 1.f); }
        if (pr & (GSG_BTN_START | GSG_BTN_COIN)) {
            s->attract = 0;
            s->rng ^= (uint32_t)in->frame * 2654435761u;
            sim_reset(s, s->practice_echelon);
            s->mode = MODE_PLAY;
            s->mode_t = 0;
            sfx(s, SFX_ECHELON, 1.f);
        }
        break;
    case MODE_PLAY:
        /* Coin pauses; Start and Select belong to the specials in play. */
        if (pr & GSG_BTN_COIN) { s->mode = MODE_PAUSE; s->mode_t = 0; sfx(s, SFX_MENU, 0.8f); break; }
        sim_step(s, in, host);
        if (!s->p.alive) { s->mode = MODE_DEAD; s->dead_t = 0; s->mode_t = 0; }
        break;
    case MODE_PAUSE:
        if (pr & (GSG_BTN_START | GSG_BTN_COIN)) { s->mode = MODE_PLAY; sfx(s, SFX_MENU, 1.f); }
        if (pr & GSG_BTN_SELECT) { s->p.alive = 0; s->mode = MODE_DEAD; s->dead_t = 150; s->mode_t = 0; }
        break;
    case MODE_DEAD:
        s->dead_t++;
        sim_step(s, in, host);
        if (s->dead_t > 170 && (pr & (GSG_BTN_Y | GSG_BTN_X | GSG_BTN_A | GSG_BTN_B | GSG_BTN_START))) {
            int rank = s->p.practice ? -1 : board_rank(s, s->p.score);
            s->board_new_rank = rank;
            s->mode_t = 0;
            if (rank >= 0) {
                s->mode = MODE_INITIALS;
                memcpy(s->initials, "AAA", 4);
                s->initials_pos = 0;
            } else s->mode = MODE_BOARD;
            sfx(s, SFX_MENU, 1.f);
        }
        break;
    case MODE_INITIALS: {
        char *c = &s->initials[s->initials_pos];
        int step = 0;
        if (pr & GSG_BTN_UP) step = 1;
        if (pr & GSG_BTN_DOWN) step = -1;
        if (in->paddle_delta > 1500 || in->trackball_dy < -4) step = 1;
        if (in->paddle_delta < -1500 || in->trackball_dy > 4) step = -1;
        if (step) {
            int v = (*c - 'A' + step + 26) % 26;
            *c = (char)('A' + v);
            sfx(s, SFX_MENU, 1.2f);
        }
        if ((pr & GSG_BTN_LEFT) && s->initials_pos > 0) s->initials_pos--;
        if (pr & (GSG_BTN_RIGHT | GSG_BTN_Y | GSG_BTN_X | GSG_BTN_A | GSG_BTN_B | GSG_BTN_START)) {
            if (s->initials_pos < 2) s->initials_pos++, sfx(s, SFX_MENU, 1.f);
            else {
                int r = s->board_new_rank;
                memmove(&s->board[r + 1], &s->board[r], sizeof(apo_entry) * (BOARD_SIZE - 1 - r));
                memcpy(s->board[r].init, s->initials, 4);
                s->board[r].score = s->p.score;
                s->board[r].kills = s->p.kills;
                s->board[r].echelon = s->p.echelon;
                board_save(s, host);
                s->mode = MODE_BOARD;
                s->mode_t = 0;
                sfx(s, SFX_COIN, 1.f);
            }
        }
        break;
    }
    case MODE_BOARD:
        if (s->mode_t > 20 && (pr & (GSG_BTN_START | GSG_BTN_Y | GSG_BTN_X | GSG_BTN_A | GSG_BTN_B | GSG_BTN_SELECT))) { enter_title(s); sfx(s, SFX_MENU, 0.9f); }
        break;
    }

    gsgfx g = {s->screen, APO_W, APO_H, APO_W};
    float camx = s->p.x - APO_W / 2, camy = s->p.y - APO_H / 2;
    if (s->mode == MODE_CREDITS) draw_credits(&g, s->mode_t);
    else {
        draw_backdrop(s, &g, s->biome, camx, camy);
        draw_world(s, &g);
    }
    switch (s->mode) {
    case MODE_TITLE: draw_title(s, &g); break;
    case MODE_PLAY: draw_hud(s, &g); break;
    case MODE_PAUSE:
        draw_hud(s, &g);
        gsgfx_rect(&g, 0, 0, APO_W, APO_H, gsg_rgb(0, 0, 0), 190);
        text_center(&g, 92, 2, gsg_rgb(255, 255, 255), "PAUSED");
        text_center(&g, 122, 1, gsg_rgb(230, 240, 255), "START OR COIN RESUME   SELECT END RUN");
        text_center(&g, 136, 1, gsg_rgb(255, 220, 140), "HOME: SETTINGS AND CONTROLS GUIDE");
        text_center(&g, 160, 1, gsg_rgb(150, 170, 200), "KEYPAD 0-9 FIRES A SLOT   * KEY LOADS A RANDOM GUN");
        text_center(&g, 171, 1, gsg_rgb(150, 170, 200), "# KEY 01-45 LOADS A GUN BY CODE");
        text_center(&g, 182, 1, gsg_rgb(150, 170, 200), "** OR ## ABORTS   * AND # TOGETHER RESTORE BEST 10");
        text_center(&g, 198, 1, gsg_rgb(150, 170, 200), "IN PLAY: SELECT PICKS A SPECIAL   START FIRES IT");
        break;
    case MODE_SETTINGS:
        if (s->settings_from != MODE_TITLE && s->settings_page == 0) draw_hud(s, &g);
        draw_settings(s, &g);
        break;
    case MODE_DEAD: draw_hud(s, &g); draw_results(s, &g); break;
    case MODE_INITIALS: draw_initials(s, &g); break;
    case MODE_BOARD: draw_board(s, &g); break;
    }
#ifdef APO_TRACE
    /* Test builds only: one line per frame of what scripted-input checks need. */
    {
        apo_player *p = &s->p;
        char sl[64];
        int n = 0;
        for (int k = 0; k < KSLOTS; k++) n += snprintf(sl + n, sizeof sl - n, "%02d%s", p->kslot[k] + 1, (p->kslot_custom >> k) & 1 ? "*" : " ");
        int shots = 0;
        for (int i = 0; i < MAX_PBULLETS; i++) shots += s->pshots[i].alive != 0;
        /* Failed sound: its 330 Hz opening tone sounding, and its delayed
         * 220 / 110 Hz tones queued (negative age) or sounding. */
        int fail_hi = 0, fail_lo = 0;
        for (int i = 0; i < MAX_VOICES; i++) {
            apo_voice *vc = &s->voices[i];
            if (vc->age >= vc->len) continue;
            if (vc->freq == 330.f && vc->len == 150 * (GSG_AUDIO_RATE / 1000)) fail_hi++;
            if (vc->len == 200 * (GSG_AUDIO_RATE / 1000) && vc->freq <= 220.f && vc->freq > 100.f) fail_lo++;
        }
        int rails = 0, storms = 0, links = 0;
        for (int i = 0; i < MAX_BOLTS; i++) {
            apo_bolt *b = &s->bolts[i];
            if (!b->alive) continue;
            if (b->rail) rails++; else storms++;
            if (b->struck && b->t < BOLT_TELEGRAPH + APO_DT * 1.5f) links = imax(links, b->nlinks);
        }
        int na = 0, nm = 0, nc = 0, ne = 0, nn = 0, nfz = 0;
        for (int i = 0; i < MAX_ASTEROIDS; i++) na += s->asteroids[i].alive != 0;
        for (int i = 0; i < MAX_METEORS; i++) nm += s->meteors[i].alive != 0;
        for (int i = 0; i < MAX_COMETS; i++) nc += s->comets[i].alive != 0;
        for (int i = 0; i < MAX_EGGS; i++) ne += s->eggs[i].alive != 0;
        for (int i = 0; i < MAX_NIBBLERS; i++) nn += s->nibblers[i].alive != 0;
        for (int i = 0; i < MAX_ENEMIES; i++) nfz += s->enemies[i].alive && s->enemies[i].frozen > 0;
        host->log("M f=%d st=%d x=%.0f sel=%d n=%d t=%.2f hold=%.2f coins=%d ram=%d drill=%d os=%.0f fat=%d w0=%d w1=%d bought=%llx pend=%d drilling=%d ech=%d vis=%d vhp=%.0f/%.0f/%.0f vshots=%d wait=%d",
                  (int)in->frame, s->m_state, s->m_x, s->m_sel, s->m_n, s->m_time, s->m_hold, p->coins, p->ram, p->drill, p->overshield,
                  p->sp[SP_FATMAN], p->weapon[0] + 1, p->weapon[1] + 1, (unsigned long long)p->bought, s->m_pending, p->drilling, p->echelon, visitor_count(s),
                  s->visitors[0].alive ? s->visitors[0].hp : 0.f, s->visitors[1].alive ? s->visitors[1].hp : 0.f, s->visitors[2].alive ? s->visitors[2].hp : 0.f,
                  s->visitors[0].shots + s->visitors[1].shots + s->visitors[2].shots, s->visitor_wait);
        host->log("bolts rail=%d storm=%d newlinks=%d kills=%d hz=%d biome=%d ast=%d met=%d com=%d egg=%d nib=%d frozen=%d hull=%.1f",
                  rails, storms, links, p->kills, hazard_kind(s), s->biome, na, nm, nc, ne, nn, nfz, p->hull);
        host->log("f=%d mode=%d x=%.1f y=%.1f ang=%.1f w0=%d w1=%d cd0=%.2f cd1=%.2f shield=%d shots=%d cone=%.0f nrg=%.1f kp=%d note=%d failsfx=%d/%d lvl=%d guns=%d hulls=%d hull=%.1f os=%.1f slots=%s",
                  (int)in->frame, s->mode, p->x, p->y, p->angle * 57.29578f, p->weapon[0] + 1, p->weapon[1] + 1, p->cd[0], p->cd[1],
                  p->shield_active, shots, p->cone_len, p->energy, p->kp_mode, p->kp_note_t > 0 ? p->kp_note : 0, fail_hi, fail_lo, p->ship_level, player_guns(p), p->shells_lost, p->hull, p->overshield, sl);
    }
#endif
    present(s, host);
    lights(s, host);
    audio_tick(s, host);
}

static const gsg_cart CART = {
    GSG_API_VERSION, "Apolune 1K GSG", "AGSGE", sizeof(apo_state), init, reload, frame, NULL,
};

GSG_EXPORT const gsg_cart *gsg_cart_entry(void) { return &CART; }
