/*
 * specials.c - area specials and the cargo crates that carry the fatman,
 * included by sim.c after hazards.c.
 *
 * Ported from Apolune 1K's World.gd: _fire_player_lightning (5235), the
 * Giant Homer (_fire_giant_homer 5292, _launch_homer_volley 5324,
 * _step_returning_round 6191), the fatman (_fire_fatman 5188, nuke_radius
 * 5360, _nuke_take 5390, _step_nuke 5436), drops (_maybe_lightning 4243,
 * _maybe_homer 4233) and crates (_step_crates 4946, _rupture_crate 5062,
 * _step_crate_bursts 5112, _spill_crate_drop 5462, Crate.gd). The original
 * spends a stick click on lightning, then a spike, then a homer, then a
 * fatman; this cart lets Select choose and Start fire.
 */
const char *const SPECIAL_NAME[SP_COUNT] = {"CHAIN LIGHTNING", "BOARDING SPIKE", "GIANT HOMER", "FATMAN"};
const int SPECIAL_MAX[SP_COUNT] = {3, 2, 2, 10};

#define LIGHTNING_DROP_CHANCE 0.10f
#define HOMER_DROP_CHANCE 0.08f
#define PLAYER_LIGHTNING_TIME 0.45f
#define HOMER_TURN 7.f
#define HOMER_LIFE 5.f
#define HOMER_VOLLEY_ROW 4          /* MISSILE */
#define MISSILE_SWARM_FAN 1.3f
#define NUKE_TIME 0.95f
#define NUKE_REACH 560.f
#define CRATE_FROM_ECHELON 5
#define CRATE_ARRIVE 0.80f
#define CRATE_SPILL 0.050f
#define CRATE_HOLD 0.55f
#define CRATE_FAN 1.22f
#define CRATE_SCATTER 0.38f
#define CRATE_BOMB_FROM_ECHELON 7
#define CRATE_BOMB_CHANCE 0.40f
#define CRATE_RADIUS 8.f
#define CRATE_MAX 5
#define CRATE_SPIKE_FROM_ECHELON 11
#define CRATE_SPIKE_CHANCE 0.25f
#define MIDPOINT_CRATE_FROM 8
#define SPIKE_RGB gsg_rgb(158, 255, 219)
#define HIJACK_TIME 14.f
#define HIJACK_SEEK 240.f
#define HIJACK_FIRE 0.85f
#define HIJACK_SHOT_DMG 8.f
#define HOMER_RGB gsg_rgb(158, 255, 107)

static int special_kind_of(int pk)
{
    return pk == PK_LIGHTNING ? SP_LIGHTNING : pk == PK_SPIKE ? SP_SPIKE : pk == PK_HOMER ? SP_HOMER : pk == PK_FATMAN ? SP_FATMAN : -1;
}

/* A special picked up: kept until spent, up to the magazine's cap. With
 * nothing carried before, the new one is also what Start fires. */
static void gain_special(apo_state *s, int sp)
{
    apo_player *p = &s->p;
    int had = 0;
    for (int k = 0; k < SP_COUNT; k++) had += p->sp[k];
    p->sp[sp] = imin(SPECIAL_MAX[sp], p->sp[sp] + 1);
    if (!had || p->sp[p->sp_sel] <= 0) p->sp_sel = sp;
    p->sp_note_t = 1.6f;
}

/* Rare drops from heavy hulls: their own rolls, so a kill may leave either. */
static void maybe_special_drops(apo_state *s, apo_enemy *e)
{
    apo_player *p = &s->p;
    if (!e->big) return;
    if (p->sp[SP_LIGHTNING] < SPECIAL_MAX[SP_LIGHTNING] && apo_frand(s, 0, 1) < LIGHTNING_DROP_CHANCE)
        spawn_pickup(s, PK_LIGHTNING, e->x, e->y, 12, 30);
    if (p->sp[SP_HOMER] < SPECIAL_MAX[SP_HOMER] && apo_frand(s, 0, 1) < HOMER_DROP_CHANCE)
        spawn_pickup(s, PK_HOMER, e->x, e->y, 12, 30);
}

