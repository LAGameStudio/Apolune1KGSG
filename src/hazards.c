/*
 * hazards.c - locale hazards, included by sim.c (it uses sim.c's helpers).
 *
 * Ported from Apolune 1K's World.gd (_spawn_hazard, _step_asteroids,
 * _step_meteors, _step_comets, _step_eggs, _hatch_egg, _step_nibblers,
 * _hit_rock, _hit_hazard, _hit_enemy_hazards) and from Asteroid.gd, Meteor.gd,
 * Comet.gd, Egg.gd and Nibbler.gd. Each locale names one kind in Biomes.gd
 * (hazards.inc); storm lightning uses the bolts in sim.c. A jump clears them,
 * because the next locale brings its own.
 */

/* ---- asteroids: shove, never wound; shots chip and split them ---------------- */
static const float AST_RADII[3] = {14.f, 8.f, 4.5f};
static const float AST_HITS[3] = {3.f, 2.f, 1.f};

static int hz_overlap(float ax, float ay, float ar, float bx, float by, float br)
{
    float dx = ax - bx, dy = ay - by, rr = ar + br;
    return dx * dx + dy * dy <= rr * rr;
}

static int asteroid_count(const apo_state *s)
{
    int n = 0;
    for (int i = 0; i < MAX_ASTEROIDS; i++) n += s->asteroids[i].alive != 0;
    return n;
}

static apo_asteroid *add_asteroid(apo_state *s, float x, float y, float vx, float vy, int tier, int junk)
{
    for (int i = 0; i < MAX_ASTEROIDS; i++) {
        apo_asteroid *a = &s->asteroids[i];
        if (a->alive) continue;
        memset(a, 0, sizeof *a);
        a->alive = 1;
        a->tier = (int16_t)imin(imax(tier, 0), 2);
        a->junk = (int16_t)junk;
        a->x = x; a->y = y; a->vx = vx; a->vy = vy;
        a->radius = AST_RADII[a->tier] * apo_frand(s, 0.85f, 1.15f);
        a->hp = a->max_hp = AST_HITS[a->tier];
        a->rot = apo_frand(s, 0, TAU_F);
        a->spin = apo_frand(s, -0.9f, 0.9f);
        a->phase = apo_frand(s, 0, TAU_F);
        for (int k = 0; k < 9; k++) a->shape[k] = apo_frand(s, 0.72f, 1.12f);
        return a;
    }
    return NULL;
}

/* A late rocky field is busier, up to the ceiling. */
static int asteroid_cap(const apo_state *s)
{
    return imin(MAX_ASTEROIDS, 5 + (int)(s->p.echelon / 14.f) + (int)(s->aggression * 2.f));
}

static void spawn_asteroid(apo_state *s, int tier)
{
    float x, y;
    switch (apo_rand(s) % 4) {
    case 0: x = apo_frand(s, 0, W); y = -18; break;
    case 1: x = W + 18; y = apo_frand(s, 0, H); break;
    case 2: x = apo_frand(s, 0, W); y = H + 18; break;
    default: x = -18; y = apo_frand(s, 0, H); break;
    }
    /* Drift across the middle, where the ship fights. */
    float ax = apo_frand(s, 60, W - 60), ay = apo_frand(s, 40, H - 40);
    float dx = ax - x, dy = ay - y, l = fmaxf(0.01f, lenf(dx, dy)), sp = apo_frand(s, 16, 34);
    add_asteroid(s, x, y, dx / l * sp, dy / l * sp, tier, hazard_junk(s));
}

static float rock_shove(const apo_asteroid *a) { return 26.f + a->radius * 1.6f + lenf(a->vx, a->vy) * 0.35f; }

static void shatter_asteroid(apo_state *s, apo_asteroid *a)
{
    apo_asteroid r = *a;
    sim_burst(s, r.x, r.y, gsg_rgb(140, 128, 112), 6, 58, 0.34f, 2);
    sfx(s, SFX_ROCK_CRACK, apo_frand(s, 0.92f, 1.08f));
    s->shake = fmaxf(s->shake, 0.7f);
    int room = asteroid_count(s) + 2 <= MAX_ASTEROIDS;
    a->alive = 0;
    if (r.tier < 2 && room)
        for (int k = 0; k < 2; k++) {
            float d = apo_frand(s, 0, TAU_F), dx = cosf(d), dy = sinf(d), sp = apo_frand(s, 18, 44);
            add_asteroid(s, r.x + dx * r.radius * 0.45f, r.y + dy * r.radius * 0.45f,
                         r.vx * 0.55f + dx * sp, r.vy * 0.55f + dy * sp, r.tier + 1, r.junk);
        }
}

