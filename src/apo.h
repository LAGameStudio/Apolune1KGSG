/*
 * apo.h - shared declarations for Apolune 1K GSG.
 *
 * Apolune 1K GSG is a single-player GameStation Go cart adapted from Apolune 1K,
 * a procedural evolutionary shoot-em-up. The playfield keeps the original's
 * 480x270 design resolution; main.c scales it 2x onto the 1024x600 screen.
 *
 * Every mutable byte lives in `apo_state`, which the host owns, so gsgsim can
 * rewind, replay and hot-reload a run. No globals, no pointers in state.
 */
#ifndef APOLUNE_GSG_H
#define APOLUNE_GSG_H

#include <gsg/gfx.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define APO_W 480
#define LED_FLASH_S 1.0f   /* hit light wave: 0.25 s sweep, then slow blinks */
#define APO_H 270
#define APO_SCALE 2
#define APO_OX ((GSG_SCREEN_W - APO_W * APO_SCALE) / 2)
#define APO_OY ((GSG_SCREEN_H - APO_H * APO_SCALE) / 2)
#define APO_DT (1.0f / 60.0f)
#define PI_F 3.14159265f
#define TAU_F 6.28318531f

#define MAX_ENEMIES 46
#define MAX_PBULLETS 512
#define MAX_EBULLETS 220
#define MAX_EBEAMS 12
#define MAX_PICKUPS 24
#define MAX_PARTS 420
#define MAX_BLASTS 16
#define MAX_VOICES 10
#define BOARD_SIZE 10
#define KSLOTS 10

#define MAX_ECHELON 100
#define PEAK 20
#define EB_TELEGRAPH_F 0.55f

/* ---- static data -------------------------------------------------------- */
typedef struct { uint8_t r, g, b; } rgb8;

enum { L_DOT, L_ROCK, L_SHARD, L_DUST, L_BAND, L_RIDGE, L_RING, L_PLANET, L_GLOW, L_BUBBLE, L_STREAK };
typedef struct { int kind, count; float depth, size; rgb8 color; int alpha; } apo_layer;
typedef struct {
    const char *name;
    rgb8 top, bottom, star, cloud, accent;
    int nlayers;
    apo_layer layers[5];
} apo_biome;

enum {
    WK_BOLT, WK_LASER, WK_MISSILE, WK_FLAK, WK_RAIL, WK_ORB, WK_SAW, WK_CONE, WK_BOMB, WK_ION, WK_WAVE,
    WK_CRYO, WK_GRAPPLE, WK_FLECHETTE, WK_PUSH, WK_ACID, WK_STICKY, WK_SHARD, WK_FLAME, WK_SMART, WK_GLOB,
    WK_TORPEDO, WK_NAPALM, WK_GRENADE, WK_BARREL, WK_PD, WK_BEAM, WK_SQUID
};
typedef struct {
    const char *name;
    int kind;
    rgb8 color;
    int req;
    float cost, cd, speed, dmg;
    int count;
    float spread;
    int pierce;
    float homing, life, radius;
    int semi;
    float offset;
    int swarm, charge;
    float fuse, blast, blast_dmg, stun, cone, arm, grow, push, yank;
    float beam_dps, beam_cost, beam_range, beam_width;
    float cone_half, cone_growth, cone_dps, cone_cost;
    float dot_dps, dot_time, chain, heat, freeze, slow;
    int bounce, through;
    float zap;
} apo_weapon;

enum {
    EK_DRIFTER, EK_SHOOTER, EK_CHASER, EK_WEAVER, EK_SPLITTER, EK_TANK, EK_ORBITER, EK_LANCER, EK_BROOD,
    EK_LINKER, EK_MINER, EK_DRONE, EK_SCOUT, EK_CORSAIR, EK_MANTA, EK_PRONG, EK_SKIFF, EK_FRIGATE,
    EK_RAMMER, EK_DISC, EK_COUNT
};
enum {
    EW_BOLT, EW_TWIN, EW_FAN3, EW_FAN5, EW_SPIRAL, EW_HOMING, EW_STORM, EW_RING5, EW_RING8, EW_LANCE,
    EW_ORB3, EW_ORB5, EW_SEEK, EW_BEAM
};
enum { PK_ENERGY, PK_NANITE, PK_SHIELD, PK_SUPER, PK_WARD, PK_GOLD, PK_LIGHTNING, PK_HOMER, PK_FATMAN, PK_SPIKE, PK_COUNT };

