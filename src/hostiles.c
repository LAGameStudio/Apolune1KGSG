/*
 * hostiles.c - mines and pirates, ported from Apolune 1K Mine.gd, Pirate.gd
 * and World.gd (_lay_mine / _step_mines / _destroy_mine / _mine_blast
 * 4758-4852, mine and pirate hits in _step_pbullets 2500-2545, pirates
 * 3995-4203, _collide_player 6498). Included by sim.c after step_eshots.
 * All state lives in apo_state; rolls use the sim's own generator.
 */

/* ---- mines ---------------------------------------------------------------- */
#define MINE_SEEK_MAX 120.f      /* a quarter of the 480 px field */
#define MINE_LIFE 22.f
#define MINE_BLAST_LIFE 0.45f

/* A mine laid at echelon e: damage, armour counted in hits, a slower burn
 * the heavier it is, and from echelon 5 a hunting radius that widens with
 * the run. Armour makes the body thicker. */
static void lay_mine(apo_state *s, float x, float y)
{
    int slot = -1;
    float oldest = -1.f;
    for (int i = 0; i < MAX_MINES; i++) {
        if (!s->mines[i].alive) { slot = i; break; }
        if (s->mines[i].age > oldest) { oldest = s->mines[i].age; slot = i; }
    }
    apo_mine *m = &s->mines[slot];
    int e = s->p.echelon;
    memset(m, 0, sizeof *m);
    m->alive = 1;
    m->x = x; m->y = y;
    m->phase = apo_frand(s, 0, TAU_F);
    m->rot = apo_frand(s, 0, TAU_F);
    m->spin = apo_frand(s, -0.7f, 0.7f);
    m->dmg = 9.f + 1.6f * fminf((float)e, 20.f);
    m->hp = m->max_hp = 1.f + (float)(int)((m->dmg - 9.f) / 7.f);
    m->seek_speed = clampf(50.f - m->dmg * 0.8f, 12.f, 40.f);
    m->accel = clampf(80.f - m->dmg * 1.1f, 20.f, 70.f);
    m->seek_radius = fminf((float)imax(0, e - 4) * 9.f, MINE_SEEK_MAX);
    m->radius = 4.5f + (m->hp - 1.f) * 0.55f;
    m->life = MINE_LIFE;
    sim_burst(s, x, y, gsg_rgb(255, 189, 87), 3, 44.f, 0.3f, 1);
    sfx(s, SFX_MINE_DROP, apo_frand(s, 0.9f, 1.1f));
}

static void step_mines(apo_state *s)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    for (int i = 0; i < MAX_MINES; i++) {
        apo_mine *m = &s->mines[i];
        if (!m->alive) continue;
        m->age += dt;
        if ((m->life -= dt) <= 0) { m->alive = 0; continue; }
        m->rot += m->spin * dt;
        m->flash = fmaxf(0, m->flash - dt * 6.f);
        m->seeking = 0;
        if (m->seek_radius > 0 && p->alive) {
            float tx = p->x - m->x, ty = p->y - m->y, d = lenf(tx, ty);
            if (d > 0.5f && d <= m->seek_radius) {
                m->seeking = 1;
                m->vx += tx / d * m->accel * dt;
                m->vy += ty / d * m->accel * dt;
                float sp = lenf(m->vx, m->vy);
                if (sp > m->seek_speed) { m->vx *= m->seek_speed / sp; m->vy *= m->seek_speed / sp; }
            }
        }
        if (!m->seeking) { float k = expf(-0.9f * dt); m->vx *= k; m->vy *= k; }
        m->x = clampf(m->x + m->vx * dt, 6.f, APO_W - 6.f);
        m->y = clampf(m->y + m->vy * dt, 6.f, APO_H - 6.f);
    }
    for (int i = 0; i < MAX_MBLASTS; i++)
        if (s->mblasts[i].alive && (s->mblasts[i].t += dt) >= s->mblasts[i].life) s->mblasts[i].alive = 0;
}

static void pirate_kill(apo_state *s, int i);

/* The warhead of a mine or a mine layer: every hull, raider and rock
 * inside the ring takes the hit, and the ring stays a moment, pulsing. */
