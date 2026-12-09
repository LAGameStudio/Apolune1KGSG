/*
 * sim.c - the playfield: ship, swarm, fire, drops and the echelon climb.
 *
 * Ported from Apolune 1K's World.gd, Player.gd, Enemy.gd and Pickup.gd at the
 * original 480x270 arena size. Everything steps at a fixed 1/60 s.
 */
#include "apo.h"

#define W ((float)APO_W)
#define H ((float)APO_H)
#define WRAP_MARGIN 10.f
#define OVERSHIELD_MAX 44.f
#define CHARGE_TIME 0.9f
#define CHARGE_MIN 0.15f
#define EB_TELEGRAPH 0.55f
#define EB_BURN 0.30f
#define DROP_CHANCE 0.28f
#define DROP_CHANCE_HURT 0.45f
#define NANITE_SHARE 0.28f
#define NANITE_SHARE_HURT 0.45f
#define NANITE_HIT_CHANCE 0.60f
#define SHIELD_SHARE 0.17f
#define GOLD_CHANCE 0.45f
#define GOLD_VALUE 100.f          /* Pickup.gd: a coin scores 100 x the echelon multiplier */
#define WARD_CHANCE 0.10f
#define PULL_RADIUS 56.f          /* Pickup.gd PULL_RADIUS: the ship's drop well */
#define REBIRTH_INVULN 2.f
#define REBIRTH_CLEAR 76.f
#define JUMP_MIN_ECHELON 10
#define JUMP_REVERSE_ECHELON 14
#define JUMP_STRAFE_ECHELON 20
#define JUMP_TAP_WINDOW 0.28f
#define WARP_FRAMES 90
#define STRAFE_MAX 1.5f       /* pixels per tick; positions are float, so slow rolls still creep */
#define PADDLE_DEADBAND 96    /* of 65536 */
/* One physical spinner turn is 81 steps in firmware key mode 12 (AGSGE
 * GSG_SPINNER_ABS_POSITIONS, measured on hardware); gsgrun reports each step
 * as GSG_SPINNER_DETENT. Aim turns once per knob turn. Mode 25's REL_X count
 * per turn is unmeasured, so it uses the same scale. */
#define SPIN_STEPS 81
#define SPIN_LAP (SPIN_STEPS * 512)

static void clear_hazards(apo_state *s, float next);
static void maybe_special_drops(apo_state *s, apo_enemy *e);
static void gain_special(apo_state *s, int sp);
static int special_kind_of(int pk);
static int merchant_rung(int rung);
static void begin_merchant(apo_state *s);
static void step_merchant(apo_state *s, const gsg_input *in);
static void visitor_rung(apo_state *s);
static void clear_hostiles(apo_state *s);
static int mine_blast(apo_state *s, float x, float y, float r, float dmg, uint16_t c, int exclude);
static void destroy_mine(apo_state *s, int i, int scored);
static void pirate_kill(apo_state *s, int i);
static int hit_mine(apo_state *s, apo_shot *b);
static int hit_pirate(apo_state *s, apo_shot *b);
static void split_children(apo_state *s, apo_enemy *e);
static void midpoint_crates(apo_state *s);
#define MINE_BLAST_SCALE 3.f


uint32_t apo_rand(apo_state *s)
{
    uint32_t x = s->rng ? s->rng : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    s->rng = x;
    return x;
}
float apo_frand(apo_state *s, float lo, float hi) { return lo + (hi - lo) * (float)(apo_rand(s) >> 8) / 16777215.f; }
static int irand(apo_state *s, int lo, int hi) { return lo + (int)(apo_rand(s) % (uint32_t)(hi - lo + 1)); }

int player_tier(int level) { return imin(imax(level / 3, 0), 6); }
float player_scale(const apo_player *p)
{
    float s = 1.f + fminf(0.9f, p->ship_level * 0.055f);
    return s * 0.8f;
}

/* ---- effects --------------------------------------------------------------- */
static void part(apo_state *s, float x, float y, float vx, float vy, float life, uint16_t c, int size, int add)
{
    apo_part *p = &s->parts[s->part_head];
    s->part_head = (s->part_head + 1) % MAX_PARTS;
    p->x = x; p->y = y; p->vx = vx; p->vy = vy; p->life = p->max = life; p->color = c;
    p->size = (uint8_t)size; p->add = (uint8_t)add;
}

void sim_burst(apo_state *s, float x, float y, uint16_t c, int n, float speed, float life, int size)
{
    for (int i = 0; i < n; i++) {
        float a = apo_frand(s, 0, TAU_F), v = apo_frand(s, 0.3f, 1.f) * speed;
        part(s, x, y, cosf(a) * v, sinf(a) * v, life * apo_frand(s, 0.6f, 1.f), c, size, 1);
    }
}

static void blast_ring(apo_state *s, float x, float y, float r, uint16_t c, float life)
{
    for (int i = 0; i < MAX_BLASTS; i++)
        if (!s->blasts[i].alive) {
            apo_blast *b = &s->blasts[i];
            b->x = x; b->y = y; b->r = r; b->t = 0; b->max = life; b->color = c; b->alive = 1;
            return;
        }
}

/* ---- player ---------------------------------------------------------------- */
/* Guns stay unlocked for the rest of a run: losing a hull shrinks the ship
 * but keeps every gun it has earned. */
int player_guns(const apo_player *p)
{
    return imax(p->guns_unlocked, weapon_slots_for(p->ship_level));
}

/* A gun is the player's when its echelon has unlocked it or the star
 * merchant sold it ahead of time (Player.gd has_weapon). */
int has_gun(const apo_player *p, int i)
{
    if (i < 0 || i >= APO_WEAPON_COUNT) return 0;
    return i < player_guns(p) || ((p->bought >> i) & 1);
}

/* Every gun the player has, in unlock order; returns how many. */
int owned_guns(const apo_player *p, int *out)
{
    int m = 0;
    for (int i = 0; i < APO_WEAPON_COUNT; i++)
        if (has_gun(p, i)) out[m++] = i;
    return m;
}

/* Keep both triggers on guns the player has, and never on the same one. */
static void clamp_weapons(apo_player *p)
{
    int list[64], m = owned_guns(p, list);
    for (int k = 0; k < 2; k++)
        if (!has_gun(p, p->weapon[k])) p->weapon[k] = list[m - 1];
    if (m > 1 && p->weapon[0] == p->weapon[1])
        for (int j = m - 1; j >= 0; j--)
            if (list[j] != p->weapon[0]) { p->weapon[1] = list[j]; break; }
}

void player_apply_echelon(apo_state *s, int new_e)
{
    apo_player *p = &s->p;
    int had = player_guns(p);
    if (new_e > p->echelon && p->lost_hull_this_echelon) {
        p->rebirth_debt = imax(0, p->rebirth_debt - 3);
        p->lost_hull_this_echelon = 0;
    }
    p->echelon = new_e;
    int lvl = imax(0, imin(MAX_ECHELON, p->echelon - p->rebirth_debt));
    int climbed = lvl > p->ship_level;
    p->ship_level = lvl;
    float nh = ech_hull_max(lvl), ne = ech_energy_max(lvl);
    p->energy += fmaxf(0, ne - p->energy_max);
    p->hull_max = nh;
    p->energy_max = ne;
    if (climbed) p->hull = p->hull_max;
    p->hull = fminf(p->hull, p->hull_max);
    p->energy = fminf(p->energy, p->energy_max);
    p->guns_unlocked = imax(had, weapon_slots_for(lvl));
    int unlocked = p->guns_unlocked;
    if (unlocked > had) {
        /* Newest gun goes straight into the hands: odd-numbered guns to the
         * primary trigger, even-numbered ones to the secondary. */
        int i = unlocked - 1;
        p->weapon[(i + 1) % 2 == 1 ? 0 : 1] = i;
    }
    clamp_weapons(p);
}

/* Verbs, merged from GameStation Go controls or from the attract autopilot. */
typedef struct {
    float turn, thrust, brake;
    int fire[2], fire_just[2], shield, shield_just, sw_just[2], tap[4];
    int sp_cycle, sp_fire;  /* Select steps specials, Start fires one */
    int aim_set;            /* paddle moved: snap heading to aim */
    float aim, strafe_x, strafe_y;
} verbs;

/* Keypad slots. "Best" follows unlock order: the weapons table is sorted by
 * `req`, the echelon that unlocks each gun, and guns unlock as a prefix of it,
 * so the newest unlocked gun is the best one. Key 1 holds the best, key 2 the
 * next, and so on; with fewer than ten guns the list repeats. A reprogrammed
 * slot keeps its gun for the rest of the run. */
void keyslots_refresh(apo_player *p)
{
    int list[64], m = owned_guns(p, list);
    for (int k = 0; k < KSLOTS; k++) {
        if ((p->kslot_custom & (1 << k)) && has_gun(p, p->kslot[k])) continue;
        p->kslot_custom &= ~(1 << k);
        p->kslot[k] = list[m - 1 - (k % m)];
    }
}

static void kp_note(apo_player *p, int note, int slot, int w, int code)
{
    p->kp_note = note;
    p->kp_note_t = 100;
    p->kp_note_slot = slot;
    p->kp_note_w = w;
    p->kp_note_code = code;
}

static void kp_set(apo_state *s, int slot, int w, int note)
{
    apo_player *p = &s->p;
    p->kslot[slot] = w;
    p->kslot_custom |= 1 << slot;
    p->kp_mode = KP_IDLE;
    kp_note(p, note, slot, w, w + 1);
    sfx(s, SFX_KP_SET, 1.f);
}

/* Digits fire slots; * digit puts a random unlocked gun in a slot; # digit NN
 * puts gun NN there; * * or # # (or any * or # mid-sequence) aborts; * and #
 * together, or within two ticks, put the best ten back. */
static void read_keypad(apo_state *s, const gsg_input *in, verbs *v)
{
    apo_player *p = &s->p;
    int list[64], n = owned_guns(p, list);
    keyslots_refresh(p);
    int tick = ++p->kp_tick;
    if (p->kp_note_t > 0) p->kp_note_t--;
    uint16_t kp = in->keys_pressed;
    int star = (kp & GSG_KEY_STAR) != 0, pound = (kp & GSG_KEY_POUND) != 0;
    int digit = -1;
    for (int k = 1; k <= 10 && digit < 0; k++)
        if (kp & GSG_KEY(k % 10)) digit = k % 10;

    if ((star && pound) || (star && tick - p->kp_pound_t <= 2) || (pound && tick - p->kp_star_t <= 2)) {
        p->kslot_custom = 0;
        keyslots_refresh(p);
        p->kp_mode = KP_IDLE;
        p->kp_star_t = p->kp_pound_t = -100;
        kp_note(p, KN_RESET, 0, 0, 0);
        sfx(s, SFX_KP_RESET, 1.f);
        digit = -1;
    } else if (star || pound) {
        if (star) p->kp_star_t = tick; else p->kp_pound_t = tick;
        if (p->kp_mode != KP_IDLE) {
            p->kp_mode = KP_IDLE;
            kp_note(p, KN_ABORT, 0, 0, 0);
            sfx(s, SFX_KP_ABORT, 1.f);
        } else {
            p->kp_mode = star ? KP_RANDOM_SLOT : KP_CODE_SLOT;
            p->kp_digits = 0;
            p->kp_code = 0;
            p->kp_note_t = 0;
            p->kp_fire_key = -1;
            sfx(s, SFX_KP_ENTER, star ? 1.f : 1.26f);
        }
        digit = -1;
    }

    if (digit >= 0) {
        int slot = digit == 0 ? 9 : digit - 1;
        switch (p->kp_mode) {
        case KP_RANDOM_SLOT: {
            int j = (int)(apo_rand(s) % (uint32_t)n);
            if (n > 1 && list[j] == p->kslot[slot]) j = (j + 1 + (int)(apo_rand(s) % (uint32_t)(n - 1))) % n;
            kp_set(s, slot, list[j], KN_SET_RANDOM);
            break;
        }
        case KP_CODE_SLOT:
            p->kp_slot = slot;
            p->kp_mode = KP_CODE_DIGITS;
            sfx(s, SFX_KP_DIGIT, 1.f + digit * 0.04f);
            break;
        case KP_CODE_DIGITS:
            p->kp_code = p->kp_code * 10 + digit;
            if (++p->kp_digits < 2) { sfx(s, SFX_KP_DIGIT, 1.f + digit * 0.04f); break; }
            if (p->kp_code < 1 || p->kp_code > APO_WEAPON_COUNT) {
                p->kp_mode = KP_IDLE;
                kp_note(p, KN_NO_SUCH, p->kp_slot, 0, p->kp_code);
                sfx(s, SFX_KP_FAILED, 1.f);
            } else if (!has_gun(p, p->kp_code - 1)) {
                p->kp_mode = KP_IDLE;
                kp_note(p, KN_LOCKED, p->kp_slot, p->kp_code - 1, p->kp_code);
                sfx(s, SFX_KP_FAILED, 1.f);
            } else kp_set(s, p->kp_slot, p->kp_code - 1, KN_SET_CODE);
            break;
        default:
            p->kp_fire_key = digit;
            v->fire_just[0] = 1;
            break;
        }
    }

    /* A held slot key puts its gun on the primary trigger and fires it. */
    if (p->kp_mode == KP_IDLE && p->kp_fire_key >= 0 && (in->keys_held & GSG_KEY(p->kp_fire_key))) {
        int slot = p->kp_fire_key == 0 ? 9 : p->kp_fire_key - 1;
        int w = p->kslot[slot];
        if (w != p->weapon[0]) {
            if (w == p->weapon[1]) p->weapon[1] = p->weapon[0];
            p->weapon[0] = w;
            if (p->charge_slot == 0) p->charge = 0, p->charge_slot = -1;
        }
        v->fire[0] = 1;
    } else {
        p->kp_fire_key = -1;
        if (v->fire_just[0] && !(in->pressed & (GSG_BTN_A | GSG_BTN_R1))) v->fire_just[0] = 0;
    }
}