/* ---- chain lightning ------------------------------------------------------------- */
/* Every alien and mouth on the field takes one hit, in order of distance from
 * the ship, and the arc runs from each to the next. An empty field keeps the
 * charge. */
static int fire_player_lightning(apo_state *s)
{
    apo_player *p = &s->p;
    typedef struct { float d; int16_t kind, idx; } zap_target;
    zap_target t[MAX_ENEMIES + MAX_NIBBLERS];
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s->enemies[i].alive) t[n].d = lenf(s->enemies[i].x - p->x, s->enemies[i].y - p->y), t[n].kind = 0, t[n].idx = (int16_t)i, n++;
    for (int i = 0; i < MAX_NIBBLERS; i++)
        if (s->nibblers[i].alive) t[n].d = lenf(s->nibblers[i].x - p->x, s->nibblers[i].y - p->y), t[n].kind = 1, t[n].idx = (int16_t)i, n++;
    if (!n) return 0;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0 && t[j].d < t[j - 1].d; j--) { zap_target tmp = t[j]; t[j] = t[j - 1]; t[j - 1] = tmp; }
    p->sp[SP_LIGHTNING]--;
    s->plz_t = PLAYER_LIGHTNING_TIME;
    s->plz_seed = apo_rand(s);
    s->plz_n = 0;
    s->plz[s->plz_n][0] = p->x; s->plz[s->plz_n][1] = p->y; s->plz_n++;
    float dmg = 24.f + 2.f * p->echelon;
    for (int k = 0; k < n; k++) {
        float x, y;
        if (t[k].kind == 0) {
            apo_enemy *e = &s->enemies[t[k].idx];
            if (!e->alive) continue;
            x = e->x; y = e->y;
            hit_enemy(s, t[k].idx, dmg, gsg_rgb(166, 230, 255), 1);
        } else {
            apo_nibbler *nb = &s->nibblers[t[k].idx];
            if (!nb->alive) continue;
            x = nb->x; y = nb->y;
            nib_hurt(nb);
            nb->hp -= 1.f;
            if (nb->hp <= 0) {
                sim_burst(s, x, y, NIB_BLOOD, 8, 54, 0.32f, 1);
                p->score += 6;
                nb->alive = 0;
            }
        }
        if (s->plz_n < PLZ_MAX) { s->plz[s->plz_n][0] = x; s->plz[s->plz_n][1] = y; s->plz_n++; }
    }
    sfx(s, SFX_THUNDER, 1.15f);
    s->flash = fmaxf(s->flash, 0.28f);
    s->shake = fmaxf(s->shake, 1.5f);
    return 1;
}

/* ---- boarding spike (World.gd 3487-3614) ------------------------------------------ */
/* A device, not a gun: it leaves for the nearest hull within 320 px, steering
 * onto whatever is closest, and does no damage. With nothing in reach the
 * charge is kept. */
static int fire_ai_spike(apo_state *s)
{
    apo_player *p = &s->p;
    if (nearest_enemy(s, p->x, p->y, 320.f) < 0) return 0;
    apo_shot *b = new_pshot(s);
    if (!b) return 0;
    p->sp[SP_SPIKE]--;
    float fx = cosf(p->angle), fy = sinf(p->angle), sc = player_scale(p);
    b->x = p->x + fx * 8.f * sc; b->y = p->y + fy * 8.f * sc;
    b->vx = fx * 190.f; b->vy = fy * 190.f;
    b->dmg = 0;
    b->kind = WK_BOLT;
    b->color = SPIKE_RGB;
    b->life = b->max_life = 4.f;
    b->radius = 2.4f;
    b->homing = 6.f;
    b->board = 1;
    sim_burst(s, b->x, b->y, gsg_rgb(148, 255, 214), 4, 34, 0.22f, 1);
    sfx(s, SFX_SHOT_ALT, 0.62f);
    return 1;
}

/* The spike boards a hull and turns it round. It leaves the swarm's roll, so
 * the ship's own guns cannot hit it, and its wounds and clock are kept here. */