static void step_asteroids(apo_state *s)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    for (int i = 0; i < MAX_ASTEROIDS; i++) {
        apo_asteroid *a = &s->asteroids[i];
        if (!a->alive) continue;
        a->age += dt;
        a->rot += a->spin * dt;
        a->flash = fmaxf(0, a->flash - dt * 5.f);
        float k = expf(-0.05f * dt);
        a->vx *= k; a->vy *= k;
        a->x += a->vx * dt; a->y += a->vy * dt;
        if (a->x < -24) a->x = W + 24; else if (a->x > W + 24) a->x = -24;
        if (a->y < -24) a->y = H + 24; else if (a->y > H + 24) a->y = -24;
    }
    /* Rock on rock: equal masses swap their normal velocity. */
    for (int i = 0; i < MAX_ASTEROIDS; i++) {
        apo_asteroid *ra = &s->asteroids[i];
        if (!ra->alive) continue;
        for (int j = i + 1; j < MAX_ASTEROIDS; j++) {
            apo_asteroid *rb = &s->asteroids[j];
            if (!rb->alive || !hz_overlap(ra->x, ra->y, ra->radius, rb->x, rb->y, rb->radius)) continue;
            float dx = rb->x - ra->x, dy = rb->y - ra->y, dist = fmaxf(0.01f, lenf(dx, dy));
            float nx = dx / dist, ny = dy / dist, over = ra->radius + rb->radius - dist;
            ra->x -= nx * over * 0.5f; ra->y -= ny * over * 0.5f;
            rb->x += nx * over * 0.5f; rb->y += ny * over * 0.5f;
            float an = ra->vx * nx + ra->vy * ny, bn = rb->vx * nx + rb->vy * ny;
            if (an - bn > 0) {
                ra->vx += nx * (bn - an); ra->vy += ny * (bn - an);
                rb->vx += nx * (an - bn); rb->vy += ny * (an - bn);
            }
            if (over > 0.8f) sim_burst(s, (ra->x + rb->x) * 0.5f, (ra->y + rb->y) * 0.5f, gsg_rgb(128, 115, 102), 2, 24, 0.22f, 1);
        }
    }
    /* Rock on ship and rock on alien: a shove, never a wound. */
    float pr = 5.5f * player_scale(p);
    for (int i = 0; i < MAX_ASTEROIDS; i++) {
        apo_asteroid *r = &s->asteroids[i];
        if (!r->alive) continue;
        if (p->alive && hz_overlap(r->x, r->y, r->radius, p->x, p->y, pr)) {
            float ax = p->x - r->x, ay = p->y - r->y, l = lenf(ax, ay);
            if (l > 0.5f) {
                ax /= l; ay /= l;
                float sh = rock_shove(r);
                p->vx += ax * sh; p->vy += ay * sh;
                r->vx -= ax * sh * 0.45f; r->vy -= ay * sh * 0.45f;
                p->x += ax * 1.6f; p->y += ay * 1.6f;
                s->shake = fmaxf(s->shake, 1.2f);
                sim_burst(s, p->x, p->y, gsg_rgb(140, 128, 115), 3, 38, 0.22f, 1);
            }
        }
        for (int j = 0; j < MAX_ENEMIES; j++) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || e->frozen > 0 || !hz_overlap(r->x, r->y, r->radius, e->x, e->y, e->radius)) continue;
            float ox = e->x - r->x, oy = e->y - r->y, l = lenf(ox, oy);
            if (l < 0.5f) continue;
            ox /= l; oy /= l;
            float sh = rock_shove(r);
            e->vx += ox * sh; e->vy += oy * sh;
            e->push_t = fmaxf(e->push_t, 0.5f);
            r->vx -= ox * sh * 0.3f; r->vy -= oy * sh * 0.3f;
        }
    }
}