static void cycle_weapon(apo_state *s, int slot, int step)
{
    apo_player *p = &s->p;
    int list[64], n = owned_guns(p, list);
    if (n <= 1) return;
    int at = 0;
    for (int j = 0; j < n; j++)
        if (list[j] == p->weapon[slot]) at = j;
    for (int i = 0; i < n; i++) {
        at = (at + step + n) % n;
        if (list[at] != p->weapon[1 - slot]) break;
    }
    p->weapon[slot] = list[at];
    sfx(s, SFX_SWITCH, slot ? 0.82f : 1.f);
}

void sim_reset(apo_state *s, int start_e)
{
    apo_player *p = &s->p;
    memset(p, 0, sizeof *p);
    memset(s->enemies, 0, sizeof s->enemies);
    memset(s->pshots, 0, sizeof s->pshots);
    memset(s->eshots, 0, sizeof s->eshots);
    memset(s->ebeams, 0, sizeof s->ebeams);
    memset(s->pickups, 0, sizeof s->pickups);
    memset(s->blasts, 0, sizeof s->blasts);
    memset(s->kill_times, 0, sizeof s->kill_times);
    clear_hazards(s, 2.f);
    s->m_state = s->m_pending = s->m_n = 0;
    memset(s->visitors, 0, sizeof s->visitors);
    s->visitor_wait = 0;
    s->drill_target = -1;
    memset(s->crates, 0, sizeof s->crates);
    memset(s->crate_bursts, 0, sizeof s->crate_bursts);
    s->crate_timer = 4.f;
    clear_hostiles(s);
    memset(s->mblasts, 0, sizeof s->mblasts);
    memset(s->hijacks, 0, sizeof s->hijacks);
    s->mid_crate_rung = -1;
    s->pirate_timer = 3.f;
    s->nuke_t = -1.f;
    s->plz_t = 0;
    s->plz_n = 0;
    p->x = 240; p->y = 140; p->angle = -PI_F * 0.5f;
    p->alive = 1;
    p->hull_max = p->hull = ech_hull_max(0);
    p->energy_max = p->energy = ech_energy_max(0);
    p->charge_slot = -1;
    for (int i = 0; i < 4; i++) p->tap_t[i] = -10.f;
    s->elapsed = 0; s->aggression = 0; s->spawn_timer = 1.2f; s->shake = 0; s->flash = 0;
    s->warp_t = 0; s->banner_t = 180;
    if (start_e > 0) {
        p->practice = 1;
        p->kills = ech_threshold(start_e);
        for (int e = 1; e <= start_e; e++) player_apply_echelon(s, e);
        s->aggression = fminf(1.f, p->kills / 700.f);
    }
    s->biome = p->echelon % APO_BIOME_COUNT;
    p->kp_fire_key = -1;
    p->paddle_last = -1000000;   /* first frame reads the knob whatever it says */
    p->kp_star_t = p->kp_pound_t = -100;
    keyslots_refresh(p);
}

static void read_verbs(apo_state *s, const gsg_input *in, verbs *v)
{
    memset(v, 0, sizeof *v);
    uint32_t h = in->held, pr = in->pressed;
    if (h & GSG_BTN_LEFT) v->turn -= 1.f;
    if (h & GSG_BTN_RIGHT) v->turn += 1.f;
    v->thrust = (h & GSG_BTN_UP) ? 1.f : 0.f;
    v->brake = (h & GSG_BTN_DOWN) ? 1.f : 0.f;
    /* Trackball strafes: the ship slides the way the ball rolls, in screen
     * space, whatever its heading. */
    float k = 0.0625f * (float)s->cfg.strafe;
    v->strafe_x = clampf(in->trackball_dx * k, -STRAFE_MAX, STRAFE_MAX);
    v->strafe_y = clampf(in->trackball_dy * k, -STRAFE_MAX, STRAFE_MAX);
    /* Spinner (GameStation Go): its travel is summed exactly in integer
     * units and wrapped per knob turn, so the heading follows the knob with
     * no drift: one turn of the knob is one turn of the ship. */
    if (s->cfg.paddle_aim && (in->paddle_flags & GSG_PADDLE_SPINNER)) {
        if (in->paddle_delta) {
            s->p.spin_acc = (int32_t)(((int64_t)s->p.spin_acc + in->paddle_delta) % SPIN_LAP);
            if (s->p.spin_acc < 0) s->p.spin_acc += SPIN_LAP;
            v->aim_set = 1;
            v->aim = wrapf(-PI_F * 0.5f + (float)s->p.spin_acc * (2.f * PI_F / (float)SPIN_LAP));
        }
    }
    /* Absolute paddle (a pot with stops): centre points up, either end points
     * down, and the ship snaps to it whenever the knob moves past a small
     * deadband, so a jittery pot holds still. Between moves the D-pad turns
     * as usual. */
    else if (s->cfg.paddle_aim) {
        int d = in->paddle - s->p.paddle_last;
        if (d > PADDLE_DEADBAND || d < -PADDLE_DEADBAND) {
            s->p.paddle_last = in->paddle;
            v->aim_set = 1;
            v->aim = wrapf(-PI_F * 0.5f + (float)in->paddle * (PI_F / 32768.f));
        }
    }
    /* By legend: A (right face button) or R1 is the primary trigger, B
     * (bottom) or L1 the secondary, and X or Y (top, left) hold the shield.
     * R2 and L2 cycle the primary and secondary guns. */
    v->fire[0] = (h & (GSG_BTN_A | GSG_BTN_R1)) != 0;
    v->fire_just[0] = (pr & (GSG_BTN_A | GSG_BTN_R1)) != 0;
    v->fire[1] = (h & (GSG_BTN_B | GSG_BTN_L1)) != 0;
    v->fire_just[1] = (pr & (GSG_BTN_B | GSG_BTN_L1)) != 0;
    v->shield = (h & (GSG_BTN_X | GSG_BTN_Y)) != 0;
    v->shield_just = (pr & (GSG_BTN_X | GSG_BTN_Y)) != 0;
    v->sp_cycle = (pr & GSG_BTN_SELECT) != 0;
    v->sp_fire = (pr & GSG_BTN_START) != 0;
    v->sw_just[0] = (pr & GSG_BTN_R2) != 0;
    v->sw_just[1] = (pr & GSG_BTN_L2) != 0;
    v->tap[0] = (pr & GSG_BTN_UP) != 0;
    v->tap[1] = (pr & GSG_BTN_DOWN) != 0;
    v->tap[2] = (pr & GSG_BTN_LEFT) != 0;
    v->tap[3] = (pr & GSG_BTN_RIGHT) != 0;
    if (s->p.alive) read_keypad(s, in, v);
}