static int mine_blast(apo_state *s, float x, float y, float r, float dmg, uint16_t c, int exclude)
{
    int hits = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive || i == exclude || lenf(e->x - x, e->y - y) > r + e->radius) continue;
        hit_enemy(s, i, dmg, c, 1);
        hits++;
    }
    for (int i = 0; i < MAX_PIRATES; i++) {
        apo_pirate *pr = &s->pirates[i];
        if (!pr->alive || lenf(pr->x - x, pr->y - y) > r + PIRATE_RADIUS) continue;
        pr->hp -= dmg;
        pr->flash = 1.f;
        hits++;
        if (pr->hp <= 0) pirate_kill(s, i);
    }
    for (int i = 0; i < MAX_ASTEROIDS; i++) {
        apo_asteroid *a = &s->asteroids[i];
        if (!a->alive || lenf(a->x - x, a->y - y) > r + a->radius) continue;
        a->hp -= 2.f;
        a->flash = 1.f;
        if (a->hp <= 0) shatter_asteroid(s, a);
    }
    for (int i = 0; i < MAX_MBLASTS; i++)
        if (!s->mblasts[i].alive) {
            apo_mblast *b = &s->mblasts[i];
            b->x = x; b->y = y; b->r = r; b->t = 0; b->life = MINE_BLAST_LIFE; b->color = c; b->alive = 1;
            break;
        }
    sim_burst(s, x, y, c, 8, r * 2.4f, 0.4f, 1);
    s->shake = fmaxf(s->shake, 1.f);
    return hits;
}

/* Shot down, a mine goes up with all around it and pays a little score;
 * one that runs into the ship just breaks. */
static void destroy_mine(apo_state *s, int i, int scored)
{
    apo_mine *m = &s->mines[i];
    if (!m->alive) return;
    float x = m->x, y = m->y, blast = m->radius * MINE_BLAST_SCALE, dmg = m->dmg * 0.75f;
    sim_burst(s, x, y, gsg_rgb(255, 158, 92), 10, 85.f, 0.45f, 1);
    sim_burst(s, x, y, gsg_rgb(199, 209, 235), 4, 45.f, 0.3f, 1);
    if (scored) s->p.score += 4 + (int)(m->dmg * 0.4f);
    sfx(s, SFX_EXPLODE, apo_frand(s, 1.f, 1.18f));
    s->shake = fmaxf(s->shake, 0.9f);
    m->alive = 0;
    if (scored) mine_blast(s, x, y, blast, dmg, gsg_rgb(255, 82, 66), -1);
}

/* A player shot meeting a mine: armour counts hits, not damage, so a heavy
 * mine costs every gun the same number of shots. Returns 1 when the shot is
 * spent. */
static int hit_mine(apo_state *s, apo_shot *b)
{
    for (int i = 0; i < MAX_MINES; i++) {
        apo_mine *m = &s->mines[i];
        if (!m->alive || lenf(m->x - b->x, m->y - b->y) > m->radius + b->radius) continue;
        m->hp -= 1.f;
        m->flash = 1.f;
        if (m->hp <= 0) destroy_mine(s, i, 1);
        else { sim_burst(s, m->x, m->y, gsg_rgb(217, 230, 255), 2, 40.f, 0.2f, 1); sfx(s, SFX_HIT, apo_frand(s, 1.15f, 1.35f)); }
        if (b->through) return 0;   /* railgun rounds fly on at full strength */
        if (b->pierce > 0) { b->pierce--; b->dmg *= 0.82f; return 0; }
        return 1;
    }
    return 0;
}

/* ---- pirates ------------------------------------------------------------- */
#define PIRATE_FROM_ECHELON 13
#define PIRATE_DWELL 60.f
#define PIRATE_SHARE 0.15f
#define PIRATE_CRUISE 128.f
#define PIRATE_CORRECT 120.f
#define PIRATE_PASSES 3
#define PIRATE_STEAL 9.f
#define PIRATE_RAM_CD 0.9f
#define PIRATE_FIRE_CD 1.35f
#define PIRATE_BULLET_SPEED 250.f
#define PIRATE_BULLET_LIFE 1.5f
#define PIRATE_RGB gsg_rgb(255, 77, 82)

static float move_toward(float v, float to, float step)
{
    return v < to ? fminf(to, v + step) : fmaxf(to, v - step);
}

static int pirate_count(const apo_state *s)
{
    int n = 0;
    for (int i = 0; i < MAX_PIRATES; i++) n += s->pirates[i].alive != 0;
    return n;
}

/* A raider is an event in a rung, not a third faction: at most 15% of the
 * swarm on the field, never more than two, from echelon 13 once the pilot
 * has held one rung for a minute. */