static void hijack(apo_state *s, int i)
{
    apo_enemy *e = &s->enemies[i];
    if (!e->alive) return;
    apo_hijack *h = NULL;
    for (int k = 0; k < MAX_HIJACKS; k++) if (!s->hijacks[k].e.alive) { h = &s->hijacks[k]; break; }
    if (!h) {   /* every slot taken: the oldest burns out first */
        h = &s->hijacks[0];
        for (int k = 1; k < MAX_HIJACKS; k++) if (s->hijacks[k].t < h->t) h = &s->hijacks[k];
    }
    sim_burst(s, e->x, e->y, gsg_rgb(153, 255, 219), 16, 100, 0.5f, 2);
    sim_burst(s, e->x, e->y, gsg_rgb(230, 255, 242), 8, 46, 0.3f, 1);
    sfx(s, SFX_LINK_ON, 0.78f);
    s->shake = fmaxf(s->shake, 1.2f);
    h->e = *e;
    h->e.dot_dps = h->e.dot_t = h->e.heat = 0;
    h->e.frozen = h->e.stun = h->e.slow_t = h->e.push_t = 0;
    h->e.hp = h->e.max_hp = fmaxf(e->max_hp * 0.6f, 12.f);
    h->e.fire_cd = 0.4f;
    h->t = HIJACK_TIME;
    e->alive = 0;
}

/* A captured hull leaving the fight. Burnt out, its spike goes off as a
 * charge among the swarm it was taken from; shot down, it just breaks. */
static void hijack_lost(apo_state *s, apo_hijack *h, int warhead)
{
    apo_enemy *e = &h->e;
    sim_burst(s, e->x, e->y, SPIKE_RGB, 12, 90, 0.45f, 2);
    sim_burst(s, e->x, e->y, hsv565(e->hue, 0.5f, 1.f), 8, 60, 0.4f, 1);
    sfx(s, SFX_EXPLODE, 1.1f);
    e->alive = 0;
    if (warhead) mine_blast(s, e->x, e->y, 34.f, 18.f + s->p.echelon, gsg_rgb(153, 255, 219), -1);
}

/* It flies itself: steers at the nearest alien within 240 px and shoots it. */
static void step_hijacks(apo_state *s)
{
    float dt = APO_DT;
    for (int k = 0; k < MAX_HIJACKS; k++) {
        apo_hijack *h = &s->hijacks[k];
        apo_enemy *e = &h->e;
        if (!e->alive) continue;
        e->age += dt;
        e->rot += e->spin * dt;
        e->flash = fmaxf(0, e->flash - dt * 5.f);
        e->fire_cd = fmaxf(0, e->fire_cd - dt);
        if ((h->t -= dt) <= 0) { hijack_lost(s, h, 1); continue; }
        int m = nearest_enemy(s, e->x, e->y, HIJACK_SEEK);
        if (m < 0) { float d = expf(-1.6f * dt); e->vx *= d; e->vy *= d; }
        else {
            float tx = s->enemies[m].x - e->x, ty = s->enemies[m].y - e->y, d = fmaxf(1.f, lenf(tx, ty));
            float kk = fminf(1.f, dt * 2.f);
            e->facing = lerp_angle(e->facing, atan2f(ty, tx), fminf(1.f, dt * 4.f));
            e->vx += (tx / d * e->speed * 1.15f - e->vx) * kk;
            e->vy += (ty / d * e->speed * 1.15f - e->vy) * kk;
            if (e->fire_cd <= 0) {
                e->fire_cd = HIJACK_FIRE;
                apo_shot *b = new_pshot(s);
                if (b) {
                    b->x = e->x; b->y = e->y;
                    b->vx = tx / d * 300.f; b->vy = ty / d * 300.f;
                    b->dmg = HIJACK_SHOT_DMG + 0.8f * s->p.echelon;
                    b->kind = WK_BOLT;
                    b->color = SPIKE_RGB;
                    b->life = b->max_life = 1.1f;
                    b->radius = 2.f;
                    b->src = -1;     /* nobody's gun: it opens no crate */
                }
                sfx(s, SFX_SHOT, 1.2f);
            }
        }
        e->x += e->vx * dt;
        e->y += e->vy * dt;
        if (e->x < -18) e->x = 498; else if (e->x > 498) e->x = -18;
        if (e->y < -18) e->y = 288; else if (e->y > 288) e->y = -18;
    }
}