static int nearest_enemy(apo_state *s, float x, float y, float reach)
{
    int best = -1;
    float bd = reach * reach;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float dx = e->x - x, dy = e->y - y, d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

/* Attract mode: a pilot that circles, faces the nearest hull and fires. */
static void autopilot(apo_state *s, verbs *v)
{
    memset(v, 0, sizeof *v);
    apo_player *p = &s->p;
    int t = nearest_enemy(s, p->x, p->y, 400.f);
    float want = p->angle;
    float dist = 999.f;
    if (t >= 0) {
        apo_enemy *e = &s->enemies[t];
        want = atan2f(e->y - p->y, e->x - p->x);
        dist = lenf(e->x - p->x, e->y - p->y);
    }
    float d = wrapf(want - p->angle);
    v->turn = clampf(d * 3.f, -1.f, 1.f);
    v->thrust = (dist > 110.f && fabsf(d) < 0.6f) ? 1.f : 0.f;
    v->brake = dist < 45.f ? 1.f : 0.f;
    v->fire[0] = v->fire_just[0] = fabsf(d) < 0.35f && t >= 0 && (int)(s->elapsed * 8) % 2 == 0;
    v->fire[1] = fabsf(d) < 0.5f && t >= 0;
    v->shield = p->hull < p->hull_max * 0.4f;
}

static void begin_jump(apo_state *s, int mode)
{
    apo_player *p = &s->p;
    if (p->echelon < JUMP_MIN_ECHELON) return;
    if (mode == 1 && p->echelon < JUMP_REVERSE_ECHELON) return;
    if (mode >= 2 && p->echelon < JUMP_STRAFE_ECHELON) return;
    float scale = powf(1.2f, (float)imax(0, imin(p->echelon, PEAK) - JUMP_MIN_ECHELON));
    float cost = p->energy_max * 0.10f * scale * (mode == 1 ? 0.5f : mode >= 2 ? 0.25f : 1.f);
    if (p->energy < cost) return;
    float len = 27.f * scale * (mode == 1 ? 0.5f : mode >= 2 ? 0.25f : 1.f);
    float a = p->angle + (mode == 1 ? PI_F : mode == 2 ? -PI_F * 0.5f : mode == 3 ? PI_F * 0.5f : 0);
    float dx = cosf(a), dy = sinf(a);
    p->energy -= cost;
    /* Walk the corridor: everything along it dies, and the trail glows. */
    int steps = (int)(len / 3.f) + 1;
    for (int k = 0; k <= steps; k++) {
        float x = p->x + dx * len * k / steps, y = p->y + dy * len * k / steps;
        part(s, x, y, 0, 0, 0.5f, gsg_rgb(120, 230, 255), 2, 1);
        for (int i = 0; i < MAX_ENEMIES; i++) {
            apo_enemy *e = &s->enemies[i];
            if (e->alive && lenf(e->x - x, e->y - y) < e->radius + 8.f) e->hp = -1.f, e->flash = 1.f;
        }
    }
    p->x += dx * len; p->y += dy * len;
    sfx(s, SFX_JUMP, 1.f);
    s->shake = fmaxf(s->shake, 2.f);
}

static void step_player(apo_state *s, const verbs *v)
{
    apo_player *p = &s->p;
    if (!p->alive) return;
    float dt = APO_DT;
    p->time_alive += dt;
    p->hit_flash = fmaxf(0, p->hit_flash - dt * 4.f);
    p->invuln = fmaxf(0, p->invuln - dt);
    p->shield_broken = fmaxf(0, p->shield_broken - dt);
    for (int i = 0; i < 4; i++) p->shield_marks[i][1] = fmaxf(0, p->shield_marks[i][1] - dt);
    int e = p->ship_level;
    float ts = ech_turn_speed(e);
    if (v->aim_set) p->angle = v->aim;
    p->angle += v->turn * ts * dt;
    p->angle = wrapf(p->angle);
    float fx = cosf(p->angle), fy = sinf(p->angle);
    p->thrusting = v->thrust > 0.05f;
    float acc = ech_accel(e);
    p->vx += fx * acc * v->thrust * dt - fx * acc * 0.72f * v->brake * dt;
    p->vy += fy * acc * v->thrust * dt - fy * acc * 0.72f * v->brake * dt;
    float damp = expf(-0.95f * dt);
    p->vx *= damp; p->vy *= damp;
    float sp = lenf(p->vx, p->vy), mv = ech_max_speed(e);
    if (sp > mv) { p->vx *= mv / sp; p->vy *= mv / sp; }
    p->x += p->vx * dt + v->strafe_x; p->y += p->vy * dt + v->strafe_y;
    if (p->x < -WRAP_MARGIN) p->x = W + WRAP_MARGIN; else if (p->x > W + WRAP_MARGIN) p->x = -WRAP_MARGIN;
    if (p->y < -WRAP_MARGIN) p->y = H + WRAP_MARGIN; else if (p->y > H + WRAP_MARGIN) p->y = -WRAP_MARGIN;
    if (p->thrusting && ((int)(p->time_alive * 60) & 1)) {
        float ss = player_scale(p);
        part(s, p->x - fx * 9 * ss, p->y - fy * 9 * ss, -fx * 40 + apo_frand(s, -10, 10), -fy * 40 + apo_frand(s, -10, 10),
             0.25f, gsg_rgb(90, 200, 255), 1, 1);
    }
    p->cd[0] = fmaxf(0, p->cd[0] - dt);
    p->cd[1] = fmaxf(0, p->cd[1] - dt);
    int charged = p->overshield > 0;
    /* The held shield needs strength above zero; at zero a press only
     * gives a dud click. An overshield raises it whatever the strength. */
    int want = charged || (v->shield && p->shield_broken <= 0);
    if (want && (charged || p->energy > 3.f)) {
        if (!p->shield_active) sfx(s, SFX_SHIELD, 1.f);
        p->shield_active = 1;
    } else p->shield_active = 0;
    float regen = ech_energy_regen(e) * ((p->shield_active && !charged) ? 0.30f : 1.f);
    p->energy = fminf(p->energy_max, p->energy + regen * dt);
    /* Double taps jump: thrust forward, brake reverse, turns strafe. */
    for (int k = 0; k < 4; k++)
        if (v->tap[k]) {
            if (p->time_alive - p->tap_t[k] <= JUMP_TAP_WINDOW) { p->tap_t[k] = -10.f; begin_jump(s, k); }
            else p->tap_t[k] = p->time_alive;
        }
    if (v->sw_just[0]) cycle_weapon(s, 0, 1);
    if (v->sw_just[1]) cycle_weapon(s, 1, 1);
}

/* ---- player fire ------------------------------------------------------------ */
static apo_shot *new_pshot(apo_state *s)
{
    for (int i = 0; i < MAX_PBULLETS; i++)
        if (!s->pshots[i].alive) { memset(&s->pshots[i], 0, sizeof(apo_shot)); s->pshots[i].alive = 1; s->pshots[i].last_hit = -1; return &s->pshots[i]; }
    return NULL;
}

static void fire_weapon(apo_state *s, const apo_weapon *w, int slot, float charge)
{
    apo_player *p = &s->p;
    float boost = 1.f + 2.2f * charge;
    int count = w->count;
    if (w->swarm) count = imax(count, imin(p->echelon, 100));
    if (charge > 0) count = (int)lroundf(count * (1.f + charge));
    float fan = w->spread;
    if (w->swarm && count > w->count) fan = fmaxf(fan, fminf(1.3f, 0.05f * count));
    float fx = cosf(p->angle), fy = sinf(p->angle), sc = player_scale(p) / 0.8f;
    int centred = w->kind == WK_SAW;
    /* Sidewinder (side offset past 1 rad): two fans, one off each flank, of
     * ceil(echelon / 2) rounds each, widening with the count. */
    int sides = w->offset > 1.f, per_side = 0;
    float side_fan = 0.f;
    if (sides) {
        per_side = imax(1, (p->echelon + 1) / 2);
        if (charge > 0) per_side = (int)lroundf(per_side * (1.f + charge));
        count = per_side * 2;
        side_fan = fminf(1.6f, 0.14f * (per_side - 1));
    }
    for (int i = 0; i < count; i++) {
        float a, xoff;
        if (sides) {
            float sg = i < per_side ? 1.f : -1.f;
            int k = i % per_side;
            float t = per_side > 1 ? (float)k / (per_side - 1) - 0.5f : 0.f;
            a = sg * (w->offset + t * side_fan);
            xoff = sg * w->offset * 7.f * sc;
        } else {
            if (count <= 1) a = 0;
            else if (fan >= TAU_F - 0.05f) a = TAU_F * i / count;
            else if (w->offset != 0) a = w->offset * (i % 2 == 0 ? 1.f : -1.f);
            else a = ((float)i / (count - 1) - 0.5f) * fan;
            xoff = a * 7.f * sc;
        }
        apo_shot *b = new_pshot(s);
        if (!b) break;
        float dx = cosf(p->angle + a), dy = sinf(p->angle + a);
        b->x = centred ? p->x : p->x + fx * 8 * sc - fy * xoff;
        b->y = centred ? p->y : p->y + fy * 8 * sc + fx * xoff;
        b->vx = dx * w->speed + (centred ? 0 : p->vx * 0.35f);
        b->vy = dy * w->speed + (centred ? 0 : p->vy * 0.35f);
        b->dmg = w->dmg * boost;
        b->kind = (int16_t)w->kind;
        b->color = c8(w->color);
        b->life = b->max_life = w->life;
        b->radius = w->radius;
        b->pierce = (int16_t)(w->pierce + (int)(4.f * charge));
        b->homing = w->homing;
        b->fuse = w->fuse;
        b->blast = w->blast;
        b->blast_dmg = w->blast_dmg * boost;
        b->grow = w->grow;
        b->push = w->push;
        b->yank = w->yank;
        b->freeze = w->freeze;
        b->slow = w->slow;
        b->dot_dps = w->dot_dps * boost;
        b->dot_time = w->dot_time;
        b->stun = w->stun;
        b->bounce = (int16_t)w->bounce;
        b->through = (int16_t)w->through;
        b->zap = w->zap;
        if (w->kind == WK_BARREL) { b->blast = w->blast; b->blast_dmg = w->blast_dmg; }
        if (w->kind == WK_STICKY || w->kind == WK_NAPALM || w->kind == WK_GRENADE || w->kind == WK_ACID)
            if (b->blast <= 0) b->blast = 18.f, b->blast_dmg = w->dmg * 0.5f;
        if (w->kind == WK_SMART || w->kind == WK_SQUID) b->homing = fmaxf(b->homing, 3.f);
    }
    int heavy = w->cost >= 14.f || charge > 0;
    switch (w->kind) {
    case WK_ORB: case WK_RAIL: case WK_BOMB: case WK_NAPALM: case WK_BARREL: case WK_TORPEDO:
        sfx(s, SFX_SHOT_HEAVY, slot ? 0.9f : 1.f); break;
    case WK_WAVE: sfx(s, SFX_WAVE, 1.f); break;
    case WK_LASER: case WK_MISSILE: case WK_CRYO: case WK_SHARD:
        sfx(s, SFX_SHOT_ALT, slot ? 0.9f : 1.15f); break;
    default: sfx(s, SFX_SHOT, (slot ? 0.9f : 1.f) * (w->kind == WK_FLAME ? 0.6f : 1.f)); break;
    }
    if (heavy || w->kind == WK_RAIL) s->shake = fmaxf(s->shake, 0.8f);
}

static void hit_enemy(apo_state *s, int i, float dmg, uint16_t c, int fx);

/* Held beams (ion beam, point defence) and the annihilator's wedge burn
 * everything under them each frame they are held. */
static void fire_beam(apo_state *s, const apo_weapon *w, int auto_aim)
{
    apo_player *p = &s->p;
    float dt = APO_DT;
    float cost = w->beam_cost * dt;
    if (p->energy < cost) return;
    float a = p->angle;
    if (auto_aim) {
        int t = nearest_enemy(s, p->x, p->y, w->beam_range);
        if (t < 0) return;
        a = atan2f(s->enemies[t].y - p->y, s->enemies[t].x - p->x);
    }
    p->energy -= cost;
    float dx = cosf(a), dy = sinf(a), sc = player_scale(p) / 0.8f;
    float x0 = p->x + dx * 8 * sc, y0 = p->y + dy * 8 * sc;
    float len = w->beam_range;
    p->beaming = 1;
    p->beam_x0 = x0; p->beam_y0 = y0; p->beam_x1 = x0 + dx * len; p->beam_y1 = y0 + dy * len;
    p->beam_w = w->beam_width;
    p->beam_color = c8(w->color);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float rx = e->x - x0, ry = e->y - y0, t = rx * dx + ry * dy;
        if (t < 0 || t > len) continue;
        float perp = fabsf(rx * dy - ry * dx);
        if (perp <= e->radius + w->beam_width) {
            hit_enemy(s, i, w->beam_dps * dt, p->beam_color, 0);
            if ((apo_rand(s) & 7) == 0) part(s, e->x, e->y, apo_frand(s, -30, 30), apo_frand(s, -30, 30), 0.2f, p->beam_color, 1, 1);
        }
    }
}

static void fire_cone(apo_state *s, const apo_weapon *w, int held)
{
    apo_player *p = &s->p;
    float dt = APO_DT;
    if (!held) { p->cone_len = 0; return; }
    float cost = w->cone_cost * dt;
    if (p->energy < cost) { p->cone_len = 0; return; }
    p->energy -= cost;
    p->cone_len = fminf(260.f, p->cone_len + w->cone_growth * dt);
    p->cone_half = w->cone_half;
    p->coning = 1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float rx = e->x - p->x, ry = e->y - p->y, d = lenf(rx, ry);
        if (d > p->cone_len + e->radius) continue;
        float da = fabsf(wrapf(atan2f(ry, rx) - p->angle));
        if (da <= w->cone_half + e->radius / fmaxf(d, 1.f)) hit_enemy(s, i, w->cone_dps * dt, c8(w->color), 0);
    }
}

static void fire_slot(apo_state *s, int slot, const verbs *v)
{
    apo_player *p = &s->p;
    { int gl[64]; if (slot == 1 && owned_guns(p, gl) <= 1) return; }
    const apo_weapon *w = &APO_WEAPONS[p->weapon[slot]];
    int held = v->fire[slot];
    if (w->kind == WK_BEAM) { if (held) fire_beam(s, w, 0); return; }
    if (w->kind == WK_PD) { if (held && p->energy > p->energy_max * 0.2f) fire_beam(s, w, 1); return; }
    if (w->kind == WK_CONE) { fire_cone(s, w, held); return; }
    if (w->charge) {
        if (held && p->cd[slot] <= 0 && (p->charge_slot == -1 || p->charge_slot == slot)) {
            if (p->charge_slot != slot) { p->charge_slot = slot; p->charge = 0; sfx(s, SFX_CHARGE, 1.f); }
            p->charge = fminf(1.f, p->charge + APO_DT / CHARGE_TIME);
            return;
        }
        if (p->charge_slot != slot) return;
        float c = p->charge;
        p->charge = 0; p->charge_slot = -1;
        if (c < CHARGE_MIN) return;
        float cost = w->cost * (0.7f + 0.9f * c);
        if (p->energy < cost) return;
        p->energy -= cost;
        p->cd[slot] = w->cd;
        fire_weapon(s, w, slot, c);
        return;
    }
    if (held && p->cd[slot] <= 0 && (!w->semi || v->fire_just[slot]) && p->energy >= w->cost) {
        p->energy -= w->cost;
        p->cd[slot] = w->cd;
        fire_weapon(s, w, slot, 0);
    }
}