/* Specials (World.gd _use_special): carried charges, chosen with Select and
 * fired with Start. Order and caps follow the original's magazine. */
enum { SP_LIGHTNING, SP_SPIKE, SP_HOMER, SP_FATMAN, SP_COUNT };
enum { MODE_TITLE, MODE_PLAY, MODE_PAUSE, MODE_DEAD, MODE_INITIALS, MODE_BOARD, MODE_SETTINGS, MODE_CREDITS };

/* ---- live entities ------------------------------------------------------ */
typedef struct {
    float x, y, vx, vy;
    float hp, max_hp, radius, speed;
    float fire_cd, fire_rate, bullet_speed, bullet_dmg, cadence;
    float flash, age, phase, rot, spin, facing, orbit_dir, wobble;
    float hue, sat, bri, accent_hue, hull_len, hull_wid, wing_span;
    float frozen, slow_t, stun, push_t, dot_dps, dot_t, heat;
    float brood_cd, brood_every, mine_cd, mine_every;
    int16_t kind, weapon, sides, hull_tier, wing_style, paint_style, engine_style;
    int16_t split_into, brood_count, big, score, hits_on_player, alive;
} apo_enemy;

typedef struct {
    float x, y, vx, vy, dmg, life, max_life, radius, homing;
    float fuse, blast, blast_dmg, grow, push, yank, freeze, slow, dot_dps, dot_time, stun;
    float zap;               /* railgun: discharge chance per hull crossed */
    int16_t kind, pierce, bounce, through, alive, last_hit, struck, last_hz;
    int16_t src;             /* alien shot: firing hull + 1 */
    int16_t returning;       /* alien shot turned home by the Giant Homer */
    int16_t mark;            /* player missile: assigned hull + 1 */
    int16_t board;           /* boarding spike: takes the hull it reaches */
    uint16_t color;
} apo_shot;

/* A lightning strike: a storm bolt telegraphs, then lands; a railgun discharge
 * starts at the hull it crossed and lands at once. Either one chains from the
 * first alien to its nearest untouched neighbour. The jagged paths are rebuilt
 * from `seed` when drawn, so only the links the arc ran through are stored. */
#define MAX_BOLTS 8
#define BOLT_LINKS 6
#define BOLT_TELEGRAPH 0.55f
#define BOLT_STRIKE 0.26f
#define BOLT_SPLASH 15.f
#define BOLT_CHAIN_MAX 4
#define BOLT_CHAIN_RANGE 82.f
#define BOLT_CHAIN_FALLOFF 0.72f
typedef struct {
    float x, y, dmg, t, phase;
    uint32_t seed;
    int16_t alive, struck, rail, nlinks;
    float lx[BOLT_LINKS], ly[BOLT_LINKS];
} apo_bolt;

/* Locale hazards (World.gd, Asteroid.gd, Meteor.gd, Comet.gd, Egg.gd,
 * Nibbler.gd). Each locale carries at most one kind; a jump clears them. */
enum { HZ_NONE, HZ_ASTEROIDS, HZ_METEORS, HZ_COMETS, HZ_EGGS, HZ_LIGHTNING };
#define MAX_ASTEROIDS 12
#define MAX_METEORS 3
#define MAX_COMETS 2
#define MAX_EGGS 1
#define MAX_NIBBLERS 18
#define MAX_STORM_BOLTS 3
#define METEOR_TAIL 18
#define COMET_FLAKES 30
typedef struct {
    float x, y, vx, vy, radius, hp, max_hp, rot, spin, flash, age, phase;
    float shape[9];
    int16_t tier, junk, alive;
} apo_asteroid;
typedef struct {
    float x, y, vx, vy, radius, dmg, life, age, rot, spin, phase, trail_cd, player_cd;
    float trail[METEOR_TAIL][2];
    float hit_cd[MAX_ENEMIES];
    int16_t alive;
} apo_meteor;
typedef struct { float x, y, vx, vy, t, life, spin, arm; } apo_flake;
typedef struct {
    float x, y, vx, vy, radius, spin, rot, age, life, phase, flake_cd;
    apo_flake flakes[COMET_FLAKES];
    int16_t nflakes, alive;
} apo_comet;
typedef struct {
    float x, y, vx, vy, radius, hp, max_hp, age, flash, rot, wobble, phase;
    int16_t brood, ripe, alive;
} apo_egg;
/* Cargo crates (Crate.gd): only a player's shot opens one, and it spills its
 * load toward the ship one drop at a time. */