/* A rock stops any shot, either side's, and loses a hit point to it. */
static int hit_rock(apo_state *s, apo_shot *b)
{
    for (int i = MAX_ASTEROIDS - 1; i >= 0; i--) {
        apo_asteroid *a = &s->asteroids[i];
        if (!a->alive || !hz_overlap(b->x, b->y, b->radius, a->x, a->y, a->radius)) continue;
        a->hp -= 1.f;
        a->flash = 1.f;
        if (a->hp <= 0) shatter_asteroid(s, a);
        else {
            sfx(s, SFX_HIT, apo_frand(s, 0.62f, 0.8f));
            sim_burst(s, b->x, b->y, gsg_rgb(158, 143, 122), 3, 42, 0.24f, 1);
        }
        return 1;
    }
    return 0;
}

/* ---- meteors: a burning lane that hurts everything it crosses ------------------- */
static float meteor_damage(int echelon) { return (14.f + echelon * 0.8f) * 0.75f; }

static void spawn_meteor(apo_state *s)
{
    apo_player *p = &s->p;
    apo_meteor *m = NULL;
    for (int i = 0; i < MAX_METEORS; i++) if (!s->meteors[i].alive) { m = &s->meteors[i]; break; }
    if (!m) return;
    int edge = (int)(apo_rand(s) % 4);
    float ax = apo_frand(s, 70, W - 70), ay = apo_frand(s, 45, H - 45);
    /* Over half are laid across the ship's own position. */
    if (apo_frand(s, 0, 1) < 0.55f) {
        ax = clampf(p->x + apo_frand(s, -30, 30), 24, W - 24);
        ay = clampf(p->y + apo_frand(s, -24, 24), 24, H - 24);
    }
    float fx, fy;
    switch (edge) {
    case 0: fx = apo_frand(s, 0, W); fy = -24; break;
    case 1: fx = W + 24; fy = apo_frand(s, 0, H); break;
    case 2: fx = apo_frand(s, 0, W); fy = H + 24; break;
    default: fx = -24; fy = apo_frand(s, 0, H); break;
    }
    float dx = ax - fx, dy = ay - fy, l = fmaxf(0.01f, lenf(dx, dy));
    dx /= l; dy /= l;
    float sp = apo_frand(s, 150, 220);
    memset(m, 0, sizeof *m);
    m->alive = 1;
    m->x = fx; m->y = fy; m->vx = dx * sp; m->vy = dy * sp;
    m->radius = apo_frand(s, 5.f, 7.5f);
    m->dmg = meteor_damage(p->echelon);
    m->rot = atan2f(dy, dx);
    m->spin = apo_frand(s, -3.4f, 3.4f);
    m->phase = apo_frand(s, 0, TAU_F);
    m->life = 8.f;
    for (int i = 0; i < METEOR_TAIL; i++) {   /* newest last */
        m->trail[i][0] = fx - dx * (METEOR_TAIL - 1 - i) * 6.f;
        m->trail[i][1] = fy - dy * (METEOR_TAIL - 1 - i) * 6.f;
    }
}

static void step_meteors(apo_state *s)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    float pr = 5.5f * player_scale(p);
    for (int i = 0; i < MAX_METEORS; i++) {
        apo_meteor *m = &s->meteors[i];
        if (!m->alive) continue;
        m->age += dt; m->life -= dt; m->rot += m->spin * dt;
        m->x += m->vx * dt; m->y += m->vy * dt;
        m->trail_cd -= dt;
        if (m->trail_cd <= 0) {
            m->trail_cd = 0.022f;
            memmove(m->trail[0], m->trail[1], sizeof(float) * 2 * (METEOR_TAIL - 1));
            m->trail[METEOR_TAIL - 1][0] = m->x; m->trail[METEOR_TAIL - 1][1] = m->y;
        }
        m->player_cd = fmaxf(0, m->player_cd - dt);
        for (int j = 0; j < MAX_ENEMIES; j++) m->hit_cd[j] = fmaxf(0, m->hit_cd[j] - dt);
        int live = m->life > 0 && m->x >= -60 && m->x <= W + 60 && m->y >= -60 && m->y <= H + 60;
        if (p->alive && m->player_cd <= 0 && hz_overlap(m->x, m->y, m->radius, p->x, p->y, pr)) {
            m->player_cd = 0.6f;
            damage_player(s, m->dmg, m->x, m->y);
            float l = fmaxf(0.01f, lenf(m->vx, m->vy));
            p->vx += m->vx / l * 90.f; p->vy += m->vy / l * 90.f;
        }
        /* A moving wall, not a bullet: it hits hard and keeps going. */
        for (int j = MAX_ENEMIES - 1; j >= 0; j--) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || m->hit_cd[j] > 0 || !hz_overlap(m->x, m->y, m->radius, e->x, e->y, e->radius)) continue;
            m->hit_cd[j] = 0.45f;
            sim_burst(s, e->x, e->y, gsg_rgb(255, 158, 77), 4, 55, 0.28f, 1);
            hit_enemy(s, j, m->dmg * 1.7f, gsg_rgb(255, 153, 71), 1);
        }
        if (!live) m->alive = 0;
    }
}