/* ---- enemies ---------------------------------------------------------------- */
static void configure_enemy(apo_state *s, apo_enemy *e, int kind, float x, float y, int echelon)
{
    memset(e, 0, sizeof *e);
    e->alive = 1;
    e->kind = (int16_t)kind;
    e->x = x; e->y = y;
    e->rot = apo_frand(s, 0, TAU_F);
    e->facing = e->rot;
    e->hull_tier = (int16_t)imin(echelon / 5, 3);
    e->phase = apo_frand(s, 0, TAU_F);
    e->sides = (int16_t)irand(s, 3, 7);
    e->hue = fmodf(0.52f + apo_frand(s, 0, 1) * 0.34f + echelon * 0.021f, 1.f);
    e->spin = apo_frand(s, -2.2f, 2.2f);
    e->orbit_dir = (apo_rand(s) & 1) ? 1.f : -1.f;
    float peak = (float)imin(echelon, PEAK), late = (float)ech_late(echelon);
    float scale = 1.f + 0.035f * peak + 0.006f * late;
    static const struct { float hp, r, sp; int score; float fr; } T[EK_COUNT] = {
        [EK_DRIFTER] = {8, 6, 34, 10, 3.4f},   [EK_SHOOTER] = {12, 7, 40, 20, 1.9f},
        [EK_CHASER] = {10, 6.5f, 58, 20, 3.f}, [EK_WEAVER] = {12, 7, 52, 25, 2.6f},
        [EK_SPLITTER] = {16, 8, 36, 30, 3.2f}, [EK_TANK] = {40, 10, 26, 60, 1.5f},
        [EK_ORBITER] = {14, 6.5f, 70, 25, 2.4f}, [EK_LANCER] = {16, 6.5f, 64, 35, 2.6f},
        [EK_BROOD] = {30, 11, 22, 80, 2.4f},   [EK_LINKER] = {22, 8.5f, 30, 45, 2.8f},
        [EK_MINER] = {34, 9.5f, 24, 70, 2.6f}, [EK_DRONE] = {6, 4.5f, 30, 5, 3.4f},
        [EK_SCOUT] = {9, 6, 60, 20, 3.f},      [EK_CORSAIR] = {12, 7, 47, 25, 2.3f},
        [EK_MANTA] = {14, 7, 48, 30, 2.7f},    [EK_PRONG] = {17, 7, 56, 35, 2.7f},
        [EK_SKIFF] = {16, 7.5f, 42, 35, 2.5f}, [EK_FRIGATE] = {32, 9.5f, 27, 65, 2.1f},
        [EK_RAMMER] = {18, 7, 66, 40, 3.f},    [EK_DISC] = {18, 7.5f, 50, 40, 2.8f},
    };
    e->hp = T[kind].hp; e->radius = T[kind].r; e->speed = T[kind].sp;
    e->score = (int16_t)T[kind].score; e->fire_rate = T[kind].fr;
    if (kind == EK_TANK || kind == EK_BROOD || kind == EK_MINER) e->sides = 6;
    if (kind == EK_LINKER) e->sides = 4;
    if (kind == EK_LANCER) e->spin *= 1.6f;
    e->big = e->radius >= 9.5f;
    e->max_hp = e->hp = e->hp * (1.f + 0.14f * peak + 0.03f * late);
    e->radius *= scale;
    e->speed *= scale;
    e->bullet_speed = 105.f + 6.f * peak + 1.f * late;
    float opening = clampf(0.55f + 0.057f * fminf((float)echelon, 8.f), 0.55f, 1.f);
    e->bullet_dmg = (6.f + 1.3f * peak * clampf(peak / 6.f, 0.62f, 1.f)) * opening + 1.7f * late;
    e->fire_rate *= 1.f - 0.005f * (float)imax(echelon - 50, 0);
    e->fire_cd = apo_frand(s, 0.4f, e->fire_rate);
    e->wobble = apo_frand(s, 0.6f, 1.8f);
    e->weapon = (int16_t)enemy_weapon_for(echelon, kind);
    e->cadence = enemy_cadence_for(e->weapon);
    if (kind == EK_SPLITTER) e->split_into = echelon >= 16 ? 3 : 2;
    if (kind == EK_MINER) {
        e->mine_every = fmaxf(1.5f, 3.4f - echelon * 0.07f);
        e->mine_cd = apo_frand(s, 0.9f, e->mine_every);
    }
    if (kind == EK_BROOD) {
        e->brood_count = (int16_t)(2 + echelon / 8);
        e->brood_every = fmaxf(2.2f, 4.4f - echelon * 0.08f);
        e->brood_cd = apo_frand(s, 1.4f, 2.6f);
    }
    e->hull_len = apo_frand(s, 0.78f, 1.22f);
    e->hull_wid = apo_frand(s, 0.78f, 1.22f);
    e->wing_style = (int16_t)irand(s, 0, 5);
    e->wing_span = apo_frand(s, 0.72f, 1.22f);
    e->paint_style = (int16_t)irand(s, 0, 4);
    e->engine_style = (int16_t)irand(s, 0, 2);
    e->sat = apo_frand(s, 0.42f, 0.78f);
    e->bri = apo_frand(s, 0.72f, 0.98f);
    e->accent_hue = fmodf(e->hue + apo_frand(s, 0.10f, 0.40f), 1.f);
}

static int free_enemy(apo_state *s)
{
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (!s->enemies[i].alive) return i;
    return -1;
}
static int enemy_count(apo_state *s)
{
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) n += s->enemies[i].alive;
    return n;
}

static void spawn_enemy(apo_state *s)
{
    int slot = free_enemy(s);
    if (slot < 0) return;
    int pool[48];
    int n = kind_pool(s->p.echelon, pool);
    int kind = pool[apo_rand(s) % (uint32_t)n];
    float x, y;
    switch (apo_rand(s) % 4) {
    case 0: x = apo_frand(s, 0, W); y = -12; break;
    case 1: x = W + 12; y = apo_frand(s, 0, H); break;
    case 2: x = apo_frand(s, 0, W); y = H + 12; break;
    default: x = -12; y = apo_frand(s, 0, H); break;
    }
    if (lenf(x - s->p.x, y - s->p.y) < 60.f) { x = W - x; y = H - y; }
    apo_enemy *e = &s->enemies[slot];
    configure_enemy(s, e, kind, x, y, s->p.echelon);
    e->speed *= 1.f + s->aggression * 0.22f;
    e->hp *= 1.f + s->aggression * 0.35f;
    e->max_hp = e->hp;
}

static void director(apo_state *s)
{
    s->spawn_timer -= APO_DT;
    int cap = enemy_cap_at(s->p.echelon), alive = enemy_count(s);
    if (s->spawn_timer <= 0 && alive < cap) {
        int e = imin(s->p.echelon, PEAK);
        s->spawn_timer = fmaxf(0.34f, 1.45f - 0.05f * e - 0.40f * s->aggression);
        int group = spawn_wave(e);
        if (apo_frand(s, 0, 1) < 0.30f + s->aggression * 0.3f) group++;
        for (int i = 0; i < group && enemy_count(s) < cap; i++) spawn_enemy(s);
    } else if (alive >= cap) s->spawn_timer = fmaxf(s->spawn_timer, 0.22f);
}

static void enemy_shot(apo_state *s, apo_enemy *src, float x, float y, float vx, float vy, float dmg,
                       int kind, uint16_t c, float life, float r, float homing)
{
    for (int i = 0; i < MAX_EBULLETS; i++)
        if (!s->eshots[i].alive) {
            apo_shot *b = &s->eshots[i];
            memset(b, 0, sizeof *b);
            b->alive = 1; b->x = x; b->y = y; b->vx = vx; b->vy = vy; b->dmg = dmg; b->kind = (int16_t)kind;
            b->color = c; b->life = b->max_life = life; b->radius = r; b->homing = homing; b->last_hit = -1;
            b->src = src ? (int16_t)(src - s->enemies + 1) : 0;
            return;
        }
}

static void rot2(float *x, float *y, float a)
{
    float c = cosf(a), sn = sinf(a), nx = *x * c - *y * sn, ny = *x * sn + *y * c;
    *x = nx; *y = ny;
}

static void enemy_fire(apo_state *s, apo_enemy *e)
{
    apo_player *p = &s->p;
    float dx = p->x - e->x, dy = p->y - e->y, d = fmaxf(1.f, lenf(dx, dy));
    dx /= d; dy /= d;
    float spd = e->bullet_speed, dmg = e->bullet_dmg;
    uint16_t rose = gsg_rgb(255, 107, 128), warm = gsg_rgb(255, 128, 102), lilac = gsg_rgb(242, 184, 255);
    uint16_t orange = gsg_rgb(255, 158, 77);
    float vx, vy;
#define SHOT(ang, mul, dm, kind, col, life, rad, hom) do { vx = dx; vy = dy; rot2(&vx, &vy, (ang)); \
        enemy_shot(s, e, e->x, e->y, vx * spd * (mul), vy * spd * (mul), (dm), (kind), (col), (life), (rad), (hom)); } while (0)
    switch (e->weapon) {
    case EW_FAN3: for (int k = 0; k < 3; k++) SHOT((k - 1) * 0.19f, 1, dmg, WK_BOLT, rose, 3.4f, 2, 0); break;
    case EW_FAN5: for (int k = 0; k < 5; k++) SHOT((k - 2) * 0.16f, 1, dmg, WK_BOLT, rose, 3.4f, 2, 0); break;
    case EW_TWIN:
        enemy_shot(s, e, e->x - dy * 4, e->y + dx * 4, dx * spd, dy * spd, dmg, WK_BOLT, rose, 3.4f, 2, 0);
        enemy_shot(s, e, e->x + dy * 4, e->y - dx * 4, dx * spd, dy * spd, dmg, WK_BOLT, rose, 3.4f, 2, 0);
        break;
    case EW_SPIRAL: {
        float sw = sinf(e->age * 2.4f + e->phase) * 0.9f;
        for (int k = 0; k < 2; k++) SHOT(sw + k * PI_F, 1, dmg, WK_BOLT, gsg_rgb(209, 148, 255), 3.6f, 2, 0);
        break;
    }
    case EW_HOMING: SHOT(0, 0.8f, dmg * 0.9f, WK_MISSILE, orange, 4.8f, 2.2f, 1.6f); break;
    case EW_STORM: for (int k = 0; k < 3; k++) SHOT((k - 1) * 0.3f, 0.85f, dmg * 0.85f, WK_MISSILE, orange, 4.8f, 2.2f, 1.5f); break;
    case EW_RING5: case EW_RING8: {
        int n = e->weapon == EW_RING5 ? 5 : 8;
        for (int k = 0; k < n; k++) {
            float a = TAU_F * k / n + e->phase;
            enemy_shot(s, e, e->x, e->y, cosf(a) * spd * 0.8f, sinf(a) * spd * 0.8f, dmg * 0.9f, WK_BOLT, lilac, 3.8f, 2, 0);
        }
        break;
    }
    case EW_LANCE: SHOT(0, 1.9f, dmg * 1.35f, WK_LASER, gsg_rgb(255, 217, 128), 2.6f, 1.6f, 0); break;
    case EW_ORB3: case EW_ORB5: {
        int n = e->weapon == EW_ORB3 ? 3 : 5;
        for (int k = 0; k < n; k++) SHOT(((float)k - (n - 1) * 0.5f) * 0.22f, 0.72f, dmg, WK_ORB, warm, 3.4f, 2.6f, 0);
        break;
    }
    case EW_SEEK: for (int k = 0; k < 2; k++) SHOT(((float)k - 0.5f) * 0.55f, 0.72f, dmg * 0.85f, WK_MISSILE, gsg_rgb(255, 140, 64), 5.2f, 2.2f, 4.6f); break;
    case EW_BEAM:
        for (int i = 0; i < MAX_EBEAMS; i++)
            if (!s->ebeams[i].alive) {
                apo_ebeam *b = &s->ebeams[i];
                b->alive = 1; b->x = e->x; b->y = e->y; b->dx = dx; b->dy = dy; b->t = 0; b->dmg = dmg * 1.5f; b->len = 250; b->fired = 0;
                break;
            }
        break;
    default: SHOT(0, 1, dmg, WK_BOLT, rose, 3.4f, 2, 0); break;
    }
#undef SHOT
}

static void launch_brood(apo_state *s, apo_enemy *e)
{
    int ei = (int)(e - s->enemies);
    float px = e->x, py = e->y, hue = e->hue;
    int cap = enemy_cap_at(s->p.echelon) + 6;
    for (int k = 0; k < e->brood_count && enemy_count(s) < cap; k++) {
        int slot = free_enemy(s);
        if (slot < 0) break;
        apo_enemy *d = &s->enemies[slot];
        configure_enemy(s, d, EK_DRONE, px, py, s->p.echelon);
        float a = apo_frand(s, 0, TAU_F);
        d->vx = cosf(a) * 60; d->vy = sinf(a) * 60;
        d->hue = hue;
    }
    (void)ei;
}