static int pirate_room(const apo_state *s)
{
    int alive = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) alive += s->enemies[i].alive != 0;
    return imax(0, imin(MAX_PIRATES, (int)floorf(alive * PIRATE_SHARE)) - pirate_count(s));
}

static void spawn_pirate(apo_state *s)
{
    for (int i = 0; i < MAX_PIRATES; i++) {
        apo_pirate *pr = &s->pirates[i];
        if (pr->alive) continue;
        int side = apo_frand(s, 0, 1) < 0.5f ? -1 : 1;
        int e = s->p.echelon;
        memset(pr, 0, sizeof *pr);
        pr->alive = 1;
        pr->dir = side < 0 ? 1 : -1;
        pr->lane = clampf(apo_frand(s, 42.f, APO_H - 42.f), 26.f, APO_H - 26.f);
        pr->x = pr->dir > 0 ? -16.f : APO_W + 16.f;
        pr->y = pr->lane;
        pr->vx = pr->dir * PIRATE_CRUISE;
        pr->facing = pr->dir > 0 ? 0.f : PI_F;
        pr->aim_x = (float)pr->dir;
        pr->max_hp = pr->hp = 20.f + 1.6f * e;
        pr->fire_cd = 0.9f;
        pr->bullet_dmg = 7.f + 0.55f * e;
        sfx(s, SFX_RAIDER, 1.f);
        return;
    }
}

/* Raider rounds are nobody's: they hit aliens without credit and the ship
 * on their own terms. */
static apo_shot *new_rshot(apo_state *s)
{
    for (int i = 0; i < MAX_RSHOTS; i++)
        if (!s->rshots[i].alive) { memset(&s->rshots[i], 0, sizeof(apo_shot)); s->rshots[i].alive = 1; s->rshots[i].last_hit = -1; return &s->rshots[i]; }
    return NULL;
}

static void pirate_shot(apo_state *s, apo_pirate *pr, float tx, float ty)
{
    float dx = tx - pr->x, dy = ty - pr->y, d = lenf(dx, dy);
    if (d < 0.5f) { dx = (float)pr->dir; dy = 0; d = 1; }
    dx /= d; dy /= d;
    pr->aim_x = dx; pr->aim_y = dy;
    pr->fire_cd = PIRATE_FIRE_CD * apo_frand(s, 0.85f, 1.25f);
    pr->flash = fmaxf(pr->flash, 0.5f);
    apo_shot *b = new_rshot(s);
    if (!b) return;
    b->x = pr->x + dx * 9.f; b->y = pr->y + dy * 9.f;
    b->vx = dx * PIRATE_BULLET_SPEED; b->vy = dy * PIRATE_BULLET_SPEED;
    b->dmg = pr->bullet_dmg;
    b->kind = WK_BOLT;
    b->color = PIRATE_RGB;
    b->life = b->max_life = PIRATE_BULLET_LIFE;
    b->radius = 1.5f;
    sfx(s, SFX_SHOT_ALT, 0.62f);
}

/* Shot down: score but no kill, its loot back on the field, and a coin
 * reward of 1 (50%), 3 (30%) or 5 (20%). */
static void pirate_kill(apo_state *s, int i)
{
    apo_pirate *pr = &s->pirates[i];
    if (!pr->alive) return;
    apo_player *p = &s->p;
    sim_burst(s, pr->x, pr->y, gsg_rgb(255, 112, 92), 16, 128.f, 0.6f, 2);
    sim_burst(s, pr->x, pr->y, gsg_rgb(240, 41, 51), 8, 70.f, 0.45f, 1);
    blast_ring(s, pr->x, pr->y, 22.f, gsg_rgb(255, 102, 82), 0.6f);
    sfx(s, SFX_EXPLODE, 0.78f);
    s->shake = fmaxf(s->shake, 2.2f);
    p->score += (int)((40.f + p->echelon * 6.f) * ech_score_mult(p->echelon));
    for (int k = 0; k < pr->nloot; k++) spawn_pickup(s, pr->loot[k], pr->x, pr->y, 18, 38);
    float roll = apo_frand(s, 0, 1);
    int coins = roll < 0.2f ? 5 : roll < 0.5f ? 3 : 1;
    for (int k = 0; k < coins; k++) spawn_pickup(s, PK_GOLD, pr->x, pr->y, 18, 38);
    pr->alive = 0;
}