/* ---- comets: ice, not damage; they freeze aliens they pass over ---------------- */
static void spawn_comet(apo_state *s)
{
    apo_comet *c = NULL;
    for (int i = 0; i < MAX_COMETS; i++) if (!s->comets[i].alive) { c = &s->comets[i]; break; }
    if (!c) return;
    float side = apo_frand(s, 0, 1) < 0.5f ? 1.f : -1.f;
    float fx = side > 0 ? -70.f : W + 70.f, fy = apo_frand(s, 30, H - 30);
    float dx = side, dy = apo_frand(s, -0.22f, 0.22f), l = lenf(dx, dy);
    float sp = apo_frand(s, 55, 85);
    memset(c, 0, sizeof *c);
    c->alive = 1;
    c->x = fx; c->y = fy; c->vx = dx / l * sp; c->vy = dy / l * sp;
    c->radius = apo_frand(s, 25, 50);
    c->spin = apo_frand(s, -0.9f, 0.9f) * (18.f / c->radius);
    c->phase = apo_frand(s, 0, TAU_F);
    c->life = 18.f;
}

static void step_comets(apo_state *s)
{
    float dt = APO_DT;
    for (int i = 0; i < MAX_COMETS; i++) {
        apo_comet *c = &s->comets[i];
        if (!c->alive) continue;
        c->age += dt; c->life -= dt; c->rot += c->spin * dt;
        c->x += c->vx * dt; c->y += c->vy * dt;
        float sp = fmaxf(0.01f, lenf(c->vx, c->vy)), ux = c->vx / sp, uy = c->vy / sp;
        c->flake_cd -= dt;
        if (c->flake_cd <= 0) {
            c->flake_cd = 0.035f;
            if (c->nflakes < COMET_FLAKES) {
                /* Shed off the rim, thrown gently out and back, left to melt. */
                apo_flake *f = &c->flakes[c->nflakes++];
                float a = apo_frand(s, 0, TAU_F), ox = cosf(a), oy = sinf(a), rr = c->radius * apo_frand(s, 0.6f, 1.15f);
                float out = apo_frand(s, 4, 16), back = apo_frand(s, 8, 22);
                f->x = c->x + ox * rr; f->y = c->y + oy * rr;
                f->vx = ox * out - ux * back; f->vy = oy * out - uy * back;
                f->t = 0; f->life = 1.5f * apo_frand(s, 0.6f, 1.2f);
                f->spin = apo_frand(s, -2.4f, 2.4f); f->arm = apo_frand(s, 3.5f, 6.f);
            }
        }
        for (int k = c->nflakes - 1; k >= 0; k--) {
            apo_flake *f = &c->flakes[k];
            f->t += dt;
            if (f->t >= f->life) { c->flakes[k] = c->flakes[--c->nflakes]; continue; }
            f->x += f->vx * dt; f->y += f->vy * dt;
        }
        /* The pilot flies through untouched; a hull already frozen keeps the
         * longer timer. One glassy fall per sweep, not one per hull. */
        for (int j = 0; j < MAX_ENEMIES; j++) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || e->frozen > 0 || !hz_overlap(c->x, c->y, c->radius, e->x, e->y, e->radius)) continue;
            e->frozen = apo_frand(s, 1.3f, 3.4f) * (1.f + c->radius / 180.f);
            if (s->freeze_sfx_t <= 0) {
                s->freeze_sfx_t = 0.52f;
                sfx(s, SFX_FREEZE, apo_frand(s, 0.96f, 1.06f));
                sim_burst(s, e->x, e->y, gsg_rgb(179, 235, 255), 5, 40, 0.5f, 1);
            }
        }
        if (c->life <= 0 || c->x < -90 || c->x > W + 90 || c->y < -90 || c->y > H + 90) c->alive = 0;
    }
}