static void step_enemy(apo_state *s, apo_enemy *e)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    e->age += dt;
    e->rot += e->spin * dt;
    e->flash = fmaxf(0, e->flash - dt * 5.f);
    e->slow_t = fmaxf(0, e->slow_t - dt);
    e->heat = fmaxf(0, e->heat - 0.55f * dt);
    if (e->dot_t > 0) { e->dot_t -= dt; e->hp -= e->dot_dps * dt; }
    if (e->stun > 0) { e->stun -= dt; float k = expf(-1.4f * dt); e->vx *= k; e->vy *= k; goto move; }
    if (e->frozen > 0) { e->frozen -= dt; e->vx = e->vy = 0; return; }
    if (e->push_t > 0) { e->push_t -= dt; float k = expf(-1.6f * dt); e->vx *= k; e->vy *= k; goto move; }
    {
        float tx = p->x - e->x, ty = p->y - e->y, dist = fmaxf(1.f, lenf(tx, ty));
        float dx = tx / dist, dy = ty / dist, ox = -dy, oy = dx; /* orthogonal */
        float wx = 0, wy = 0, rate = 0.6f, sp = e->speed;
        float a;
        switch (e->kind) {
        case EK_DRIFTER: case EK_DRONE:
            a = sinf(e->age * e->wobble + e->phase) * 0.5f; wx = dx; wy = dy; rot2(&wx, &wy, a);
            wx *= sp * 0.85f; wy *= sp * 0.85f; rate = 0.6f; break;
        case EK_SHOOTER: {
            float want = dist > 140 ? sp : dist < 90 ? -sp * 0.7f : 0, side = sinf(e->age * 0.8f + e->phase) * sp * 0.4f;
            wx = dx * want + ox * side; wy = dy * want + oy * side; rate = 1.4f; break;
        }
        case EK_CHASER: wx = dx * sp * 1.25f; wy = dy * sp * 1.25f; rate = 1.6f; break;
        case EK_WEAVER: a = sinf(e->age * e->wobble * 2.f) * 0.9f; wx = dx; wy = dy; rot2(&wx, &wy, a); wx *= sp; wy *= sp; rate = 1.2f; break;
        case EK_SPLITTER: wx = dx * sp * 0.8f; wy = dy * sp * 0.8f; rate = 0.8f; break;
        case EK_TANK: wx = dx * sp * 0.7f; wy = dy * sp * 0.7f; rate = 0.5f; break;
        case EK_ORBITER: wx = ox * e->orbit_dir * sp + dx * (dist - 95) * 0.9f; wy = oy * e->orbit_dir * sp + dy * (dist - 95) * 0.9f; rate = 1.1f; break;
        case EK_SCOUT: a = sinf(e->age * 3.f + e->phase) * 0.65f; wx = dx; wy = dy; rot2(&wx, &wy, a); wx *= sp; wy *= sp; rate = 1.5f; break;
        case EK_CORSAIR: {
            float k = dist > 100 ? 0.7f : -0.25f;
            wx = dx * sp * k + ox * e->orbit_dir * sp * 0.75f; wy = dy * sp * k + oy * e->orbit_dir * sp * 0.75f; rate = 1.1f; break;
        }
        case EK_MANTA: a = sinf(e->age * 1.2f + e->phase) * 0.65f; wx = dx; wy = dy; rot2(&wx, &wy, a); wx *= sp; wy *= sp; rate = 0.8f; break;
        case EK_PRONG: { float k = dist > 85 ? 1.1f : 0.45f; wx = dx * sp * k; wy = dy * sp * k; rate = 1.f; break; }
        case EK_SKIFF: {
            float k = dist > 120 ? 0.65f : -0.3f;
            wx = dx * sp * k + ox * e->orbit_dir * sp * 0.6f; wy = dy * sp * k + oy * e->orbit_dir * sp * 0.6f; rate = 1.f; break;
        }
        case EK_FRIGATE: {
            float side = sinf(e->age * 0.6f + e->phase) * sp * 0.25f;
            wx = dx * sp * 0.7f + ox * side; wy = dy * sp * 0.7f + oy * side; rate = 0.5f; break;
        }
        case EK_RAMMER: { float k = dist < 130 ? 1.35f : 0.8f; wx = dx * sp * k; wy = dy * sp * k; rate = 1.4f; break; }
        case EK_DISC: wx = ox * e->orbit_dir * sp + dx * (dist - 110) * 0.65f; wy = oy * e->orbit_dir * sp + dy * (dist - 110) * 0.65f; rate = 0.9f; break;
        case EK_MINER: case EK_LINKER: {
            float want = dist > 150 ? sp : dist < 95 ? -sp * 0.6f : 0;
            wx = dx * want + ox * e->orbit_dir * sp * 0.8f; wy = dy * want + oy * e->orbit_dir * sp * 0.8f; rate = 0.9f; break;
        }
        default: wx = dx * sp; wy = dy * sp; break;
        }
        if (!p->alive) { wx = 0; wy = -12; rate = 0.4f; }
        float k = fminf(1.f, dt * rate);
        e->vx += (wx - e->vx) * k;
        e->vy += (wy - e->vy) * k;
        if (e->slow_t > 0) {
            float v = lenf(e->vx, e->vy), lim = e->speed * 0.45f;
            if (v > lim) { e->vx *= lim / v; e->vy *= lim / v; }
        }
    }
move:
    e->x += e->vx * dt;
    e->y += e->vy * dt;
    if (e->vx * e->vx + e->vy * e->vy > 64.f) e->facing = lerp_angle(e->facing, atan2f(e->vy, e->vx), fminf(1.f, dt * 5.f));
    else if (p->alive) e->facing = lerp_angle(e->facing, atan2f(p->y - e->y, p->x - e->x), fminf(1.f, dt * 2.f));
    if (e->x < -18) e->x = 498; else if (e->x > 498) e->x = -18;
    if (e->y < -18) e->y = 288; else if (e->y > 288) e->y = -18;
}

/* ---- drops ------------------------------------------------------------------ */
static void spawn_pickup(apo_state *s, int kind, float x, float y, float speed_lo, float speed_hi)
{
    for (int i = 0; i < MAX_PICKUPS; i++)
        if (!s->pickups[i].alive) {
            apo_pickup *k = &s->pickups[i];
            float a = apo_frand(s, 0, TAU_F), v = apo_frand(s, speed_lo, speed_hi);
            memset(k, 0, sizeof *k);
            k->alive = 1; k->kind = (int16_t)kind; k->x = x; k->y = y; k->vx = cosf(a) * v; k->vy = sinf(a) * v;
            k->spin = apo_frand(s, 0, TAU_F);
            return;
        }
}

static int hull_hurt(apo_state *s) { return s->p.hull < s->p.hull_max * 0.5f; }

static void maybe_drop(apo_state *s, apo_enemy *e)
{
    int kind = PK_NANITE;
    if (!e->hits_on_player || apo_frand(s, 0, 1) >= NANITE_HIT_CHANCE) {
        if (apo_frand(s, 0, 1) > (hull_hurt(s) ? DROP_CHANCE_HURT : DROP_CHANCE)) goto extras;
        float roll = apo_frand(s, 0, 1), nan = hull_hurt(s) ? NANITE_SHARE_HURT : NANITE_SHARE;
        kind = roll < nan ? PK_NANITE : roll < nan + SHIELD_SHARE ? PK_SHIELD : PK_ENERGY;
    }
    spawn_pickup(s, kind, e->x, e->y, 16, 44);
extras:
    /* One more repair per extra hit it landed, as far as the field has room. */
    for (int k = 0; k < imax(0, e->hits_on_player - 1); k++) spawn_pickup(s, PK_NANITE, e->x, e->y, 16, 44);
    if (e->big) {
        if (apo_frand(s, 0, 1) < GOLD_CHANCE) spawn_pickup(s, PK_GOLD, e->x, e->y, 14, 34);
        if (apo_frand(s, 0, 1) < WARD_CHANCE) spawn_pickup(s, PK_WARD, e->x, e->y, 8, 22);
        maybe_special_drops(s, e);
    }
    /* From echelon 4, a ship running on empty is propped up with energy. */
    apo_player *p = &s->p;
    float ratio = clampf(p->energy / fmaxf(p->energy_max, 1), 0, 1);
    if (p->echelon >= 4 && ratio < 0.25f) {
        float chance = 0.5f + 0.5f * (1.f - ratio / 0.25f);
        if (apo_frand(s, 0, 1) < chance) {
            int most = imax(1, (int)lroundf(1.f + 4.f * (1.f - ratio / 0.25f)));
            int n = irand(s, 1, most);
            for (int k = 0; k < n; k++) spawn_pickup(s, PK_ENERGY, e->x, e->y, 16, 40);
        }
    }
    /* A nearly dead pilot still killing fast can shake loose a super nanite. */
    int recent = 0;
    for (int k = 0; k < 16; k++) recent += s->kill_times[k] > 0 && s->elapsed - s->kill_times[k] <= 5.f;
    if (p->hull < p->hull_max * 0.15f && recent > 5 && apo_frand(s, 0, 1) < 0.25f) {
        spawn_pickup(s, PK_SUPER, e->x, e->y, 12, 30);
        sfx(s, SFX_SHIELD, 1.25f);
    }
}

static void collect(apo_state *s, apo_pickup *k)
{
    apo_player *p = &s->p;
    /* Pickup.gd score_value: a small bonus per drop; a coin pays its own. */
    static const int score_of[PK_COUNT] = {5, 8, 12, 25, 30, 0, 20, 20, 20, 20};
    switch (k->kind) {
    case PK_SPIKE:
        gain_special(s, SP_SPIKE);
        sfx(s, SFX_SP_PICKUP, 0.9f);
        sfx(s, SFX_LINK_ON, 0.82f);
        break;
    case PK_LIGHTNING: case PK_HOMER: case PK_FATMAN:
        gain_special(s, special_kind_of(k->kind));
        sfx(s, SFX_SP_PICKUP, k->kind == PK_LIGHTNING ? 1.3f : k->kind == PK_HOMER ? 0.7f : 0.62f);
        break;
    case PK_NANITE: p->hull = fminf(p->hull_max, p->hull + 16.f); sfx(s, SFX_PICKUP, 0.86f); break;
    case PK_SHIELD: p->overshield = fminf(OVERSHIELD_MAX, p->overshield + 22.f); p->shield_broken = 0; sfx(s, SFX_PICKUP, 1.24f); break;
    case PK_SUPER: p->hull = p->hull_max; sfx(s, SFX_SHIELD, 1.05f); sfx(s, SFX_PICKUP, 0.72f); break;
    case PK_WARD: p->overshield = OVERSHIELD_MAX; p->shield_broken = 0; sfx(s, SFX_SHIELD, 0.92f); sfx(s, SFX_PICKUP, 0.78f); break;
    case PK_GOLD:
        p->coins++;
        p->score += (int)(GOLD_VALUE * ech_score_mult(p->echelon));
        sfx(s, SFX_COIN, 1.f);
        break;
    default: p->energy = fminf(p->energy_max, p->energy + p->energy_max * 0.25f); sfx(s, SFX_PICKUP, 1.f); break;
    }
    p->score += score_of[k->kind];
    static const rgb8 cols[PK_COUNT] = {{120, 230, 255}, {255, 70, 70}, {170, 130, 255}, {255, 90, 90}, {190, 120, 255}, {255, 220, 100},
                                        {140, 230, 255}, {158, 255, 107}, {255, 184, 61}, {158, 255, 219}};
    sim_burst(s, k->x, k->y, c8(cols[k->kind]), 6, 60, 0.3f, 1);
}

static void step_pickups(apo_state *s)
{
    apo_player *p = &s->p;
    float dt = APO_DT;
    for (int i = 0; i < MAX_PICKUPS; i++) {
        apo_pickup *k = &s->pickups[i];
        if (!k->alive) continue;
        k->age += dt;
        k->spin += dt * 2.f;
        float dx = p->x - k->x, dy = p->y - k->y, d = lenf(dx, dy);
        /* A crate's drop flies its fan out before the ship's pull takes it. */
        if (k->scatter > 0) k->scatter = fmaxf(0, k->scatter - dt);
        if (p->alive && k->scatter <= 0 && (d < PULL_RADIUS || k->vacuum)) {
            float pull = k->vacuum ? 320.f : 180.f + 260.f * (1.f - d / PULL_RADIUS);
            k->vx += dx / fmaxf(d, 1) * pull * dt * 4.f;
            k->vy += dy / fmaxf(d, 1) * pull * dt * 4.f;
            float v = lenf(k->vx, k->vy), lim = pull + lenf(p->vx, p->vy);
            if (v > lim) { k->vx *= lim / v; k->vy *= lim / v; }
        } else {
            float damp = expf(-1.8f * dt);
            k->vx *= damp; k->vy *= damp;
        }
        k->x += k->vx * dt; k->y += k->vy * dt;
        if (p->alive && d < 6.f + 4.f * player_scale(p)) { collect(s, k); k->alive = 0; continue; }
        if (!k->vacuum && k->age > 14.f) k->alive = 0;
    }
}