/* The swarm's fire catching a captured hull: 1 when the round is spent. */
static int hijack_hit(apo_state *s, apo_shot *b)
{
    for (int k = 0; k < MAX_HIJACKS; k++) {
        apo_enemy *h = &s->hijacks[k].e;
        if (!h->alive || !hz_overlap(b->x, b->y, b->radius, h->x, h->y, h->radius)) continue;
        h->hp -= b->dmg;
        h->flash = 1.f;
        sim_burst(s, b->x, b->y, gsg_rgb(179, 255, 230), 3, 44, 0.2f, 1);
        if (h->hp <= 0) hijack_lost(s, &s->hijacks[k], 0);
        return 1;
    }
    return 0;
}

int hijack_count(const apo_state *s)
{
    int n = 0;
    for (int k = 0; k < MAX_HIJACKS; k++) n += s->hijacks[k].e.alive != 0;
    return n;
}

/* ---- Giant Homer ----------------------------------------------------------------- */
/* Every alien round in the air turns back on the hull that fired it, and the
 * ship throws a missile salvo, one per echelon reached, each at a different
 * hull ranked by distance. Nothing to turn and nothing to shoot keeps it. */
static int fire_giant_homer(apo_state *s)
{
    apo_player *p = &s->p;
    int turned = 0;
    for (int i = 0; i < MAX_EBULLETS; i++) {
        apo_shot *b = &s->eshots[i];
        if (!b->alive || b->returning || b->src <= 0 || !s->enemies[b->src - 1].alive) continue;
        b->returning = 1;
        b->homing = fmaxf(b->homing, HOMER_TURN);
        b->life = fmaxf(b->life, HOMER_LIFE);
        b->color = HOMER_RGB;
        turned++;
    }
    int marks[MAX_ENEMIES], nm = 0;
    float md[MAX_ENEMIES];
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s->enemies[i].alive) {
            float d = lenf(s->enemies[i].x - p->x, s->enemies[i].y - p->y);
            int j = nm++;
            while (j > 0 && md[j - 1] > d) { md[j] = md[j - 1]; marks[j] = marks[j - 1]; j--; }
            md[j] = d; marks[j] = i;
        }
    int launched = 0;
    if (nm > 0) {
        const apo_weapon *w = &APO_WEAPONS[HOMER_VOLLEY_ROW];
        int count = w->swarm ? imax(w->count, imin(p->echelon, 100)) : w->count;
        float fan = count <= 1 ? 0.f : fminf(MISSILE_SWARM_FAN, 0.05f * count);
        float fx = cosf(p->angle), fy = sinf(p->angle), sc = player_scale(p);
        for (int i = 0; i < count; i++) {
            apo_shot *b = new_pshot(s);
            if (!b) break;
            float off = count > 1 ? ((float)i / (count - 1) - 0.5f) * fan : 0.f;
            float dx = cosf(p->angle + off), dy = sinf(p->angle + off);
            b->x = p->x + fx * 8.f * sc - fy * off * 7.f * sc;
            b->y = p->y + fy * 8.f * sc + fx * off * 7.f * sc;
            b->vx = dx * w->speed + p->vx * 0.35f;
            b->vy = dy * w->speed + p->vy * 0.35f;
            b->dmg = w->dmg;
            b->kind = WK_MISSILE;
            b->color = HOMER_RGB;
            b->life = b->max_life = w->life;
            b->radius = w->radius;
            b->homing = HOMER_TURN;
            b->blast = w->blast;
            b->blast_dmg = w->blast_dmg;
            b->mark = (int16_t)(marks[i % nm] + 1);
            launched++;
        }
    }
    if (!turned && !launched) return 0;
    p->sp[SP_HOMER]--;
    sim_burst(s, p->x, p->y, HOMER_RGB, 18, 96, 0.42f, 2);
    s->flash = fmaxf(s->flash, 0.35f);
    s->shake = fmaxf(s->shake, 2.6f);
    sfx(s, SFX_HOMER, 1.f);
    return 1;
}