/* ---- eggs and nibblers --------------------------------------------------------- */
#define EGG_RADIUS 10.f
#define EGG_HITS 3.f
#define EGG_HATCH_TIME 13.f
#define NIB_GROW_TIME 2.6f
#define NIB_GROW_TIME_EARLY 3.6f
#define NIB_GROWN_RADIUS 8.f
#define NIB_START_RADIUS 2.f
#define NIB_SPEED 56.f
#define NIB_BITE_RANGE 14.f
#define NIB_HITS 3.f
#define NIB_DMG_ENEMY 14.f
#define NIB_DMG_PLAYER 6.f
#define NIB_BLOOD gsg_rgb(143, 41, 219)

static float early10(int e) { return clampf(e / 10.f, 0, 1); }
static float nib_player_damage(int e) { return NIB_DMG_PLAYER * (0.22f + 0.78f * early10(e)); }
static float nib_bite_cooldown(int e) { return 1.55f + (1.1f - 1.55f) * early10(e); }
static float nib_grow_time(int e) { return NIB_GROW_TIME_EARLY + (NIB_GROW_TIME - NIB_GROW_TIME_EARLY) * early10(e); }
static float nib_hp_at(float g)
{
    float r = NIB_START_RADIUS + (NIB_GROWN_RADIUS - NIB_START_RADIUS) * sqrtf(clampf(g, 0, 1));
    return NIB_HITS * (r / NIB_GROWN_RADIUS) * (r / NIB_GROWN_RADIUS);
}

/* Growing adds tissue on top of any wound; it never heals one. */
static void nib_set_grow(apo_nibbler *n, float g)
{
    n->grow = clampf(g, 0, 1);
    n->radius = NIB_START_RADIUS + (NIB_GROWN_RADIUS - NIB_START_RADIUS) * sqrtf(n->grow);
    float want = nib_hp_at(n->grow);
    if (want > n->max_hp) n->hp += want - n->max_hp;
    n->max_hp = want;
    n->hp = fminf(n->hp, n->max_hp);
}

static float egg_interval(apo_state *s)
{
    float late = clampf((s->p.echelon - 3.f) / 7.f, 0, 1);
    return apo_frand(s, 42.f - 36.f * late, 48.f - 38.f * late);
}

static void spawn_egg(apo_state *s)
{
    apo_egg *g = NULL;
    for (int i = 0; i < MAX_EGGS; i++) if (!s->eggs[i].alive) { g = &s->eggs[i]; break; }
    if (!g) return;
    float x = apo_frand(s, 40, W - 40), y = apo_frand(s, 40, H - 40);
    /* Not on top of the ship: a clutch is something you fly to. */
    if (lenf(x - s->p.x, y - s->p.y) < 80.f) { x = W - x; y = H - y; }
    memset(g, 0, sizeof *g);
    g->alive = 1;
    g->x = x; g->y = y;
    g->vx = apo_frand(s, -9, 9); g->vy = apo_frand(s, -9, 9);
    g->radius = EGG_RADIUS;
    g->hp = g->max_hp = EGG_HITS;
    g->phase = apo_frand(s, 0, TAU_F);
    g->rot = apo_frand(s, -0.25f, 0.25f);
    g->wobble = apo_frand(s, 0.7f, 1.5f);
    g->brood = (int16_t)(4 + (int)(apo_rand(s) % 5) + imin((int)(s->p.echelon / 25.f), 4));
}

static int nibbler_count(const apo_state *s)
{
    int n = 0;
    for (int i = 0; i < MAX_NIBBLERS; i++) n += s->nibblers[i].alive != 0;
    return n;
}