/* ---- kills and the climb ------------------------------------------------------ */
static void begin_warp(apo_state *s)
{
    clear_hostiles(s);
    memset(s->hijacks, 0, sizeof s->hijacks);   /* a turncoat belongs to its rung */
    s->warp_t = WARP_FRAMES;
    clear_hazards(s, 2.4f);   /* the next locale brings its own */
    for (int i = 0; i < MAX_EBULLETS; i++) s->eshots[i].alive = 0;
    for (int i = 0; i < MAX_EBEAMS; i++) s->ebeams[i].alive = 0;
}

/* A splitter's children: the swarm's, whoever broke the parent. */
static void split_children(apo_state *s, apo_enemy *e)
{
    apo_player *p = &s->p;
    if (e->split_into > 0) {
        apo_enemy parent = *e;
        int room = enemy_cap_at(p->echelon) - enemy_count(s) + 1;
        for (int k = 0; k < imin(parent.split_into, room); k++) {
            int slot = free_enemy(s);
            if (slot < 0) break;
            apo_enemy *c2 = &s->enemies[slot];
            configure_enemy(s, c2, EK_DRIFTER, parent.x + apo_frand(s, -5, 5), parent.y + apo_frand(s, -5, 5), p->echelon);
            c2->radius = fmaxf(3.5f, parent.radius * 0.55f);
            c2->max_hp = c2->hp = fmaxf(4.f, parent.max_hp * 0.28f);
            c2->speed *= 1.4f;
            c2->score = (int16_t)imax(5, parent.score / 4);
            c2->weapon = p->echelon >= 14 ? EW_FAN3 : EW_BOLT;
            c2->cadence = 1.2f;
            c2->hue = parent.hue;
        }
    }
}

static void kill_enemy(apo_state *s, int i)
{
    apo_enemy *e = &s->enemies[i];
    apo_player *p = &s->p;
    if (!e->alive) return;
    e->alive = 0;
    p->kills++;
    s->kills_popped = 12;
    p->score += (int)((float)e->score * ech_score_mult(p->echelon));
    s->aggression = fminf(1.f, p->kills / 700.f);
    s->kill_times[s->kill_head] = s->elapsed;
    s->kill_head = (s->kill_head + 1) % 16;
    uint16_t c = hsv565(e->hue, 0.5f, 1.f);
    sim_burst(s, e->x, e->y, c, e->big ? 24 : 8, e->big ? 120.f : 70.f, e->big ? 0.6f : 0.35f, e->big ? 2 : 1);
    if (e->big) blast_ring(s, e->x, e->y, e->radius * 2.4f, hsv565(e->hue, 0.55f, 1.f), 0.6f);
    sfx(s, e->big ? SFX_EXPLODE_BIG : SFX_EXPLODE, apo_frand(s, 0.85f, 1.1f));
    s->shake = fmaxf(s->shake, e->big ? 1.8f : 0.35f);
    maybe_drop(s, e);
    split_children(s, e);
    midpoint_crates(s);
    int ne = ech_for_kills(p->kills);
    if (ne != p->echelon) {
        /* The merchant visits after completing these rungs, not on entering them. */
        if (merchant_rung(p->echelon) && !s->attract) {
            s->m_pending = 1;
            s->m_rung = p->echelon;
        }
        player_apply_echelon(s, ne);
        visitor_rung(s);
        s->flash = 1.f;
        s->shake = fmaxf(s->shake, 3.f);
        s->banner_t = 180;
        sim_burst(s, p->x, p->y, gsg_rgb(178, 255, 242), 18, 70, 0.7f, 2);
        sfx(s, SFX_ECHELON, 1.f);
        for (int k = 0; k < MAX_PICKUPS; k++) s->pickups[k].vacuum = 1;
        begin_warp(s);
    }
    /* A miner is a bomb with a drill on it: coming apart, it takes the ships
     * around it too. */
    if (e->kind == EK_MINER) mine_blast(s, e->x, e->y, e->radius * MINE_BLAST_SCALE, e->bullet_dmg, gsg_rgb(255, 82, 66), -1);
}

static void hit_enemy(apo_state *s, int i, float dmg, uint16_t c, int fx)
{
    apo_enemy *e = &s->enemies[i];
    if (!e->alive) return;
    e->hp -= dmg;
    e->flash = 1.f;
    if (fx) {
        float dx = e->x - s->p.x, dy = e->y - s->p.y, d = fmaxf(1.f, lenf(dx, dy));
        e->vx += dx / d * 6.f; e->vy += dy / d * 6.f;
        sim_burst(s, e->x, e->y, c, 3, 55, 0.25f, 1);
    }
    if (e->hp <= 0) kill_enemy(s, i);
    else if (fx) sfx(s, SFX_HIT, apo_frand(s, 0.9f, 1.15f));
}

static void area_blast(apo_state *s, float x, float y, float r, float dmg, uint16_t c)
{
    blast_ring(s, x, y, r, c, 0.45f);
    sim_burst(s, x, y, c, 14, r * 2.5f, 0.4f, 2);
    sfx(s, SFX_EXPLODE, 0.8f);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (e->alive && lenf(e->x - x, e->y - y) <= r + e->radius) hit_enemy(s, i, dmg, c, 0);
    }
}

/* ---- the ship takes a hit ------------------------------------------------------ */
static void die_or_rebirth(apo_state *s)
{
    apo_player *p = &s->p;
    int tier = player_tier(p->ship_level);
    sim_burst(s, p->x, p->y, gsg_rgb(255, 210, 140), 40, 160, 1.0f, 2);
    blast_ring(s, p->x, p->y, 40, gsg_rgb(255, 230, 180), 1.1f);
    s->shake = fmaxf(s->shake, 5.f);
    if (tier > 0) {
        /* The hulls nest: the destroyed ship releases the intact hull inside it. */
        p->shells_lost++;
        p->lost_hull_this_echelon = 1;
        p->ship_level = tier * 3 - 1;
        p->rebirth_debt = imax(0, p->echelon - p->ship_level);
        p->hull_max = p->hull = ech_hull_max(p->ship_level);
        p->energy_max = p->energy = ech_energy_max(p->ship_level);
        p->overshield = OVERSHIELD_MAX;
        p->shield_active = 0; p->shield_broken = 0;
        p->charge = 0; p->charge_slot = -1;
        p->vx = p->vy = 0;
        p->alive = 1;
        p->invuln = REBIRTH_INVULN;
        clamp_weapons(p);
        for (int i = 0; i < MAX_ENEMIES; i++) {
            apo_enemy *e = &s->enemies[i];
            if (e->alive && lenf(e->x - p->x, e->y - p->y) < REBIRTH_CLEAR) kill_enemy(s, i);
        }
        for (int i = 0; i < MAX_EBULLETS; i++)
            if (s->eshots[i].alive && lenf(s->eshots[i].x - p->x, s->eshots[i].y - p->y) < REBIRTH_CLEAR) s->eshots[i].alive = 0;
        sfx(s, SFX_REBIRTH, 1.f);
        s->banner_t = 120;
        return;
    }
    p->shells_lost++;
    p->alive = 0;
    sfx(s, SFX_DIE, 1.f);
}

static void damage_player(apo_state *s, float amount, float fx, float fy)
{
    apo_player *p = &s->p;
    if (!p->alive || p->invuln > 0 || s->warp_t > 0 || p->nuke_guard > 0) return;
    p->hit_flash = 0.35f;
    p->led_flash = LED_FLASH_S;   /* any hit, soaked or not: lights sweep and blink */
    {   /* Screen direction toward the source; the device's lights are fixed on
         * its case, so the wave ignores the ship's heading. */
        float hx = fx - p->x, hy = fy - p->y, hl = sqrtf(hx * hx + hy * hy);
        p->led_dx = hl > 2.f ? hx / hl : 0.f;
        p->led_dy = hl > 2.f ? hy / hl : 0.f;
    }
    p->led_seed = hash32((uint32_t)(s->elapsed * 60.f + 0.5f) * 2654435761u ^ (uint32_t)(amount * 64.f));
    float a = atan2f(fy - p->y, fx - p->x);
    int slot = 0;
    for (int i = 0; i < 4; i++) if (p->shield_marks[i][1] < p->shield_marks[slot][1]) slot = i;
    if (p->overshield > 0) {
        float ab = fminf(p->overshield, amount);
        p->overshield -= ab; amount -= ab;
        p->shield_marks[slot][0] = a; p->shield_marks[slot][1] = 0.42f;
        if (amount <= 0.05f) return;
    }
    if (p->shield_active && p->energy > 0) {
        /* Strength S scales what the shield blocks, and the energy each hit
         * costs follows what it blocked: at S = 1 it is the full shield. */
        float ab = amount * ech_shield_soak(p->ship_level), cost = ab * 1.25f;
        if (cost > p->energy) { ab *= p->energy / fmaxf(cost, 0.001f); cost = p->energy; }
        p->energy = fmaxf(0, p->energy - cost);
        amount -= ab;
        p->shield_marks[slot][0] = a; p->shield_marks[slot][1] = 0.42f;
        if (p->energy <= 0) { p->shield_active = 0; p->shield_broken = 0.5f; }
    }
    if (amount <= 0.05f) return;
    amount *= 1.f - ech_armor(p->ship_level);
    p->hull -= amount;
    sfx(s, SFX_HURT, 1.f);
    s->shake = fmaxf(s->shake, 1.2f);
    if (p->hull <= 0) { p->hull = 0; die_or_rebirth(s); }
}

/* ---- projectiles ------------------------------------------------------------------- */
static int step_shot_motion(apo_state *s, apo_shot *b, int hostile)
{
    float dt = APO_DT;
    b->life -= dt;
    if (b->life <= 0) return 0;
    if (b->homing > 0) {
        float tx, ty;
        int ok = 0;
        if (hostile) { tx = s->p.x; ty = s->p.y; ok = s->p.alive; }
        else if (b->mark > 0 && s->enemies[b->mark - 1].alive) {
            /* A Giant Homer missile chases the hull it was handed. */
            tx = s->enemies[b->mark - 1].x; ty = s->enemies[b->mark - 1].y; ok = 1;
        } else {
            int t = nearest_enemy(s, b->x, b->y, b->board ? 420.f : 240.f);
            if (t >= 0) { tx = s->enemies[t].x; ty = s->enemies[t].y; ok = 1; }
        }
        if (ok) {
            float sp = lenf(b->vx, b->vy), cur = atan2f(b->vy, b->vx), want = atan2f(ty - b->y, tx - b->x);
            float d = wrapf(want - cur), lim = b->homing * dt;
            cur += clampf(d, -lim, lim);
            b->vx = cosf(cur) * sp; b->vy = sinf(cur) * sp;
        }
    }
    if (b->grow > 0) b->radius += b->grow * dt;
    if (b->kind == WK_FLAME) { b->vx *= expf(-2.5f * dt); b->vy *= expf(-2.5f * dt); }
    b->x += b->vx * dt;
    b->y += b->vy * dt;
    if (b->kind == WK_MISSILE && ((apo_rand(s) & 3) == 0))
        part(s, b->x, b->y, -b->vx * 0.1f, -b->vy * 0.1f, 0.25f, gsg_rgb(255, 190, 110), 1, 1);
    return b->x > -30 && b->x < W + 30 && b->y > -30 && b->y < H + 30;
}

static void detonate(apo_state *s, apo_shot *b)
{
    if (b->blast > 0) area_blast(s, b->x, b->y, b->blast, b->blast_dmg > 0 ? b->blast_dmg : b->dmg, b->color);
    b->alive = 0;
}

/* ---- lightning --------------------------------------------------------------------- */
static apo_bolt *new_bolt(apo_state *s)
{
    int best = 0;
    for (int i = 0; i < MAX_BOLTS; i++) {
        if (!s->bolts[i].alive) { best = i; break; }
        if (s->bolts[i].t > s->bolts[best].t) best = i;
    }
    apo_bolt *b = &s->bolts[best];
    memset(b, 0, sizeof *b);
    b->alive = 1;
    b->phase = apo_frand(s, 0, TAU_F);
    b->seed = apo_rand(s);
    return b;
}

/* The strike and its chain. The alien nearest the landing point within the
 * splash takes the full bolt; the arc then leaps to the nearest alien it has
 * not touched within CHAIN_RANGE, losing 28% of its bite per hop. A storm bolt
 * also hurts a ship standing in the splash; the pilot's own discharge never. */