/* A player shot meeting a raider. Returns 1 when the shot is spent. */
static int hit_pirate(apo_state *s, apo_shot *b)
{
    for (int i = 0; i < MAX_PIRATES; i++) {
        apo_pirate *pr = &s->pirates[i];
        if (!pr->alive || lenf(pr->x - b->x, pr->y - b->y) > PIRATE_RADIUS + b->radius) continue;
        pr->hp -= b->dmg;
        pr->flash = 1.f;
        if (pr->hp <= 0) pirate_kill(s, i);
        else sfx(s, SFX_HIT, apo_frand(s, 0.82f, 0.98f));
        if (b->through) return 0;   /* railgun rounds fly on at full strength */
        if (b->pierce > 0) { b->pierce--; b->dmg *= 0.82f; return 0; }
        return 1;
    }
    return 0;
}

static void step_one_pirate(apo_state *s, apo_pirate *pr)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    /* It runs down the nearest drop still ahead of it on this pass. */
    float gx = 0, gy = 0, best = 220.f * 220.f;
    int has_goal = 0;
    for (int k = 0; k < MAX_PICKUPS; k++) {
        apo_pickup *q = &s->pickups[k];
        if (!q->alive) continue;
        float dx = q->x - pr->x, dy = q->y - pr->y;
        if (dx * pr->dir <= 0) continue;
        float ds = dx * dx + dy * dy;
        if (ds < best) { best = ds; gx = q->x; gy = q->y; has_goal = 1; }
    }
    pr->age += dt;
    pr->flash = fmaxf(0, pr->flash - dt * 5.f);
    pr->fire_cd = fmaxf(0, pr->fire_cd - dt);
    pr->ram_cd = fmaxf(0, pr->ram_cd - dt);
    float want_y = (pr->lane - pr->y) * 0.6f, speed_x = PIRATE_CRUISE;
    if (has_goal) {
        want_y = clampf((gy - pr->y) * 2.6f, -PIRATE_CORRECT, PIRATE_CORRECT);
        float near = clampf(1.f - fabsf(gx - pr->x) / 140.f, 0, 1);
        speed_x = PIRATE_CRUISE * (0.85f + (0.35f - 0.85f) * near);
    }
    pr->vy = move_toward(pr->vy, clampf(want_y, -PIRATE_CORRECT, PIRATE_CORRECT), 420.f * dt);
    pr->vx = move_toward(pr->vx, pr->dir * speed_x, 420.f * dt);
    pr->x += pr->vx * dt;
    pr->y += pr->vy * dt;
    if (pr->vx * pr->vx + pr->vy * pr->vy > 36.f)
        pr->facing = lerp_angle(pr->facing, atan2f(pr->vy, pr->vx), fminf(1.f, dt * 6.f));
    /* Off the far side: back the other way at the mirrored altitude. */
    if ((pr->dir > 0 && pr->x > APO_W + 18.f) || (pr->dir < 0 && pr->x < -18.f)) {
        if (++pr->passing >= PIRATE_PASSES) { pr->alive = 0; return; }
        pr->dir = -pr->dir;
        pr->lane = clampf(APO_H - pr->lane, 30.f, APO_H - 30.f);
        pr->x = pr->dir > 0 ? -16.f : APO_W + 16.f;
        pr->y = pr->lane;
        pr->vx = pr->dir * PIRATE_CRUISE;
        pr->vy = 0;
        pr->facing = pr->dir > 0 ? 0.f : PI_F;
    }
    pr->y = clampf(pr->y, -10.f, APO_H + 10.f);
    /* Taking a drop: gone, not collected, and kept as loot. */
    for (int k = 0; k < MAX_PICKUPS; k++) {
        apo_pickup *q = &s->pickups[k];
        if (!q->alive || lenf(q->x - pr->x, q->y - pr->y) > PIRATE_STEAL) continue;
        if (pr->nloot < PIRATE_LOOT) pr->loot[pr->nloot++] = (int8_t)q->kind;
        pr->stolen++;
        sim_burst(s, q->x, q->y, gsg_rgb(255, 220, 120), 4, 40.f, 0.22f, 1);
        sfx(s, SFX_PICKUP, 0.62f);
        q->alive = 0;
    }
    /* Its gun: the nearest hull or the ship, whichever is closer, within 190 px. */
    float reach = 190.f * 190.f, tx = 0, ty = 0;
    int found = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float ds = (e->x - pr->x) * (e->x - pr->x) + (e->y - pr->y) * (e->y - pr->y);
        if (ds < reach) { reach = ds; tx = e->x; ty = e->y; found = 1; }
    }
    if (p->alive) {
        float ds = (p->x - pr->x) * (p->x - pr->x) + (p->y - pr->y) * (p->y - pr->y);
        if (ds < reach) { tx = p->x; ty = p->y; found = 1; }
    }
    if (found && pr->fire_cd <= 0) pirate_shot(s, pr, tx, ty);
}