/* A turned round steers only at its own hull and passes through everything
 * else. Returns 0 once spent. */
static int step_returning_round(apo_state *s, apo_shot *b)
{
    apo_enemy *e = b->src > 0 ? &s->enemies[b->src - 1] : NULL;
    if (!e || !e->alive) return 0;
    b->life -= APO_DT;
    if (b->life <= 0) return 0;
    float sp = fmaxf(60.f, lenf(b->vx, b->vy)), cur = atan2f(b->vy, b->vx), want = atan2f(e->y - b->y, e->x - b->x);
    float lim = b->homing * APO_DT;
    cur += clampf(wrapf(want - cur), -lim, lim);
    b->vx = cosf(cur) * sp; b->vy = sinf(cur) * sp;
    b->x += b->vx * APO_DT; b->y += b->vy * APO_DT;
    if (hz_overlap(b->x, b->y, b->radius, e->x, e->y, e->radius)) {
        sim_burst(s, b->x, b->y, HOMER_RGB, 5, 58, 0.26f, 1);
        sfx(s, SFX_HIT, 1.15f);
        hit_enemy(s, b->src - 1, b->dmg, HOMER_RGB, 1);
        return 0;
    }
    return 1;
}

/* ---- fatman ---------------------------------------------------------------------- */
/* A front leaves the ship and crosses the whole field in under a second,
 * taking every hull, alien round, egg and mouth it passes. The ship cannot be
 * hurt while it expands. */
static int fire_fatman(apo_state *s)
{
    apo_player *p = &s->p;
    if (s->nuke_t >= 0) return 0;
    p->sp[SP_FATMAN]--;
    s->nuke_t = 0;
    s->nuke_x = p->x; s->nuke_y = p->y;
    s->nuke_kills = 0;
    p->nuke_guard = fmaxf(p->nuke_guard, NUKE_TIME + 0.2f);
    memset(s->ebeams, 0, sizeof s->ebeams);
    memset(s->bolts, 0, sizeof s->bolts);
    sim_burst(s, p->x, p->y, gsg_rgb(255, 242, 184), 24, 130, 0.5f, 2);
    s->flash = fmaxf(s->flash, 0.55f);
    s->shake = fmaxf(s->shake, 4.5f);
    sfx(s, SFX_NUKE, 1.f);
    return 1;
}

float nuke_radius(const apo_state *s)
{
    if (s->nuke_t < 0) return 0;
    float k = clampf(s->nuke_t / NUKE_TIME, 0, 1);
    return NUKE_REACH * powf(k, 1.35f);
}

/* Distance on the torus the fight is fought on. */
static float ring_distance(float ax, float ay, float bx, float by)
{
    float dx = bx - ax, dy = by - ay;
    dx -= W * floorf(dx / W + 0.5f);
    dy -= H * floorf(dy / H + 0.5f);
    return lenf(dx, dy);
}