static void strike_bolt(apo_state *s, apo_bolt *l, int hurt_ship)
{
    apo_player *p = &s->p;
    l->struck = 1;
    l->nlinks = 1;
    l->lx[0] = l->x; l->ly[0] = l->y;
    sfx(s, hurt_ship ? SFX_THUNDER : SFX_THUNDER_SOFT, apo_frand(s, 0.92f, 1.1f));
    s->flash = fmaxf(s->flash, hurt_ship ? 0.4f : 0.16f);
    s->shake = fmaxf(s->shake, hurt_ship ? 2.0f : 0.9f);
    int touched[BOLT_LINKS], nt = 0;
    int primary = -1;
    float best = BOLT_SPLASH;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float d = lenf(e->x - l->x, e->y - l->y);
        if (d <= e->radius + BOLT_SPLASH && d < best) { best = d; primary = i; }
    }
    float lx = l->x, ly = l->y;
    if (primary >= 0) {
        apo_enemy *e = &s->enemies[primary];
        touched[nt++] = primary;
        lx = e->x; ly = e->y;
        l->lx[l->nlinks] = lx; l->ly[l->nlinks] = ly; l->nlinks++;
        hit_enemy(s, primary, l->dmg, gsg_rgb(191, 224, 255), 1);
    }
    if (hurt_ship && p->alive && lenf(l->x - p->x, l->y - p->y) <= BOLT_SPLASH + 6.f)
        damage_player(s, l->dmg * 0.75f, l->x, l->y);
    float dmg = l->dmg;
    for (int hop = 0; hop < BOLT_CHAIN_MAX; hop++) {
        int nxt = -1;
        float nd = BOLT_CHAIN_RANGE;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            apo_enemy *e = &s->enemies[i];
            if (!e->alive) continue;
            int seen = 0;
            for (int k = 0; k < nt; k++) seen |= touched[k] == i;
            if (seen) continue;
            float d = lenf(e->x - lx, e->y - ly);
            if (d <= nd) { nd = d; nxt = i; }
        }
        if (nxt < 0) break;
        dmg *= BOLT_CHAIN_FALLOFF;
        apo_enemy *e = &s->enemies[nxt];
        touched[nt++] = nxt;
        lx = e->x; ly = e->y;
        if (l->nlinks < BOLT_LINKS) { l->lx[l->nlinks] = lx; l->ly[l->nlinks] = ly; l->nlinks++; }
        sim_burst(s, lx, ly, gsg_rgb(209, 235, 255), 4, 50, 0.24f, 1);
        hit_enemy(s, nxt, dmg, gsg_rgb(204, 235, 255), 1);
    }
    sim_burst(s, l->x, l->y, gsg_rgb(217, 242, 255), 8, 66, 0.3f, 2);
}

/* A storm strike marks a point near an alien (70%) or the ship, warns for
 * BOLT_TELEGRAPH seconds, then lands. */
void spawn_storm_bolt(apo_state *s)
{
    apo_player *p = &s->p;
    float x = p->x, y = p->y;
    int live[MAX_ENEMIES], n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) if (s->enemies[i].alive) live[n++] = i;
    if (n > 0 && apo_frand(s, 0, 1) < 0.7f) {
        apo_enemy *e = &s->enemies[live[apo_rand(s) % (uint32_t)n]];
        x = e->x; y = e->y;
    }
    x += apo_frand(s, -26, 26);
    y += apo_frand(s, -26, 26);
    apo_bolt *b = new_bolt(s);
    b->x = x; b->y = y;
    b->dmg = 11.f + p->echelon * 0.7f;
}

/* Electric Railgun discharge: a short bolt from 18 px above the hull it just
 * crossed, landing at once and running the same chain. */
#ifdef APO_TRACE
static int g_rail_zaps;
#endif
static void rail_zap(apo_state *s, float x, float y, float dmg)
{
#ifdef APO_TRACE
    g_rail_zaps++;
#endif
    apo_bolt *b = new_bolt(s);
    b->x = x; b->y = y;
    b->dmg = fmaxf(dmg, 12.f);
    b->rail = 1;
    b->t = BOLT_TELEGRAPH;
    strike_bolt(s, b, 0);
}

int bolt_count(const apo_state *s, int rail)
{
    int n = 0;
    for (int i = 0; i < MAX_BOLTS; i++) n += s->bolts[i].alive && s->bolts[i].rail == rail;
    return n;
}

static void step_bolts(apo_state *s)
{
    for (int i = 0; i < MAX_BOLTS; i++) {
        apo_bolt *b = &s->bolts[i];
        if (!b->alive) continue;
        b->t += APO_DT;
        if (!b->struck && b->t >= BOLT_TELEGRAPH) strike_bolt(s, b, 1);
        if (b->t >= BOLT_TELEGRAPH + BOLT_STRIKE) b->alive = 0;
    }
}

#include "hazards.c"
#include "specials.c"

static void step_pshots(apo_state *s)
{
    for (int i = 0; i < MAX_PBULLETS; i++) {
        apo_shot *b = &s->pshots[i];
        if (!b->alive) continue;
        if (b->fuse > 0) {
            b->fuse -= APO_DT;
            if (b->fuse <= 0) { detonate(s, b); continue; }
        }
        if (!step_shot_motion(s, b, 0)) {
            if (b->blast > 0 && b->life <= 0) detonate(s, b);
            else b->alive = 0;
            continue;
        }
        /* Player fire cancels missiles the swarm launched at it. */
        for (int k = 0; k < MAX_EBULLETS; k++) {
            apo_shot *m = &s->eshots[k];
            if (m->alive && m->kind == WK_MISSILE && lenf(m->x - b->x, m->y - b->y) < m->radius + b->radius + 1) {
                m->alive = 0;
                sim_burst(s, m->x, m->y, m->color, 4, 40, 0.2f, 1);
                if (!b->pierce && !b->through) { b->alive = 0; break; }
            }
        }
        if (!b->alive) continue;
        /* Hazards take a shot before the swarm does: a rock in the way is a
         * rock in the way. */
        if (hit_crate(s, b) || hit_hazard(s, b, 0)) { b->alive = 0; continue; }
        for (int j = 0; j < MAX_ENEMIES; j++) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || j == b->last_hit) continue;
            float dx = e->x - b->x, dy = e->y - b->y;
            if (dx * dx + dy * dy > (e->radius + b->radius) * (e->radius + b->radius)) continue;
            b->last_hit = (int16_t)j;
            /* A spike does no damage: it boards the hull. */
            if (b->board) { hijack(s, j); b->alive = 0; break; }
            if (b->freeze > 0) e->frozen = fmaxf(e->frozen, b->freeze);
            if (b->slow > 0) e->slow_t = fmaxf(e->slow_t, b->slow);
            if (b->stun > 0) e->stun = fmaxf(e->stun, apo_frand(s, 3.f, 5.f));
            if (b->dot_dps > 0) { e->dot_dps = fmaxf(e->dot_dps, b->dot_dps); e->dot_t = fmaxf(e->dot_t, b->dot_time); }
            if (b->push > 0 || b->yank > 0) {
                float d = fmaxf(1.f, lenf(dx, dy)), k = b->push > 0 ? b->push : -b->yank;
                float ux = b->push > 0 ? dx / d : (s->p.x - e->x), uy = b->push > 0 ? dy / d : (s->p.y - e->y);
                if (b->yank > 0) { float l = fmaxf(1.f, lenf(ux, uy)); ux /= l; uy /= l; k = b->yank; }
                e->vx = ux * k; e->vy = uy * k; e->push_t = 0.35f;
            }
            float hx = e->x, hy = e->y;
            hit_enemy(s, j, b->dmg, b->color, 1);
            if (b->through) {
                /* Electric Railgun: the round crosses every hull on its line.
                 * After each hit it may discharge: zap x hulls crossed so far
                 * (10% on the first, 20% on the second...). The round flies on. */
                b->struck++;
                if (b->zap > 0 && apo_frand(s, 0, 1) < b->zap * b->struck)
                    rail_zap(s, hx, hy, b->dmg * 0.75f);
            }
            if (b->blast > 0 && b->kind != WK_MISSILE) { detonate(s, b); break; }
            if (b->blast > 0) area_blast(s, b->x, b->y, b->blast, b->blast_dmg, b->color);
            if (b->bounce > 0) {
                b->bounce--;
                int t = -1; float bd = 130.f * 130.f;
                for (int q = 0; q < MAX_ENEMIES; q++) {
                    apo_enemy *o = &s->enemies[q];
                    if (!o->alive || q == j) continue;
                    float ex = o->x - b->x, ey = o->y - b->y;
                    if (ex * ex + ey * ey < bd) { bd = ex * ex + ey * ey; t = q; }
                }
                if (t >= 0) {
                    float sp = lenf(b->vx, b->vy), ex = s->enemies[t].x - b->x, ey = s->enemies[t].y - b->y, l = fmaxf(1, lenf(ex, ey));
                    b->vx = ex / l * sp; b->vy = ey / l * sp;
                    continue;
                }
            }
            if (b->through) continue;
            if (b->pierce > 0) { b->pierce--; continue; }
            b->alive = 0;
            break;
        }
        if (b->alive && (hit_mine(s, b) || hit_pirate(s, b))) b->alive = 0;
    }
}

static void step_eshots(apo_state *s)
{
    apo_player *p = &s->p;
    for (int i = 0; i < MAX_EBULLETS; i++) {
        apo_shot *b = &s->eshots[i];
        if (!b->alive) continue;
        if (b->returning) { if (!step_returning_round(s, b)) b->alive = 0; continue; }
        if (!step_shot_motion(s, b, 1)) { b->alive = 0; continue; }
        if (hit_hazard(s, b, 1) || hijack_hit(s, b)) { b->alive = 0; continue; }
        float hr = 4.f * player_scale(p) + b->radius;
        if (p->alive && lenf(b->x - p->x, b->y - p->y) < hr) {
            damage_player(s, b->dmg, b->x, b->y);
            sim_burst(s, b->x, b->y, b->color, 4, 50, 0.25f, 1);
            b->alive = 0;
        }
    }
    for (int i = 0; i < MAX_EBEAMS; i++) {
        apo_ebeam *b = &s->ebeams[i];
        if (!b->alive) continue;
        b->t += APO_DT;
        if (b->t >= EB_TELEGRAPH && !b->fired) {
            b->fired = 1;
            sfx(s, SFX_BEAM, 0.7f);
            float rx = p->x - b->x, ry = p->y - b->y, t = rx * b->dx + ry * b->dy;
            if (p->alive && t > 0 && t < b->len && fabsf(rx * b->dy - ry * b->dx) < 5.f + 3.f * player_scale(p))
                damage_player(s, b->dmg, p->x - b->dx * 4, p->y - b->dy * 4);
        }
        if (b->t >= EB_TELEGRAPH + EB_BURN) b->alive = 0;
    }
}

#include "hostiles.c"
#include "visitor.c"
#include "merchant.c"

static void collide_player(apo_state *s)
{
    apo_player *p = &s->p;
    if (!p->alive) return;
    float pr = 5.f * player_scale(p);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float dx = e->x - p->x, dy = e->y - p->y, d = lenf(dx, dy);
        if (d < e->radius + pr) {
            if (nose_contact(s, i)) continue;
            float dmg = e->bullet_dmg * (e->big ? 1.6f : 1.1f);
            e->hits_on_player++;
            damage_player(s, dmg, e->x, e->y);
            hit_enemy(s, i, 18.f + 4.f * p->ship_level, gsg_rgb(255, 255, 255), 1);
            if (e->alive) { e->vx = dx / fmaxf(d, 1) * 90; e->vy = dy / fmaxf(d, 1) * 90; e->push_t = 0.3f; }
            p->vx -= dx / fmaxf(d, 1) * 40; p->vy -= dy / fmaxf(d, 1) * 40;
        }
    }
}