#define MAX_CRATES 10      /* five regular, more at a rung's midpoint */
#define MAX_CRATE_BURSTS 4
#define CRATE_LOAD_MAX 18
#define PLZ_MAX 66
typedef struct { float x, y, vx, vy, flash, age, phase; int16_t flavour, alive; } apo_crate;
typedef struct {
    float x, y, base, t, life;
    int16_t kinds[CRATE_LOAD_MAX], n, shown, alive;
    uint16_t paint;
} apo_crate_burst;
typedef struct {
    float x, y, vx, vy, radius, hp, max_hp, grow, grow_scale, age, flash, blood;
    float drip_cd, bite_cd, bite_cd_max, mouth, facing, phase, wobble;
    int16_t wounded, alive;
} apo_nibbler;

/* Mines (Mine.gd), laid by miner aliens, and pirates (Pirate.gd), raiders
 * that cross the field three times stealing drops. */
#define MAX_MINES 20
#define MAX_MBLASTS 8
#define MAX_PIRATES 2
#define MAX_RSHOTS 24
#define PIRATE_LOOT 8
#define PIRATE_RADIUS 8.5f
typedef struct {
    float x, y, vx, vy, dmg, hp, max_hp, radius, seek_speed, accel, seek_radius;
    float life, age, phase, rot, spin, flash;
    int16_t seeking, alive;
} apo_mine;
typedef struct { float x, y, r, t, life; uint16_t color; int16_t alive; } apo_mblast;
typedef struct {
    float x, y, vx, vy, lane, hp, max_hp, flash, age, fire_cd, ram_cd, facing, aim_x, aim_y, bullet_dmg;
    int16_t dir, passing, stolen, nloot, alive;
    int8_t loot[PIRATE_LOOT];
} apo_pirate;

/* A hull taken by a boarding spike: off the swarm's roll, flying for the
 * ship until its clock runs out or alien fire brings it down. */
#define MAX_HIJACKS 4
typedef struct { apo_enemy e; float t; } apo_hijack;

typedef struct { float x, y, dx, dy, t, dmg, len; int16_t alive, fired; } apo_ebeam;
typedef struct { float x, y, vx, vy, age, spin, scatter; int16_t kind, alive, vacuum; } apo_pickup;
typedef struct { float x, y, vx, vy, life, max; uint16_t color; uint8_t size, add; } apo_part;
typedef struct { float x, y, r, t, max; uint16_t color; int16_t alive; } apo_blast;
typedef struct { float freq, slide, vol; int32_t len, age, wave; uint32_t phase; } apo_voice;
typedef struct { char init[4]; int32_t score, kills, echelon; } apo_entry;

typedef struct {
    float x, y, vx, vy, angle;
    float hull, hull_max, energy, energy_max, overshield, shield_broken;
    float cd[2], charge, hit_flash, invuln, time_alive, paddle_debt;
    float led_flash;         /* seconds left of the hit light flash */
    uint32_t led_seed;       /* per-hit seed for staggered light blinking */
    float led_dx, led_dy;    /* screen direction the hit came from; 0,0: no side */
    float tap_t[4];
    float beam_x0, beam_y0, beam_x1, beam_y1, beam_w;
    float cone_len, cone_half;
    float shield_marks[4][2];
    int32_t echelon, ship_level, rebirth_debt, shells_lost, lost_hull_this_echelon;
    int32_t kills, score, coins, weapon[2], charge_slot, alive, shield_active, thrusting;
    int32_t beaming, beam_color, coning, practice;
    /* Keypad slots: kslot[k] is the gun on key k+1 (slot 9 is key 0). Slots
     * hold the ten best unlocked guns unless kslot_custom marks them as
     * reprogrammed. kp_* is the * / # reprogramming sequence in progress. */
    int32_t kslot[KSLOTS], kslot_custom;
    int32_t kp_mode, kp_slot, kp_code, kp_digits, kp_tick, kp_star_t, kp_pound_t, kp_fire_key;
    int32_t kp_note, kp_note_t, kp_note_w, kp_note_slot, kp_note_code;
    int32_t paddle_last;     /* paddle reading behind the last aim */
    int32_t spin_acc;        /* spinner travel, 0..SPIN_LAP-1: one lap is one knob turn */
    int32_t sp[SP_COUNT], sp_sel;   /* special charges, and the one Start fires */
    float sp_note_t;         /* seconds left on the special's name flash */
    float nuke_guard;        /* ship untouchable while its own fatman expands */
    int32_t guns_unlocked;   /* most guns this run has unlocked; hull loss never lowers it */
    uint64_t bought;         /* guns bought from the star merchant ahead of their echelon */
    int32_t ram, drill;      /* battering ram charges, hull drill bites left */
    float ram_flash, drill_flash, drill_spin;
    int32_t drilling;        /* a hull is on the bit */
} apo_player;