/* A raider's damage on an alien: no score, kills or drops, and it never
 * moves the echelon ladder. */
static void pirate_hit_enemy(apo_state *s, int i, float dmg, uint16_t c)
{
    apo_enemy *e = &s->enemies[i];
    e->hp -= dmg;
    e->flash = 1.f;
    sim_burst(s, e->x, e->y, c, 2, 42.f, 0.2f, 1);
    if (e->hp > 0) return;
    sim_burst(s, e->x, e->y, hsv565(e->hue, 0.5f, 1.f), 10, 82.f, 0.5f, 1);
    sfx(s, SFX_EXPLODE, apo_frand(s, 0.85f, 1.05f));
    e->alive = 0;
    split_children(s, e);   /* the swarm's, not the killer's */
}

static void step_pirates(apo_state *s)
{
    float dt = APO_DT;
    s->rung_time += dt;
    for (int i = 0; i < MAX_PIRATES; i++)
        if (s->pirates[i].alive) step_one_pirate(s, &s->pirates[i]);
    for (int i = 0; i < MAX_RSHOTS; i++) {
        apo_shot *b = &s->rshots[i];
        if (!b->alive) continue;
        if (!step_shot_motion(s, b, 1) || hit_hazard(s, b, 1)) { b->alive = 0; continue; }
        for (int j = 0; j < MAX_ENEMIES; j++) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || lenf(e->x - b->x, e->y - b->y) > e->radius + b->radius) continue;
            pirate_hit_enemy(s, j, b->dmg, b->color);
            b->alive = 0;
            break;
        }
    }
    if ((s->pirate_timer -= dt) > 0) return;
    if (s->p.echelon < PIRATE_FROM_ECHELON || s->rung_time < PIRATE_DWELL || pirate_room(s) <= 0) {
        s->pirate_timer = 0.5f;
        return;
    }
    spawn_pirate(s);
    s->pirate_timer = apo_frand(s, 3.f, 8.f);
}

/* The sweep at a jump takes the minefield and the raiders with it. */
static void clear_hostiles(apo_state *s)
{
    memset(s->mines, 0, sizeof s->mines);
    memset(s->pirates, 0, sizeof s->pirates);
    memset(s->rshots, 0, sizeof s->rshots);
    s->rung_time = 0;
}

/* Contact with the ship: a mine breaks on the hull for its full damage,
 * a raider's round lands, and a raider ramming costs the ship once per pass
 * (the battering ram takes it instead). */
static void collide_hostiles(apo_state *s)
{
    apo_player *p = &s->p;
    if (!p->alive || s->warp_t > 0) return;
    float pr = 5.f * player_scale(p);
    for (int i = 0; i < MAX_MINES; i++) {
        apo_mine *m = &s->mines[i];
        if (!m->alive || lenf(m->x - p->x, m->y - p->y) > m->radius * 0.85f + pr) continue;
        damage_player(s, m->dmg, m->x, m->y);
        destroy_mine(s, i, 0);
    }
    for (int i = 0; i < MAX_RSHOTS; i++) {
        apo_shot *b = &s->rshots[i];
        if (!b->alive || lenf(b->x - p->x, b->y - p->y) > 4.f * player_scale(p) + b->radius) continue;
        damage_player(s, b->dmg, b->x, b->y);
        sim_burst(s, b->x, b->y, b->color, 4, 50, 0.25f, 1);
        b->alive = 0;
    }
    for (int i = 0; i < MAX_PIRATES; i++) {
        apo_pirate *r = &s->pirates[i];
        if (!r->alive || r->ram_cd > 0 || lenf(r->x - p->x, r->y - p->y) > PIRATE_RADIUS + pr) continue;
        r->ram_cd = PIRATE_RAM_CD;
        r->vx *= -0.35f; r->vy *= -0.35f;
        if (p->ram > 0) {
            p->ram--;
            p->ram_flash = 1.f;
            r->vx *= 1.6f; r->vy *= 1.6f;
            sim_burst(s, r->x, r->y, gsg_rgb(255, 219, 89), 7, 85.f, 0.32f, 1);
            sfx(s, SFX_RAM, 0.8f);
        } else damage_player(s, 12.f + p->echelon * 1.4f, r->x, r->y);
    }
}