static int nuke_take(apo_state *s, float r)
{
    int taken = 0;
    for (int i = MAX_ENEMIES - 1; i >= 0; i--)
        if (s->enemies[i].alive && ring_distance(s->nuke_x, s->nuke_y, s->enemies[i].x, s->enemies[i].y) <= r) {
            s->nuke_kills++;
            taken++;
            kill_enemy(s, i);
        }
    for (int i = 0; i < MAX_EBULLETS; i++)
        if (s->eshots[i].alive && ring_distance(s->nuke_x, s->nuke_y, s->eshots[i].x, s->eshots[i].y) <= r) s->eshots[i].alive = 0;
    for (int i = 0; i < MAX_RSHOTS; i++)
        if (s->rshots[i].alive && ring_distance(s->nuke_x, s->nuke_y, s->rshots[i].x, s->rshots[i].y) <= r) s->rshots[i].alive = 0;
    for (int i = 0; i < MAX_MINES; i++)
        if (s->mines[i].alive && ring_distance(s->nuke_x, s->nuke_y, s->mines[i].x, s->mines[i].y) <= r) destroy_mine(s, i, 1);
    for (int i = 0; i < MAX_PIRATES; i++)
        if (s->pirates[i].alive && ring_distance(s->nuke_x, s->nuke_y, s->pirates[i].x, s->pirates[i].y) <= r) { taken++; pirate_kill(s, i); }
    for (int i = 0; i < MAX_NIBBLERS; i++) {
        apo_nibbler *n = &s->nibblers[i];
        if (n->alive && ring_distance(s->nuke_x, s->nuke_y, n->x, n->y) <= r) {
            sim_burst(s, n->x, n->y, NIB_BLOOD, 8, 54, 0.32f, 1);
            s->p.score += 6;
            n->alive = 0;
        }
    }
    for (int i = 0; i < MAX_EGGS; i++) {
        apo_egg *g = &s->eggs[i];
        if (g->alive && ring_distance(s->nuke_x, s->nuke_y, g->x, g->y) <= r) {
            sim_burst(s, g->x, g->y, gsg_rgb(115, 242, 140), 8, 50, 0.3f, 1);
            g->alive = 0;
        }
    }
    return taken;
}

static void step_nuke(apo_state *s)
{
    if (s->nuke_t < 0) return;
    s->nuke_t += APO_DT;
    nuke_take(s, nuke_radius(s));
    if (s->nuke_t >= NUKE_TIME) {
        /* A last pass past the reach takes what a split left behind. */
        for (int guard = 0; guard < 8 && nuke_take(s, NUKE_REACH * 1.5f) > 0; guard++) {}
        s->nuke_t = -1;
    }
}

/* ---- Select and Start ------------------------------------------------------------ */
static void special_select(apo_state *s)
{
    apo_player *p = &s->p;
    for (int k = 1; k <= SP_COUNT; k++) {
        int i = (p->sp_sel + k) % SP_COUNT;
        if (p->sp[i] > 0) {
            p->sp_sel = i;
            p->sp_note_t = 1.6f;
            sfx(s, SFX_SP_SELECT, 1.f + 0.12f * i);
            return;
        }
    }
    p->sp_note_t = 1.2f;
    sfx(s, SFX_SP_EMPTY, 1.f);
}

static void special_fire(apo_state *s)
{
    apo_player *p = &s->p;
    if (!p->alive || s->warp_t > 0 || s->nuke_t >= 0) return;
    int sel = p->sp_sel, ok = 0;
    if (p->sp[sel] > 0) {
        switch (sel) {
        case SP_LIGHTNING: ok = fire_player_lightning(s); break;
        case SP_SPIKE: ok = fire_ai_spike(s); break;
        case SP_HOMER: ok = fire_giant_homer(s); break;
        case SP_FATMAN: ok = fire_fatman(s); break;
        }
    }
    if (!ok) { sfx(s, SFX_SP_EMPTY, 1.f); p->sp_note_t = 1.2f; return; }
    /* Spent the last of one: move on to the next special still carried. */
    if (p->sp[sel] <= 0)
        for (int k = 1; k < SP_COUNT; k++)
            if (p->sp[(sel + k) % SP_COUNT] > 0) { p->sp_sel = (sel + k) % SP_COUNT; break; }
}

/* ---- crates ---------------------------------------------------------------------- */
static uint16_t crate_paint(int flavour)
{
    return flavour == 0 ? gsg_rgb(255, 92, 77) : flavour == 1 ? gsg_rgb(107, 242, 128) : gsg_rgb(97, 179, 255);
}

/* Six drops at echelon 5, one more every three echelons, at most sixteen. */
static int crate_cargo(int echelon) { return imin(16, imax(6, 6 + (int)((echelon - CRATE_FROM_ECHELON) / 3.f))); }

/* Most of a load is the crate's own paint: red hull, green overshield, blue
 * energy. */