/* Star merchant (World.gd merchant_*): visits after rungs 5, 10, 15, 20, 30,
 * ..., 90 once the jump ends. Stock is rebuilt after each purchase. */
enum { MI_RAM, MI_DRILL, MI_SHIELD, MI_BOMB, MI_VISITOR, MI_WEAPON };
#define MERCHANT_MAX_ITEMS 64
#define MERCHANT_TIME 30.f
#define MERCHANT_HOLD 3.f
#define MERCHANT_COLUMNS 6
#define MERCHANT_PAGE 18
#define RAM_MAX 30
#define DRILL_MAX 40
#define DRILL_FROM_ECHELON 14
typedef struct { int16_t id, arg, price; } apo_ware;

/* Friendly saucer (Visitor.gd): one to three hold stations off the ship. */
#define MAX_VISITORS 3
typedef struct {
    float x, y, vx, vy, hp, station, age, flash, fire_cd, aim_x, aim_y;
    int32_t alive, slot, shots;
} apo_visitor;

/* Reprogramming sequence (kp_mode) and its outcome banner (kp_note). */
enum { KP_IDLE, KP_RANDOM_SLOT, KP_CODE_SLOT, KP_CODE_DIGITS };
enum { KN_NONE, KN_SET_RANDOM, KN_SET_CODE, KN_NO_SUCH, KN_LOCKED, KN_ABORT, KN_RESET };

/* Player settings, saved to the cart's data folder. */
typedef struct {
    int32_t music, effects;   /* 0..10 */
    int32_t paddle_aim;       /* 1: paddle sets heading outright */
    int32_t strafe;           /* trackball strafe speed 0..5, 0 = off */
    int32_t shake;            /* screen shake on/off */
    int32_t trackball;        /* 0: trackball motion and its click are ignored */
    int32_t hit_flash;        /* 1: every light blinks for 1 s when you are hit */
} apo_settings;

