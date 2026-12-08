/*
 * visitor.c - the friendly saucer, ported from Apolune 1K Visitor.gd and
 * World.gd's visiting saucer section (visitor_roll, helper_cap,
 * _step_visitor_rung, _spawn_visitor, _entry_point, _free_station,
 * _heal_helpers, _visitor_died, _separate_visitors, _step_one_visitor,
 * 3617-3801). Included by sim.c ahead of merchant.c. All state lives in
 * apo_state, and every roll uses the sim's own generator.
 *
 * A green pilot in a pale dome on a purple hull with pink gems. It holds a
 * station off the ship, picks the nearest alien itself and fires a slow,
 * heavy bolt; fifteen alien rounds bring it down, and it then sits out three
 * to six rungs before another may come.
 */
#define VISITOR_ARRIVE 0.28f
#define VISITOR_MIN_GAP 3
#define VISITOR_MAX_GAP 6
#define VIS_HOVER 44.f
#define VIS_SWAY 0.30f
#define VIS_SWAY_SPEED 0.8f
#define VIS_GAP 26.f
#define VIS_RADIUS 7.f
#define VIS_HITS 15.f
#define VIS_FIRE_CD 0.7f
#define VIS_BULLET_DMG 8.f
#define VIS_BULLET_SPEED 280.f
#define VIS_BULLET_LIFE 1.2f
#define VIS_ENTRY_MARGIN 6.f
#define VIS_ENTRY_SPREAD 0.07f
#define VIS_ENTRY_LEAN 0.16f

/* One saucer from echelon 0, two from 8 and three from 10. */
int helper_cap(int echelon) { return echelon >= 10 ? 3 : echelon >= 8 ? 2 : 1; }

int visitor_count(const apo_state *s)
{
    int n = 0;
    for (int i = 0; i < MAX_VISITORS; i++) n += s->visitors[i].alive != 0;
    return n;
}

/* The lowest station no saucer holds, so an arrival never lands on another
 * and nobody swaps places when one goes down. */
static int free_station(const apo_state *s)
{
    for (int slot = 0; slot < MAX_VISITORS; slot++) {
        int taken = 0;
        for (int i = 0; i < MAX_VISITORS; i++)
            if (s->visitors[i].alive && s->visitors[i].slot == slot) taken = 1;
        if (!taken) return slot;
    }
    return 0;
}

/* It flies in from just past the edge along its own station's bearing, so
 * the port saucer comes from port and the starboard pair from their quarter. */
static void entry_point(apo_state *s, int slot, float *ox, float *oy)
{
    apo_player *p = &s->p;
    float bearing = PI_F + TAU_F * slot / MAX_VISITORS;
    float lean = slot == 0 ? 0.f : VIS_ENTRY_LEAN;
    float a = bearing + lean + apo_frand(s, -VIS_ENTRY_SPREAD, VIS_ENTRY_SPREAD);
    float dx = cosf(a), dy = sinf(a), t = 1e9f;
    if (fabsf(dx) > 0.0001f) t = fminf(t, ((dx > 0 ? APO_W + VIS_ENTRY_MARGIN : -VIS_ENTRY_MARGIN) - p->x) / dx);
    if (fabsf(dy) > 0.0001f) t = fminf(t, ((dy > 0 ? APO_H + VIS_ENTRY_MARGIN : -VIS_ENTRY_MARGIN) - p->y) / dy);
    if (t > 1e8f) t = APO_H * 0.5f;
    *ox = p->x + dx * t;
    *oy = p->y + dy * t;
}

static void spawn_visitor(apo_state *s, int quiet)
{
    int i = 0;
    while (i < MAX_VISITORS && s->visitors[i].alive) i++;
    if (i >= MAX_VISITORS) return;
    apo_visitor *v = &s->visitors[i];
    int slot = free_station(s);
    memset(v, 0, sizeof *v);
    entry_point(s, slot, &v->x, &v->y);
    v->alive = 1;
    v->slot = slot;
    v->station = PI_F + TAU_F * slot / MAX_VISITORS;
    v->hp = VIS_HITS;
    v->fire_cd = VIS_FIRE_CD * 0.5f;
    v->aim_y = -1.f;
    if (!quiet) sfx(s, SFX_VISITOR, 1.f);
}

/* One rung, as the escort sees it: count down the rungs it sits out, then
 * roll to arrive while there is room under the cap. A saucer on the field
 * never leaves on a timer. Survivors come out of the jump whole. */
static void visitor_rung(apo_state *s)
{
    for (int i = 0; i < MAX_VISITORS; i++)
        if (s->visitors[i].alive) s->visitors[i].hp = VIS_HITS;
    s->visitor_wait = imax(0, s->visitor_wait - 1);
    if (s->visitor_wait > 0) return;
    if (visitor_count(s) >= helper_cap(s->p.echelon)) return;
    if (apo_frand(s, 0, 1) <= VISITOR_ARRIVE) spawn_visitor(s, 0);
}

static void visitor_died(apo_state *s, apo_visitor *v)
{
    sim_burst(s, v->x, v->y, gsg_rgb(217, 115, 255), 12, 72.f, 0.45f, 1);
    sim_burst(s, v->x, v->y, gsg_rgb(89, 209, 102), 5, 50.f, 0.35f, 1);
    sfx(s, SFX_EXPLODE, 1.35f);
    v->alive = 0;
    s->visitor_wait = VISITOR_MIN_GAP + (int)(apo_rand(s) % (VISITOR_MAX_GAP - VISITOR_MIN_GAP + 1));
}