static int crate_drop(int flavour, float roll)
{
    int main = PK_NANITE, second = PK_SHIELD, third = PK_ENERGY;
    if (flavour == 1) main = PK_SHIELD, second = PK_ENERGY, third = PK_NANITE;
    else if (flavour == 2) main = PK_ENERGY, second = PK_NANITE, third = PK_SHIELD;
    return roll < 0.62f ? main : roll < 0.88f ? second : third;
}

static void spawn_crate(apo_state *s)
{
    apo_crate *c = NULL;
    for (int i = 0; i < MAX_CRATES; i++) if (!s->crates[i].alive) { c = &s->crates[i]; break; }
    if (!c) return;
    float x, y;
    switch (apo_rand(s) % 4) {
    case 0: x = apo_frand(s, 0, W); y = -20; break;
    case 1: x = W + 20; y = apo_frand(s, 0, H); break;
    case 2: x = apo_frand(s, 0, W); y = H + 20; break;
    default: x = -20; y = apo_frand(s, 0, H); break;
    }
    float ax = apo_frand(s, 80, W - 80), ay = apo_frand(s, 60, H - 60);
    float dx = ax - x, dy = ay - y, l = fmaxf(0.01f, lenf(dx, dy)), sp = apo_frand(s, 28, 40);
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->x = x; c->y = y; c->vx = dx / l * sp; c->vy = dy / l * sp;
    c->flavour = (int16_t)(apo_rand(s) % 3);
    c->phase = apo_frand(s, 0, TAU_F);
}

static void rupture_crate(apo_state *s, apo_crate *c)
{
    apo_player *p = &s->p;
    apo_crate_burst *b = NULL;
    for (int i = 0; i < MAX_CRATE_BURSTS; i++) if (!s->crate_bursts[i].alive) { b = &s->crate_bursts[i]; break; }
    if (!b) b = &s->crate_bursts[0];
    memset(b, 0, sizeof *b);
    int kinds[CRATE_LOAD_MAX], n = 0;
    /* Cargo on top of the chips leaves first, so it takes the middle of the
     * fan, straight at the ship: a spike ahead of a fatman, since the spike
     * needs a target and the ship is where it gets one. */
    int bomb = p->echelon >= CRATE_BOMB_FROM_ECHELON && p->sp[SP_FATMAN] < SPECIAL_MAX[SP_FATMAN] && apo_frand(s, 0, 1) <= CRATE_BOMB_CHANCE;
    int spike = p->echelon >= CRATE_SPIKE_FROM_ECHELON && p->sp[SP_SPIKE] < SPECIAL_MAX[SP_SPIKE] && apo_frand(s, 0, 1) <= CRATE_SPIKE_CHANCE;
    if (spike) kinds[n++] = PK_SPIKE;
    if (bomb) kinds[n++] = PK_FATMAN;
    int load = crate_cargo(p->echelon);
    for (int i = 0; i < load && n < CRATE_LOAD_MAX; i++) kinds[n++] = crate_drop(c->flavour, apo_frand(s, 0, 1));
    int room = 0;
    for (int i = 0; i < MAX_PICKUPS; i++) room += !s->pickups[i].alive;
    n = imin(n, room);
    b->alive = 1;
    b->x = c->x; b->y = c->y;
    b->n = (int16_t)n;
    for (int i = 0; i < n; i++) b->kinds[i] = (int16_t)kinds[i];
    b->life = n * CRATE_SPILL + CRATE_HOLD;
    b->paint = crate_paint(c->flavour);
    float tx = p->x - c->x, ty = p->y - c->y;
    b->base = tx * tx + ty * ty > 1.f ? atan2f(ty, tx) : atan2f(c->vy, c->vx);
    sim_burst(s, c->x, c->y, b->paint, 14, 104, 0.42f, 2);
    sim_burst(s, c->x, c->y, gsg_rgb(255, 242, 204), 6, 64, 0.3f, 1);
    c->alive = 0;
    p->score += 25;
    s->shake = fmaxf(s->shake, 1.4f);
    sfx(s, SFX_CRATE_OPEN, 1.f);
}