/* The shell gives way and the brood comes out as dots. */
static void hatch_egg(apo_state *s, apo_egg *g)
{
    sim_burst(s, g->x, g->y, gsg_rgb(89, 242, 128), 10, 62, 0.4f, 2);
    sim_burst(s, g->x, g->y, gsg_rgb(179, 255, 179), 4, 34, 0.3f, 1);
    sfx(s, SFX_EGG_HATCH, 1.f);
    int count = imin(g->brood, MAX_NIBBLERS - nibbler_count(s));
    for (int k = 0; k < count; k++) {
        apo_nibbler *n = NULL;
        for (int i = 0; i < MAX_NIBBLERS; i++) if (!s->nibblers[i].alive) { n = &s->nibblers[i]; break; }
        if (!n) break;
        float a = TAU_F * k / imax(1, count) + apo_frand(s, -0.18f, 0.18f), sp = apo_frand(s, 18, 40);
        memset(n, 0, sizeof *n);
        n->alive = 1;
        n->x = g->x; n->y = g->y;
        n->vx = cosf(a) * sp; n->vy = sinf(a) * sp;
        n->phase = apo_frand(s, 0, TAU_F);
        n->wobble = apo_frand(s, 0.8f, 1.6f);
        n->facing = a;
        n->grow_scale = apo_frand(s, 0.78f, 1.22f);
        n->max_hp = n->hp = nib_hp_at(0);
        n->radius = NIB_START_RADIUS;
        n->bite_cd_max = nib_bite_cooldown(s->p.echelon);
    }
    g->alive = 0;
}

static void step_eggs(apo_state *s)
{
    float dt = APO_DT;
    for (int i = 0; i < MAX_EGGS; i++) {
        apo_egg *g = &s->eggs[i];
        if (!g->alive) continue;
        int was_ripe = g->ripe;
        g->age += dt;
        g->flash = fmaxf(0, g->flash - dt * 5.f);
        /* It bobs in place more than it travels. */
        g->x += g->vx * dt + sinf(g->age * g->wobble + g->phase) * dt * 1.6f;
        g->y += g->vy * dt + cosf(g->age * g->wobble * 0.8f + g->phase) * dt * 1.6f;
        float k = expf(-0.6f * dt);
        g->vx *= k; g->vy *= k;
        g->ripe = g->age > EGG_HATCH_TIME - 2.5f;
        if (g->x < -20) g->x = W + 20; else if (g->x > W + 20) g->x = -20;
        if (g->y < -20) g->y = H + 20; else if (g->y > H + 20) g->y = -20;
        if (g->ripe && !was_ripe) sfx(s, SFX_EGG_RIPE, apo_frand(s, 0.94f, 1.05f));
        if (g->hp <= 0 || g->age >= EGG_HATCH_TIME) hatch_egg(s, g);
    }
}

static int nib_can_bite(const apo_nibbler *n, float d) { return n->grow >= 1.f && n->bite_cd <= 0 && d <= NIB_BITE_RANGE + n->radius; }
static void nib_bite(apo_nibbler *n) { n->bite_cd = n->bite_cd_max; n->mouth = 1.f; }
static void nib_hurt(apo_nibbler *n) { n->wounded = 1; n->blood = 1.f; n->flash = 1.f; }