static float wrap_d(float d, float span)
{
    while (d > span * 0.5f) d -= span;
    while (d < -span * 0.5f) d += span;
    return d;
}

/* No two saucers share the same air, from the frame they arrive: a crowded
 * pair is pushed apart by half the overlap each, the shorter way round the
 * arena, and the part of their velocity closing the gap is spent. */
static void separate_visitors(apo_state *s)
{
    for (int a = 0; a < MAX_VISITORS; a++) {
        apo_visitor *va = &s->visitors[a];
        if (!va->alive) continue;
        for (int b = a + 1; b < MAX_VISITORS; b++) {
            apo_visitor *vb = &s->visitors[b];
            if (!vb->alive) continue;
            float dx = wrap_d(vb->x - va->x, APO_W), dy = wrap_d(vb->y - va->y, APO_H), dist = lenf(dx, dy);
            if (dist >= VIS_GAP) continue;
            if (dist < 0.01f) { dx = cosf(va->station); dy = sinf(va->station); dist = 1.f; }
            float nx = dx / dist, ny = dy / dist, push = (VIS_GAP - dist) * 0.5f;
            va->x -= nx * push; va->y -= ny * push;
            vb->x += nx * push; vb->y += ny * push;
            float closing = (vb->vx - va->vx) * nx + (vb->vy - va->vy) * ny;
            if (closing < 0) {
                va->vx += nx * closing * 0.5f; va->vy += ny * closing * 0.5f;
                vb->vx -= nx * closing * 0.5f; vb->vy -= ny * closing * 0.5f;
            }
        }
    }
}

static void step_one_visitor(apo_state *s, apo_visitor *v)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    v->age += dt;
    v->flash = fmaxf(0, v->flash - dt * 6.f);
    v->fire_cd = fmaxf(0, v->fire_cd - dt);
    /* Station off the ship's flank on a squat ellipse, swaying a little. */
    float ang = v->station + sinf(v->age * VIS_SWAY_SPEED) * VIS_SWAY;
    float hx = p->x + cosf(ang) * VIS_HOVER, hy = p->y + sinf(ang) * VIS_HOVER * 0.72f;
    float k = fminf(1.f, dt * 6.f);
    v->vx += ((hx - v->x) * 3.6f - v->vx) * k;
    v->vy += ((hy - v->y) * 3.6f - v->vy) * k;
    float sp = lenf(v->vx, v->vy);
    if (sp > 300.f) { v->vx *= 300.f / sp; v->vy *= 300.f / sp; }
    v->x += v->vx * dt;
    v->y += v->vy * dt;
    if (v->x < -8.f) v->x += APO_W; else if (v->x > APO_W + 8.f) v->x -= APO_W;
    if (v->y < -8.f) v->y += APO_H; else if (v->y > APO_H + 8.f) v->y -= APO_H;
    /* Nearest alien, chosen here: the saucer picks its own target. */
    int t = -1;
    float best = 1e18f;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        apo_enemy *e = &s->enemies[i];
        if (!e->alive) continue;
        float d = (e->x - v->x) * (e->x - v->x) + (e->y - v->y) * (e->y - v->y);
        if (d < best) { best = d; t = i; }
    }
    if (t >= 0 && s->warp_t == 0) {
        float ax = s->enemies[t].x - v->x, ay = s->enemies[t].y - v->y, al = lenf(ax, ay);
        if (al > 0.1f) { v->aim_x = ax / al; v->aim_y = ay / al; }
        if (v->fire_cd <= 0) {
            v->fire_cd = VIS_FIRE_CD;
            v->flash = 1.f;
            v->shots++;
            apo_shot *b = new_pshot(s);
            if (b) {
                b->x = v->x; b->y = v->y;
                b->vx = v->aim_x * VIS_BULLET_SPEED;
                b->vy = v->aim_y * VIS_BULLET_SPEED;
                b->dmg = VIS_BULLET_DMG;
                b->kind = WK_BOLT;
                b->color = gsg_rgb(235, 133, 255);
                b->life = b->max_life = VIS_BULLET_LIFE;
                b->radius = 1.6f;
                b->src = -1;     /* it aims itself: it opens no crate */
            }
            sfx(s, SFX_SHOT, 1.35f);
        }
    }
    /* Alien fire takes it down: fifteen rounds and it is off the field. */
    for (int i = 0; i < MAX_EBULLETS; i++) {
        apo_shot *b = &s->eshots[i];
        if (!b->alive || b->returning) continue;
        if (lenf(b->x - v->x, b->y - v->y) > VIS_RADIUS + 2.f) continue;
        b->alive = 0;
        sim_burst(s, b->x, b->y, gsg_rgb(217, 140, 255), 3, 34.f, 0.22f, 1);
        v->hp -= 1.f;
        v->flash = 1.f;
        if (v->hp <= 0) { visitor_died(s, v); return; }
    }
}

static void step_visitors(apo_state *s)
{
    for (int i = MAX_VISITORS - 1; i >= 0; i--)
        if (s->visitors[i].alive) step_one_visitor(s, &s->visitors[i]);
    separate_visitors(s);
}