typedef struct apo_state {
    uint32_t magic;
    uint32_t rng;
    int32_t mode, mode_t, title_biome, attract;
    int32_t biome, warp_t, flash_t, shake_t, banner_t, dead_t, menu_sel;
    int32_t practice_echelon, practice_digits, board_new_rank;
    int32_t initials_pos;
    char initials[4];
    float elapsed, aggression, spawn_timer, shake, flash;
    float kill_times[16];
    int32_t kill_head;
    int32_t kills_popped;
    int32_t score_popped, score_seen, kills_seen;
    float autopilot_turn;
    apo_player p;
    apo_enemy enemies[MAX_ENEMIES];
    apo_shot pshots[MAX_PBULLETS];
    apo_shot eshots[MAX_EBULLETS];
    apo_ebeam ebeams[MAX_EBEAMS];
    apo_pickup pickups[MAX_PICKUPS];
    apo_part parts[MAX_PARTS];
    apo_blast blasts[MAX_BLASTS];
    apo_bolt bolts[MAX_BOLTS];
    apo_asteroid asteroids[MAX_ASTEROIDS];
    apo_meteor meteors[MAX_METEORS];
    apo_comet comets[MAX_COMETS];
    apo_egg eggs[MAX_EGGS];
    apo_nibbler nibblers[MAX_NIBBLERS];
    float hazard_timer, freeze_sfx_t;
    /* Fatman front, player chain lightning arcs, cargo crates. */
    float nuke_t, nuke_x, nuke_y;
    int32_t nuke_kills;
    float plz_t;
    int32_t plz_n;
    uint32_t plz_seed;
    float plz[PLZ_MAX][2];
    apo_mine mines[MAX_MINES];
    apo_mblast mblasts[MAX_MBLASTS];
    apo_pirate pirates[MAX_PIRATES];
    apo_shot rshots[MAX_RSHOTS];
    float rung_time, pirate_timer;
    apo_hijack hijacks[MAX_HIJACKS];
    int32_t mid_crate_rung;  /* rung whose midpoint crates have come */
    apo_crate crates[MAX_CRATES];
    apo_crate_burst crate_bursts[MAX_CRATE_BURSTS];
    float crate_timer;
    /* Star merchant visit: state 0 none, 1 arriving, 2 trading, 3 leaving. */
    int32_t m_state, m_pending, m_rung, m_release, m_special_bought, m_sel, m_n, m_paddle;
    float m_x, m_time, m_hold;
    apo_ware m_items[MERCHANT_MAX_ITEMS];
    apo_visitor visitors[MAX_VISITORS];
    int32_t visitor_wait;    /* rungs the escort sits out after a loss */
    /* Hull drill: the alien on the bit and its timers. */
    int32_t drill_target;
    float drill_t, drill_spark_t, drill_sound_t;
    int32_t part_head;
    apo_voice voices[MAX_VOICES];
    uint32_t music_pos;
    float music_level[9], music_target[9];
    uint32_t merch_pos;      /* merchant cue's own clock */
    float merch_level;
    int32_t board_loaded;
    apo_entry board[BOARD_SIZE];
    apo_settings cfg;
    int32_t settings_from, settings_sel, settings_page, settings_dirty;
    uint16_t screen[APO_W * APO_H];
} apo_state;

/* ---- small shared helpers ---------------------------------------------------- */
static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float lenf(float x, float y) { return sqrtf(x * x + y * y); }
static inline float wrapf(float a) { while (a > PI_F) a -= TAU_F; while (a < -PI_F) a += TAU_F; return a; }
static inline float lerp_angle(float a, float b, float t) { return a + wrapf(b - a) * t; }
static inline uint16_t c8(rgb8 c) { return gsg_rgb(c.r, c.g, c.b); }
static inline uint32_t hash32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
static inline float hashf(uint32_t x) { return (float)(hash32(x) & 0xFFFFFF) / 16777215.f; }

/* ---- data.c -------------------------------------------------------------- */
extern const apo_biome APO_BIOMES[];
extern const int APO_BIOME_COUNT;
extern const apo_weapon APO_WEAPONS[];
extern const int APO_WEAPON_COUNT;
extern const char *const APO_TITLES[];
extern const char *const APO_KIND_NAMES[];

int ech_threshold(int n);
int ech_for_kills(int kills);
float ech_progress(int kills);
int hijack_count(const apo_state *s);
int ech_late(int e);
float ech_turn_speed(int e);
float ech_accel(int e);
float ech_max_speed(int e);
float ech_hull_max(int e);
float ech_energy_max(int e);
float ech_energy_regen(int e);
float ech_armor(int e);
float ech_shield_soak(int e);
float ech_score_mult(int e);
int weapon_slots_for(int echelon);
int enemy_weapon_for(int e, int kind);
float enemy_cadence_for(int w);
int enemy_cap_at(int level);
int spawn_wave(int e);
int kind_pool(int e, int *out);

/* Shapes, in units of the hull radius (enemies) or pixels (player). */
int enemy_hull_shape(int kind, int sides, float phase, float *xy);
int enemy_panels(int kind, float *xy, int *counts);
int enemy_trim(int kind, float *lines);
int fitting_shape(int style, float *xy);
int player_hull_points(int tier, float *xy);
int player_panels(int tier, float *xy, int *counts);
int player_detail_lines(int tier, float *lines);
int player_engines(int tier, float *xy);
void player_canopy(int tier, float *a, float *b);