static void step_nibblers(apo_state *s)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    int ech = p->echelon;
    float pr = 5.5f * player_scale(p);
    for (int i = MAX_NIBBLERS - 1; i >= 0; i--) {
        apo_nibbler *n = &s->nibblers[i];
        if (!n->alive) continue;
        /* It goes for whatever is nearest, alien or ship. */
        float tx = p->x, ty = p->y, best = p->alive ? (p->x - n->x) * (p->x - n->x) + (p->y - n->y) * (p->y - n->y) : 1e30f;
        int has = p->alive;
        for (int j = 0; j < MAX_ENEMIES; j++) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive) continue;
            float d = (e->x - n->x) * (e->x - n->x) + (e->y - n->y) * (e->y - n->y);
            if (d < best) { best = d; tx = e->x; ty = e->y; has = 1; }
        }
        n->age += dt;
        n->flash = fmaxf(0, n->flash - dt * 5.f);
        n->blood = fmaxf(0, n->blood - dt * 0.55f);
        n->drip_cd = fmaxf(0, n->drip_cd - dt);
        n->bite_cd = fmaxf(0, n->bite_cd - dt);
        n->bite_cd_max = nib_bite_cooldown(ech);
        if (n->grow < 1.f) {
            nib_set_grow(n, n->grow + dt / (nib_grow_time(ech) * n->grow_scale));
            float k = expf(-1.4f * dt);
            n->vx *= k; n->vy *= k;
            n->x += n->vx * dt; n->y += n->vy * dt;
            n->mouth = 0;
        } else {
            float dx = tx - n->x, dy = ty - n->y, dist = fmaxf(1.f, lenf(dx, dy));
            dx /= dist; dy /= dist;
            /* It swims, it does not dart. */
            float sw = sinf(n->age * n->wobble * 2.f + n->phase) * 8.f, k = dt * 1.8f;
            n->vx += (dx * NIB_SPEED - dy * sw - n->vx) * k;
            n->vy += (dy * NIB_SPEED + dx * sw - n->vy) * k;
            n->x += n->vx * dt; n->y += n->vy * dt;
            if (has && dist < NIB_BITE_RANGE + 10.f) {
                n->facing = lerp_angle(n->facing, atan2f(dy, dx), fminf(1.f, dt * 9.f));
                n->mouth = fminf(1.f, n->mouth + dt * 7.f);
            } else {
                n->mouth = fmaxf(0, n->mouth - dt * 4.f);
                if (n->vx * n->vx + n->vy * n->vy > 16.f) n->facing = lerp_angle(n->facing, atan2f(n->vy, n->vx), fminf(1.f, dt * 5.f));
            }
        }
        if (n->x < -16) n->x = W + 16; else if (n->x > W + 16) n->x = -16;
        if (n->y < -16) n->y = H + 16; else if (n->y > H + 16) n->y = -16;
        /* A wounded one bleeds for the rest of its life, a drip at a time. */
        if (n->wounded && n->drip_cd <= 0) {
            n->drip_cd = 0.18f * (0.75f + 0.5f * fmodf(n->phase * 0.318f, 1.f));
            part(s, n->x + apo_frand(s, -3, 3), n->y + n->radius * 1.05f, apo_frand(s, -7, 7), apo_frand(s, 26, 48), 0.7f, NIB_BLOOD, 1, 0);
        }
        if (n->grow < 1.f) continue;
        float dp = lenf(n->x - p->x, n->y - p->y);
        if (p->alive && dp <= pr + n->radius && nib_can_bite(n, dp)) {
            nib_bite(n);
            damage_player(s, nib_player_damage(ech), n->x, n->y);
            sim_burst(s, p->x, p->y, gsg_rgb(140, 255, 153), 3, 42, 0.24f, 1);
        }
        for (int j = MAX_ENEMIES - 1; j >= 0; j--) {
            apo_enemy *e = &s->enemies[j];
            if (!e->alive || !nib_can_bite(n, lenf(e->x - n->x, e->y - n->y))) continue;
            nib_bite(n);
            sim_burst(s, e->x, e->y, gsg_rgb(153, 31, 41), 4, 46, 0.3f, 1);
            hit_enemy(s, j, NIB_DMG_ENEMY, gsg_rgb(115, 255, 128), 1);
            break;
        }
    }
}

/* ---- shots against hazards ----------------------------------------------------- */
/* A railgun round crosses an egg or mouth for free; a piercing round spends a
 * point of penetration and 18% of its bite; anything else is spent. */
static int hazard_passes(apo_shot *b)
{
    if (!b->through && b->pierce <= 0) return 0;
    if (!b->through) { b->pierce--; b->dmg *= 0.82f; }
    return 1;
}

/* Returns 1 when the shot was spent on a hazard. Player fire (hostile 0) may
 * pass through eggs and mouths and scores 6 per mouth; alien fire is always
 * spent and never scores. Rocks stop both. */