/* ---- frame ------------------------------------------------------------------------- */
void sim_step(apo_state *s, const gsg_input *in, const gsg_host *host)
{
    (void)host;
    float dt = APO_DT;
    apo_player *p = &s->p;
    p->led_flash = fmaxf(0, p->led_flash - dt);
    verbs v;
    if (s->attract) autopilot(s, &v);
    else if (s->m_state) memset(&v, 0, sizeof v);
    else read_verbs(s, in, &v);
    s->elapsed += dt;
    s->shake = fmaxf(0, s->shake - dt * 8.f);
    s->flash = fmaxf(0, s->flash - dt * 2.f);
    if (s->banner_t > 0) s->banner_t--;
    if (s->kills_popped > 0) s->kills_popped--;
    /* The score readout flushes when score moves without a kill (pickups);
     * a kill is left to the kill count's own pop. */
    if (s->score_popped > 0) s->score_popped--;
    if (s->p.score > s->score_seen && s->p.kills == s->kills_seen) s->score_popped = 12;
    s->score_seen = s->p.score;
    s->kills_seen = s->p.kills;

    for (int i = 0; i < MAX_PARTS; i++) {
        apo_part *q = &s->parts[i];
        if (q->life <= 0) continue;
        q->life -= dt;
        q->x += q->vx * dt; q->y += q->vy * dt;
        float k = expf(-2.2f * dt);
        q->vx *= k; q->vy *= k;
    }
    for (int i = 0; i < MAX_BLASTS; i++)
        if (s->blasts[i].alive && (s->blasts[i].t += dt) >= s->blasts[i].max) s->blasts[i].alive = 0;

    /* A merchant visit holds the run: the ship waits while the shop is open. */
    if (s->m_state) { step_merchant(s, in); step_visitors(s); return; }

    if (s->warp_t > 0) {
        /* Hyperspace: the field is torn apart and the run drops into a new locale. */
        s->warp_t--;
        if (s->warp_t == 0 && s->m_pending) begin_merchant(s);
        if (s->warp_t == WARP_FRAMES / 2) {
            s->biome = p->echelon % APO_BIOME_COUNT;
            for (int i = 0; i < MAX_ENEMIES; i++)
                if (s->enemies[i].alive) {
                    s->enemies[i].alive = 0;
                    sim_burst(s, s->enemies[i].x, s->enemies[i].y, hsv565(s->enemies[i].hue, 0.5f, 1), 4, 90, 0.3f, 1);
                }
            for (int i = 0; i < MAX_PBULLETS; i++) s->pshots[i].alive = 0;
            s->spawn_timer = 1.0f;
        }
        p->beaming = p->coning = 0;
        step_player(s, &v);
        step_visitors(s);
        step_pickups(s);
        return;
    }

    p->beaming = 0;
    p->coning = 0;
    step_player(s, &v);
    if (p->alive) { fire_slot(s, 0, &v); fire_slot(s, 1, &v); }
    if (p->alive && v.sp_cycle) special_select(s);
    if (p->alive && v.sp_fire) special_fire(s);
    if (!p->beaming && !p->coning) p->cone_len = 0;
    director(s);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        step_enemy(s, e);
        if (e->hp <= 0) { kill_enemy(s, i); continue; }
        if (e->frozen > 0 || e->stun > 0) continue;
        e->fire_cd -= dt;
        if (e->brood_count > 0 && p->alive) {
            e->brood_cd -= dt;
            if (e->brood_cd <= 0) { e->brood_cd = e->brood_every; launch_brood(s, e); }
        }
        if (e->mine_every > 0 && p->alive && (e->mine_cd -= dt) <= 0) {
            e->mine_cd = e->mine_every;
            lay_mine(s, e->x, e->y);
        }
        float dx = e->x - p->x, dy = e->y - p->y;
        if (e->fire_cd <= 0 && p->alive && dx * dx + dy * dy < 240.f * 240.f) {
            enemy_fire(s, e);
            e->fire_cd = e->fire_rate * e->cadence * apo_frand(s, 0.75f, 1.3f);
        }
    }
    step_visitors(s);
    step_pshots(s);
    step_hazards(s);
    step_specials(s);
    step_bolts(s);
    step_eshots(s);
    step_mines(s);
    step_pirates(s);
    step_drill(s);
    collide_player(s);
    collide_hostiles(s);
    step_pickups(s);
#ifdef APO_TRACE
    /* Test builds only: full special charges at frame 60, so scripted runs
     * can cycle and fire each special. */
    if (in->frame == 60 && p->echelon != 5 && p->echelon != 15) { p->sp[SP_LIGHTNING] = 3; p->sp[SP_SPIKE] = 2; p->sp[SP_HOMER] = 2; p->sp[SP_FATMAN] = 10; }
    /* Merchant check: a practice run from echelon 5 gets 60 coins and its
     * next kill completes rung 5, which brings the merchant after the jump. */
    if (in->frame == 100 && (p->echelon == 5 || p->echelon == 15)) p->coins = 60;
    if (in->frame >= 120 && (p->echelon == 5 || p->echelon == 15) && p->kills < ech_threshold(p->echelon + 1) - 1) {
        for (int i = 0; i < MAX_ENEMIES; i++)
            if (s->enemies[i].alive) { p->kills = ech_threshold(p->echelon + 1) - 1; kill_enemy(s, i); break; }
    }
    {
        int ne = 0, ret = 0, mis = 0; float hp = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) if (s->enemies[i].alive) { ne++; hp += s->enemies[i].hp; }
        for (int i = 0; i < MAX_EBULLETS; i++) ret += s->eshots[i].alive && s->eshots[i].returning;
        for (int i = 0; i < MAX_PBULLETS; i++) mis += s->pshots[i].alive && s->pshots[i].mark > 0;
        host->log("SP f=%d sel=%d sp=%d/%d/%d/%d hj=%d hjhp=%.0f hjt=%.2f mblast=%d enemies=%d hp=%.0f kills=%d plz=%.2f/%d ret=%d marked=%d nuke=%.2f r=%.0f nk=%d guard=%.2f",
                  (int)in->frame, p->sp_sel, p->sp[0], p->sp[1], p->sp[2], p->sp[3], hijack_count(s),
                  s->hijacks[0].e.alive ? s->hijacks[0].e.hp : 0.f, s->hijacks[0].e.alive ? s->hijacks[0].t : 0.f,
                  s->mblasts[0].alive + s->mblasts[1].alive + s->mblasts[2].alive, ne, hp, p->kills, s->plz_t, s->plz_n, ret, mis,
                  s->nuke_t, s->nuke_t >= 0 ? nuke_radius(s) : 0.f, s->nuke_kills, p->nuke_guard);
    }
    /* Test builds only: ship position each frame 50-90, for strafe checks. */
    if (in->frame >= 50 && in->frame <= 1800 && in->frame % 2 == 0) { int ns = 0; for (int i = 0; i < MAX_PBULLETS; i++) ns += s->pshots[i].alive; host->log("POS f=%d x=%.1f y=%.1f shots=%d ang=%.2f hull=%.1f led=%.2f dir=%.2f,%.2f", (int)in->frame, p->x, p->y, ns, p->angle, p->hull, p->led_flash, p->led_dx, p->led_dy); }
    /* Test builds only: one sidewinder volley at frame 61, counted. */
    if (in->frame == 61) {
        int before = 0, after = 0;
        for (int i = 0; i < MAX_PBULLETS; i++) before += s->pshots[i].alive;
        fire_weapon(s, &APO_WEAPONS[10], 0, 0.f);
        for (int i = 0; i < MAX_PBULLETS; i++) after += s->pshots[i].alive;
        host->log("SW echelon=%d shots=%d per_side=%d pool=%d/%d", p->echelon, after - before, (after - before) / 2, after, MAX_PBULLETS);
    }
    /* Sidewinder load test (practice echelon 90 only): a volley every 20
     * frames (its 0.32 s cooldown) for 30 s; pool use logged each second. */
    if (p->echelon == 90 && in->frame > 61 && in->frame <= 1861) {
        static int peak;
        if (in->frame % 20 == 1) fire_weapon(s, &APO_WEAPONS[10], 0, 0.f);
        int n = 0;
        for (int i = 0; i < MAX_PBULLETS; i++) n += s->pshots[i].alive;
        if (n > peak) peak = n;
        if (in->frame % 60 == 0) host->log("SWLOAD live=%d peak=%d/%d enemies=%d", n, peak, MAX_PBULLETS, enemy_count(s));
    }
    /* Railgun range test (practice echelon 7): every second, up to ten hulls
     * are pinned in a column above the ship with 1e5 hp and one round is fired
     * up the column; after 20 frames the hulls crossed, discharges and damage
     * are logged. */
    if (p->echelon == 7 && in->frame >= 120) {
        static int line[10], nl; static float hp0[10]; static int z0;
        int ph = (int)(in->frame % 60);
        if (ph == 0) {
            nl = 0;
            for (int i = 0; i < MAX_ENEMIES && nl < 10; i++) if (s->enemies[i].alive) line[nl++] = i;
            for (int k = 0; k < nl; k++) { s->enemies[line[k]].hp = 1e5f; hp0[k] = 1e5f; }
            z0 = g_rail_zaps;
            p->angle = -PI_F * 0.5f;
        }
        if (ph <= 20) for (int k = 0; k < nl; k++) {
            apo_enemy *e = &s->enemies[line[k]];
            e->x = p->x; e->y = p->y - 30.f - 12.f * k; e->vx = e->vy = 0;
        }
        if (ph == 1) { p->angle = -PI_F * 0.5f; fire_weapon(s, &APO_WEAPONS[6], 0, 0.f); }
        if (ph == 20) {
            int crossed = 0; float dmg = 0;
            for (int k = 0; k < nl; k++) { apo_enemy *e = &s->enemies[line[k]]; if (e->alive) { float d = hp0[k] - e->hp; dmg += d; crossed += d >= 90.f; } }
            host->log("RAIL hulls=%d crossed=%d zaps=%d dmg=%.0f", nl, crossed, g_rail_zaps - z0, dmg);
        }
    }
    /* Test builds only: from echelon 13 the raider dwell is waived, and once
     * a second the minefield and the raiders are logged. */
    if (in->frame == 60 && p->echelon >= 13) s->rung_time = PIRATE_DWELL;
    /* Pickup sampler: a practice run from echelon 3 gets one of each drop in
     * a row across the field at frame 100, held still for a screenshot. */
    if (in->frame == 100 && p->echelon == 3)
        for (int k = 0; k < PK_COUNT; k++) {
            spawn_pickup(s, k, 60.f + k * 40.f, 200.f, 0, 0);
            for (int q = 0; q < MAX_PICKUPS; q++)
                if (s->pickups[q].alive && s->pickups[q].kind == k && s->pickups[q].x == 60.f + k * 40.f) { s->pickups[q].vx = s->pickups[q].vy = 0; s->pickups[q].scatter = 99.f; }
        }
    /* Midpoint crates: a practice run from echelon 8 is set one kill short of
     * the rung's halfway mark at frame 150. */
    if (in->frame == 150 && p->echelon == 8) {
        int lo = ech_threshold(8), hi = ech_threshold(9);
        p->kills = lo + (hi - lo + 1) / 2 - 1;
    }
    if (in->frame % 60 == 0) {
        int nm = 0, seek = 0, npr = 0, nrs = 0, loot = 0, mb = 0, nc = 0; float pirhp = 0;
        for (int i = 0; i < MAX_CRATES; i++) nc += s->crates[i].alive != 0;
        for (int i = 0; i < MAX_MINES; i++) if (s->mines[i].alive) { nm++; seek += s->mines[i].seeking; }
        for (int i = 0; i < MAX_PIRATES; i++) if (s->pirates[i].alive) { npr++; pirhp += s->pirates[i].hp; loot += s->pirates[i].nloot; }
        for (int i = 0; i < MAX_RSHOTS; i++) nrs += s->rshots[i].alive != 0;
        for (int i = 0; i < MAX_MBLASTS; i++) mb += s->mblasts[i].alive != 0;
        host->log("HZ f=%d ech=%d mines=%d seek=%d mblast=%d pirates=%d php=%.0f loot=%d rshots=%d hull=%.1f score=%d rung_t=%.1f crates=%d mid=%d prog=%.2f",
                  (int)in->frame, p->echelon, nm, seek, mb, npr, pirhp, loot, nrs, p->hull, p->score, s->rung_time, nc, s->mid_crate_rung, ech_progress(p->kills));
    }
    /* Test builds only: one fixed 40-point hit at frame 200, logged with
     * shield strength, so scripted runs compare what each strength blocks. */
    if (in->frame == 200 && p->alive) {
        float h0 = p->hull, e0 = p->energy, inv = p->invuln;
        p->invuln = 0; p->overshield = 0;
        damage_player(s, 40.f, p->x + 10.f, p->y);
        host->log("HIT S=%.2f active=%d soak=%.3f armor=%.3f hull %.2f->%.2f (-%.2f) nrg %.2f->%.2f (-%.2f)",
                  1.f, p->shield_active, ech_shield_soak(p->ship_level), ech_armor(p->ship_level),
                  h0, p->hull, h0 - p->hull, e0, p->energy, e0 - p->energy);
        p->invuln = inv;
    }
#endif
}

#undef W
#undef H