/* Only a player's gun opens a crate. */
static int hit_crate(apo_state *s, apo_shot *b)
{
    if (b->src < 0) return 0;   /* a gun that aims itself earns no payout */
    for (int i = MAX_CRATES - 1; i >= 0; i--) {
        apo_crate *c = &s->crates[i];
        if (c->alive && hz_overlap(b->x, b->y, b->radius, c->x, c->y, CRATE_RADIUS)) { rupture_crate(s, c); return 1; }
    }
    return 0;
}

/* Drop i of count leaves on a fan about `base`, dealt from the middle out. */
static float crate_fan_angle(int i, int count, float base)
{
    float side = i % 2 == 1 ? 1.f : -1.f, off = (float)((i + 1) / 2) * side;
    float steps = fmaxf(1.f, floorf(count * 0.5f));
    return base + CRATE_FAN * 0.5f * off / steps;
}

static void step_crates(apo_state *s)
{
    float dt = APO_DT;
    for (int i = 0; i < MAX_CRATE_BURSTS; i++) {
        apo_crate_burst *b = &s->crate_bursts[i];
        if (!b->alive) continue;
        b->t += dt;
        while (b->shown < b->n && b->t >= b->shown * CRATE_SPILL) {
            apo_pickup *k = NULL;
            for (int q = 0; q < MAX_PICKUPS; q++) if (!s->pickups[q].alive) { k = &s->pickups[q]; break; }
            if (!k) { b->n = b->shown; break; }
            float a = crate_fan_angle(b->shown, b->n, b->base), sp = apo_frand(s, 86, 112);
            memset(k, 0, sizeof *k);
            k->alive = 1;
            k->kind = b->kinds[b->shown];
            k->x = b->x + cosf(a) * 3.f; k->y = b->y + sinf(a) * 3.f;
            k->vx = cosf(a) * sp; k->vy = sinf(a) * sp;
            k->spin = apo_frand(s, 0, TAU_F);
            k->scatter = CRATE_SCATTER;
            b->shown++;
        }
        if (b->shown >= b->n && b->t >= b->life) b->alive = 0;
    }
    for (int i = 0; i < MAX_CRATES; i++) {
        apo_crate *c = &s->crates[i];
        if (!c->alive) continue;
        c->age += dt;
        c->flash = fmaxf(0, c->flash - dt * 5.f);
        float k = expf(-0.08f * dt);
        c->vx *= k; c->vy *= k;
        c->x += c->vx * dt; c->y += c->vy * dt;
        if (c->x < -18) c->x = W + 18; else if (c->x > W + 18) c->x = -18;
        if (c->y < -18) c->y = H + 18; else if (c->y > H + 18) c->y = -18;
    }
    s->crate_timer -= dt;
    if (s->crate_timer > 0) return;
    /* Below echelon 5 the opening stays free of crates. */
    if (s->p.echelon < CRATE_FROM_ECHELON) { s->crate_timer = 1.f; return; }
    s->crate_timer = apo_frand(s, 8.f, 14.f);
    int n = 0;
    for (int i = 0; i < MAX_CRATES; i++) n += s->crates[i].alive != 0;
    if (n >= CRATE_MAX || apo_frand(s, 0, 1) > CRATE_ARRIVE) return;
    spawn_crate(s);
}

static void step_specials(apo_state *s)
{
    apo_player *p = &s->p;
    p->sp_note_t = fmaxf(0, p->sp_note_t - APO_DT);
    p->nuke_guard = fmaxf(0, p->nuke_guard - APO_DT);
    s->plz_t = fmaxf(0, s->plz_t - APO_DT);
    step_nuke(s);
    step_crates(s);
    step_hijacks(s);
}

/* Halfway through a rung from echelon 8, once per rung, one to five crates
 * come in on top of the regular ones. */
static void midpoint_crates(apo_state *s)
{
    apo_player *p = &s->p;
    if (p->echelon < MIDPOINT_CRATE_FROM || p->echelon >= MAX_ECHELON || s->mid_crate_rung == p->echelon) return;
    if (ech_progress(p->kills) < 0.5f) return;
    s->mid_crate_rung = p->echelon;
    for (int k = irand(s, 1, 5); k > 0; k--) spawn_crate(s);
}