static int hit_hazard(apo_state *s, apo_shot *b, int hostile)
{
    if (hit_rock(s, b)) return 1;
    for (int i = MAX_EGGS - 1; i >= 0; i--) {
        apo_egg *g = &s->eggs[i];
        int id = 0x100 + i + 1;
        if (!g->alive || b->last_hz == id || !hz_overlap(b->x, b->y, b->radius, g->x, g->y, g->radius)) continue;
        int passes = hostile ? 0 : hazard_passes(b);
        b->last_hz = (int16_t)id;
        g->hp -= 1.f;
        g->flash = 1.f;
        if (g->hp <= 0) hatch_egg(s, g);
        else {
            if (!hostile) sfx(s, SFX_HIT, 1.3f);
            sim_burst(s, b->x, b->y, gsg_rgb(102, 242, 128), 3, 42, 0.24f, 1);
        }
        if (!passes) return 1;
    }
    for (int i = MAX_NIBBLERS - 1; i >= 0; i--) {
        apo_nibbler *n = &s->nibblers[i];
        int id = 0x200 + i + 1;
        if (!n->alive || b->last_hz == id || !hz_overlap(b->x, b->y, b->radius, n->x, n->y, n->radius)) continue;
        int passes = hostile ? 0 : hazard_passes(b);
        b->last_hz = (int16_t)id;
        n->hp -= 1.f;
        nib_hurt(n);
        if (n->hp <= 0) {
            sim_burst(s, n->x, n->y, NIB_BLOOD, 10, 58, 0.38f, 2);
            sim_burst(s, n->x, n->y, gsg_rgb(82, 217, 102), 5, 46, 0.28f, 1);
            sfx(s, SFX_EXPLODE, 0.6f);
            if (!hostile) s->p.score += 6;
            n->alive = 0;
        } else {
            if (!hostile) sfx(s, SFX_HIT, 1.5f);
            sim_burst(s, b->x, b->y, NIB_BLOOD, 3, 38, 0.3f, 1);
        }
        if (!passes) return 1;
    }
    return 0;
}

/* ---- the field ------------------------------------------------------------------ */
/* Puts one hazard of the locale's kind on the field and returns how long to
 * wait before trying again. A calm locale still polls. */
static float spawn_hazard(apo_state *s, int kind)
{
    int n = 0;
    switch (kind) {
    case HZ_ASTEROIDS:
        if (asteroid_count(s) < asteroid_cap(s)) spawn_asteroid(s, apo_frand(s, 0, 1) < 0.55f ? 0 : 1);
        return apo_frand(s, 1.3f, 2.4f);
    case HZ_METEORS:
        for (int i = 0; i < MAX_METEORS; i++) n += s->meteors[i].alive != 0;
        if (n < MAX_METEORS) spawn_meteor(s);
        return apo_frand(s, 2.7f, 4.2f);
    case HZ_COMETS:
        for (int i = 0; i < MAX_COMETS; i++) n += s->comets[i].alive != 0;
        if (n < MAX_COMETS) spawn_comet(s);
        return apo_frand(s, 8.f, 12.f);
    case HZ_EGGS:
        for (int i = 0; i < MAX_EGGS; i++) n += s->eggs[i].alive != 0;
        if (n < MAX_EGGS) spawn_egg(s);
        return egg_interval(s);
    case HZ_LIGHTNING:
        if (bolt_count(s, 0) < MAX_STORM_BOLTS) spawn_storm_bolt(s);
        return apo_frand(s, 2.6f, 4.6f);
    }
    return 1.f;
}

static void clear_hazards(apo_state *s, float next)
{
    memset(s->asteroids, 0, sizeof s->asteroids);
    memset(s->meteors, 0, sizeof s->meteors);
    memset(s->comets, 0, sizeof s->comets);
    memset(s->eggs, 0, sizeof s->eggs);
    memset(s->nibblers, 0, sizeof s->nibblers);
    memset(s->bolts, 0, sizeof s->bolts);
    s->hazard_timer = next;
}

static void step_hazards(apo_state *s)
{
    s->freeze_sfx_t = fmaxf(0, s->freeze_sfx_t - APO_DT);
    s->hazard_timer -= APO_DT;
    if (s->hazard_timer <= 0) s->hazard_timer = spawn_hazard(s, hazard_kind(s));
    step_asteroids(s);
    step_meteors(s);
    step_comets(s);
    step_eggs(s);
    step_nibblers(s);
}