/* ---- sim.c --------------------------------------------------------------- */
uint32_t apo_rand(apo_state *s);
float apo_frand(apo_state *s, float lo, float hi);
void sim_reset(apo_state *s, int start_echelon);
void sim_step(apo_state *s, const gsg_input *in, const gsg_host *host);
void sim_burst(apo_state *s, float x, float y, uint16_t c, int n, float speed, float life, int size);
int player_tier(int level);
float player_scale(const apo_player *p);
void player_apply_echelon(apo_state *s, int e);
void spawn_storm_bolt(apo_state *s);
int bolt_count(const apo_state *s, int rail);
int hazard_kind(const apo_state *s);
extern const char *const SPECIAL_NAME[SP_COUNT];
float nuke_radius(const apo_state *s);
extern const int SPECIAL_MAX[SP_COUNT];
void draw_special_icon(gsgfx *g, int kind, int x, int y, float t, int a);
int hazard_junk(const apo_state *s);
void keyslots_refresh(apo_player *p);
int player_guns(const apo_player *p);
int has_gun(const apo_player *p, int i);
int owned_guns(const apo_player *p, int *out);
int merchant_price(int weapon);
int helper_cap(int echelon);
int visitor_count(const apo_state *s);
extern const uint16_t MERCHANT_SPRITE[];   /* 128x48, 0 = clear */
void draw_ware_icon(gsgfx *g, const apo_ware *it, int x, int y);

/* ---- draw.c -------------------------------------------------------------- */
uint16_t hsv565(float h, float s, float v);
uint16_t rgb565(rgb8 c);
uint16_t mix565(uint16_t a, uint16_t b, float t);
void draw_backdrop(apo_state *s, gsgfx *g, int biome, float cam_x, float cam_y);
void draw_world(apo_state *s, gsgfx *g);
void draw_credits(gsgfx *g, int ticks);
#define CREDITS_COIN_TICKS 300   /* INSERT COIN shows after 5 s */
#define CREDITS_SETTLED_TICKS 150 /* every credit letter has locked */
void draw_hud(apo_state *s, gsgfx *g);
/* Controller schematic: 410x205 at (ox, oy); hi is a mask of CT_ groups to
 * highlight; the drawn screen's rectangle comes back in screen_xywh. */
enum { CT_PADDLE = 1, CT_DPAD = 2, CT_BALL = 4, CT_FACE = 8, CT_SHOULDER = 16, CT_KEYPAD = 32,
       CT_SELECT = 64, CT_START = 128, CT_HOME = 256, CT_COIN = 512 };
void draw_controller(gsgfx *g, int ox, int oy, unsigned hi, float t, int *screen_xywh);
void draw_player_ship(gsgfx *g, float x, float y, float angle, int level, float scale, float flash, int thrust, float t);
void poly_fill(gsgfx *g, const float *xy, int n, uint16_t c, int a);
void line_a(gsgfx *g, float x0, float y0, float x1, float y1, uint16_t c, int a);
void text_center(gsgfx *g, int y, int scale, uint16_t c, const char *str);
int pf_width(const char *str, int scale);
void pf_text(gsgfx *g, int x, int y, int scale, uint16_t c, const char *str);
void text_shadow(gsgfx *g, int x, int y, int scale, uint16_t c, const char *str);

/* ---- audio.c ------------------------------------------------------------- */
enum { SFX_SHOT, SFX_SHOT_ALT, SFX_SHOT_HEAVY, SFX_HIT, SFX_EXPLODE, SFX_EXPLODE_BIG, SFX_PICKUP, SFX_COIN,
       SFX_SHIELD, SFX_ECHELON, SFX_HURT, SFX_SWITCH, SFX_CHARGE, SFX_BEAM, SFX_JUMP, SFX_REBIRTH, SFX_DIE,
       SFX_MENU, SFX_WAVE, SFX_KP_ENTER, SFX_KP_DIGIT, SFX_KP_SET, SFX_KP_ABORT, SFX_KP_FAILED, SFX_KP_RESET,
       SFX_THUNDER, SFX_THUNDER_SOFT, SFX_SHIELD_DUD,
       SFX_ROCK_CRACK, SFX_FREEZE, SFX_EGG_RIPE, SFX_EGG_HATCH,
       SFX_SP_SELECT, SFX_SP_EMPTY, SFX_NUKE, SFX_HOMER, SFX_CRATE_OPEN, SFX_SP_PICKUP,
       SFX_UI_MOVE, SFX_UI_BACK, SFX_BUY, SFX_DRILL, SFX_DRILL_BREAK, SFX_RAM, SFX_VISITOR,
       SFX_MINE_DROP, SFX_RAIDER, SFX_LINK_ON };
void sfx(apo_state *s, int id, float pitch);
void audio_tick(apo_state *s, const gsg_host *host);

#endif
