/*
 * draw.c - rendering at the 480x270 design resolution: locale backdrops,
 * procedural hulls for the ship and the swarm, fire, drops, HUD.
 */
#include "apo.h"


uint16_t rgb565(rgb8 c) { return gsg_rgb(c.r, c.g, c.b); }

uint16_t hsv565(float h, float s, float v)
{
    h = fmodf(h, 1.f);
    if (h < 0) h += 1.f;
    float r, g, b, f = h * 6.f, p = v * (1 - s), q, t;
    int i = (int)f;
    f -= i;
    q = v * (1 - s * f);
    t = v * (1 - s * (1 - f));
    switch (i % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return gsg_rgb((uint8_t)(clampf(r, 0, 1) * 255), (uint8_t)(clampf(g, 0, 1) * 255), (uint8_t)(clampf(b, 0, 1) * 255));
}

uint16_t mix565(uint16_t a, uint16_t b, float t) { return gsgfx_blend(a, b, (int)(clampf(t, 0, 1) * 255)); }

static uint16_t mul565(uint16_t c, float kr, float kg, float kb)
{
    int r = (int)(((c >> 11) & 31) * kr), g = (int)(((c >> 5) & 63) * kg), b = (int)((c & 31) * kb);
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (b > 31) b = 31;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* ---- primitives --------------------------------------------------------------- */
void poly_fill(gsgfx *g, const float *xy, int n, uint16_t c, int a)
{
    if (n < 3) return;
    float miny = 1e9f, maxy = -1e9f;
    for (int i = 0; i < n; i++) {
        if (xy[i * 2 + 1] < miny) miny = xy[i * 2 + 1];
        if (xy[i * 2 + 1] > maxy) maxy = xy[i * 2 + 1];
    }
    int y0 = (int)ceilf(miny - 0.5f), y1 = (int)floorf(maxy - 0.5f);
    if (y0 < 0) y0 = 0;
    if (y1 >= g->h) y1 = g->h - 1;
    float xs[32];
    for (int y = y0; y <= y1; y++) {
        float sy = y + 0.5f;
        int k = 0;
        for (int i = 0, j = n - 1; i < n && k < 32; j = i++) {
            float ay = xy[i * 2 + 1], by = xy[j * 2 + 1];
            if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) {
                float ax = xy[i * 2], bx = xy[j * 2];
                xs[k++] = ax + (sy - ay) / (by - ay) * (bx - ax);
            }
        }
        for (int i = 1; i < k; i++) {
            float v = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; j--; }
            xs[j + 1] = v;
        }
        for (int i = 0; i + 1 < k; i += 2) {
            int x0 = (int)ceilf(xs[i] - 0.5f), x1 = (int)floorf(xs[i + 1] - 0.5f);
            if (x0 < 0) x0 = 0;
            if (x1 >= g->w) x1 = g->w - 1;
            uint16_t *row = g->fb + y * g->pitch;
            if (a >= 255) for (int x = x0; x <= x1; x++) row[x] = c;
            else for (int x = x0; x <= x1; x++) row[x] = gsgfx_blend(row[x], c, a);
        }
    }
}

void line_a(gsgfx *g, float x0, float y0, float x1, float y1, uint16_t c, int a)
{
    float dx = x1 - x0, dy = y1 - y0;
    int n = (int)(fmaxf(fabsf(dx), fabsf(dy))) + 1;
    if (n > 2000) return;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n;
        gsgfx_pixel_a(g, (int)floorf(x0 + dx * t), (int)floorf(y0 + dy * t), c, a);
    }
}

static void line_add(gsgfx *g, float x0, float y0, float x1, float y1, uint16_t c)
{
    float dx = x1 - x0, dy = y1 - y0;
    int n = (int)(fmaxf(fabsf(dx), fabsf(dy))) + 1;
    if (n > 2000) return;
    for (int i = 0; i <= n; i++) {
        float t = (float)i / n;
        gsgfx_pixel_add(g, (int)floorf(x0 + dx * t), (int)floorf(y0 + dy * t), c);
    }
}

static void arc_a(gsgfx *g, float cx, float cy, float r, float a0, float a1, uint16_t c, int a)
{
    int n = (int)(fabsf(a1 - a0) * r) + 4;
    if (n > 800) n = 800;
    for (int i = 0; i <= n; i++) {
        float t = a0 + (a1 - a0) * i / n;
        gsgfx_pixel_a(g, (int)floorf(cx + cosf(t) * r), (int)floorf(cy + sinf(t) * r), c, a);
    }
}

static void square(gsgfx *g, float x, float y, int size, uint16_t c, int a)
{
    gsgfx_rect(g, (int)floorf(x) - size / 2, (int)floorf(y) - size / 2, size, size, c, a);
}

static void draw_nose_tools(apo_state *s, gsgfx *g);
static void draw_visitor(gsgfx *g, const apo_visitor *v);

#include "font57.inc"

int pf_width(const char *str, int scale)
{
    int n = (int)strlen(str);
    return n ? (n * 6 - 1) * scale : 0;
}

void pf_text(gsgfx *g, int x, int y, int scale, uint16_t c, const char *str)
{
    for (; *str; str++, x += 6 * scale) {
        int ch = (unsigned char)*str;
        if (ch < 32 || ch > 127) continue;
        const uint8_t *rows = FONT57[ch - 32];
        for (int r = 0; r < 7; r++)
            for (int b = 0; b < 5; b++)
                if (rows[r] & (0x10 >> b)) gsgfx_rect(g, x + b * scale, y + r * scale, scale, scale, c, 255);
    }
}

void text_shadow(gsgfx *g, int x, int y, int scale, uint16_t c, const char *str)
{
    pf_text(g, x + scale, y + scale, scale, gsg_rgb(0, 0, 0), str);
    pf_text(g, x, y, scale, c, str);
}

/* "A NAME 07": button, gun name, then its keypad # code a shade dimmer. */
static void gun_line(gsgfx *g, int x, int y, char button, int w, uint16_t c)
{
    char buf[48];
    snprintf(buf, sizeof buf, "%c %s", button, APO_WEAPONS[w].name);
    text_shadow(g, x, y, 1, c, buf);
    int cx = x + pf_width(buf, 1) + 7;
    snprintf(buf, sizeof buf, "%02d", w + 1);
    text_shadow(g, cx, y, 1, gsgfx_scale(c, 150), buf);
}

void text_center(gsgfx *g, int y, int scale, uint16_t c, const char *str)
{
    text_shadow(g, (g->w - pf_width(str, scale)) / 2, y, scale, c, str);
}

/* Transform local points by scale, rotation and position into world space. */
static void xform(const float *src, int n, float sx, float sy, float ang, float px, float py, float *dst)
{
    float c = cosf(ang), s = sinf(ang);
    for (int i = 0; i < n; i++) {
        float x = src[i * 2] * sx, y = src[i * 2 + 1] * sy;
        dst[i * 2] = px + x * c - y * s;
        dst[i * 2 + 1] = py + x * s + y * c;
    }
}

static void outline(gsgfx *g, const float *xy, int n, uint16_t c, int a)
{
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        line_a(g, xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], c, a);
    }
}

static void lpt(float lx, float ly, float sc, float ang, float px, float py, float *ox, float *oy)
{
    float c = cosf(ang), s = sinf(ang);
    *ox = px + (lx * c - ly * s) * sc;
    *oy = py + (lx * s + ly * c) * sc;
}

/* ---- backdrop ------------------------------------------------------------------ */
void draw_backdrop(apo_state *s, gsgfx *g, int biome, float cam_x, float cam_y)
{
    const apo_biome *b = &APO_BIOMES[biome % APO_BIOME_COUNT];
    uint16_t top = rgb565(b->top), bot = rgb565(b->bottom);
    for (int y = 0; y < APO_H; y++) {
        uint16_t c = mix565(top, bot, (float)y / APO_H);
        uint16_t *row = g->fb + y * g->pitch;
        for (int x = 0; x < APO_W; x++) row[x] = c;
    }
    float t = s->elapsed;
    float beat = 0.5f + 0.5f * sinf(t * PI_F);  /* the 120 bpm loop, one pulse per beat */
    uint16_t cloud = rgb565(b->cloud);
    /* Soft nebula: large dim discs give every locale its own air. */
    for (int i = 0; i < 6; i++) {
        uint32_t h = (uint32_t)biome * 977u + (uint32_t)i * 131u;
        float x = fmodf(hashf(h) * 600.f - cam_x * 0.06f + t * 2.f, 600.f) - 60.f;
        float y = hashf(h + 7) * 300.f - 15.f - cam_y * 0.06f;
        int r = 30 + (int)(hashf(h + 3) * 60);
        /* Concentric layers fade the cloud out toward its rim. */
        for (int k = 4; k >= 1; k--) gsgfx_disc(g, (int)x, (int)y, r * k / 4, cloud, 9);
    }
    for (int li = 0; li < b->nlayers; li++) {
        const apo_layer *L = &b->layers[li];
        uint16_t c = rgb565(L->color);
        float par = L->depth;
        int n = L->count;
        for (int i = 0; i < n; i++) {
            uint32_t h = (uint32_t)biome * 7919u + (uint32_t)li * 104729u + (uint32_t)i * 2654435761u;
            float bx = hashf(h) * (APO_W + 40), by = hashf(h + 1) * (APO_H + 40);
            float drift = t * (4.f + 10.f * par);
            float x = fmodf(bx - cam_x * par * 0.25f - drift + 4000.f, (float)(APO_W + 40)) - 20.f;
            float y = fmodf(by - cam_y * par * 0.25f + 4000.f, (float)(APO_H + 40)) - 20.f;
            float sz = L->size * (0.6f + 0.8f * hashf(h + 2));
            int a = (int)(L->alpha * (0.75f + 0.25f * beat));
            switch (L->kind) {
            case L_DOT:
                if (sz >= 1.5f) gsgfx_rect(g, (int)x, (int)y, 2, 2, c, a);
                else gsgfx_pixel_a(g, (int)x, (int)y, c, a);
                break;
            case L_ROCK: case L_SHARD: {
                float pts[16];
                int m = L->kind == L_ROCK ? 7 : 3;
                float rot = hashf(h + 5) * TAU_F + t * 0.1f * (hashf(h + 6) - 0.5f);
                for (int k = 0; k < m; k++) {
                    float ang = rot + TAU_F * k / m, rr = sz * (0.65f + 0.35f * hashf(h + 10 + k));
                    if (L->kind == L_SHARD && k == 0) rr *= 1.8f;
                    pts[k * 2] = x + cosf(ang) * rr;
                    pts[k * 2 + 1] = y + sinf(ang) * rr;
                }
                poly_fill(g, pts, m, c, a);
                outline(g, pts, m, mul565(c, 1.4f, 1.4f, 1.4f), a / 2);
                break;
            }
            case L_DUST: case L_GLOW: {
                /* Soft puffs: stacked discs fade toward the rim instead of reading as coins. */
                int rr = (int)(sz * (L->kind == L_GLOW ? 3.f : 2.f)) + 1;
                int aa = a / 6 + 3;
                for (int k = 3; k >= 1; k--) gsgfx_disc(g, (int)x, (int)y, rr * k / 3, c, aa);
                break;
            }
            case L_BUBBLE:
                gsgfx_circle(g, (int)x, (int)(fmodf(y - t * 12.f * par + 4000.f, APO_H + 40.f) - 20), (int)sz + 1, c);
                break;
            case L_BAND: {
                float yy = (float)i / n * APO_H + sinf(t * 0.2f + i) * 4.f - cam_y * par * 0.1f;
                gsgfx_rect(g, 0, (int)yy, APO_W, (int)(sz * 0.5f) + 1, c, a / 3);
                break;
            }
            case L_STREAK:
                line_a(g, x, y, x + sz * 2.f, y, c, a);
                break;
            case L_RIDGE: {
                if (i > 0) break;
                float base = APO_H - sz;
                for (int xx = 0; xx < APO_W; xx += 2) {
                    float hgt = sz * (0.6f + 0.4f * sinf((xx + cam_x * par) * 0.03f + biome) * sinf((xx + cam_x * par) * 0.011f));
                    gsgfx_rect(g, xx, (int)(base + sz - hgt), 2, (int)hgt + 1, c, L->alpha);
                }
                break;
            }
            case L_PLANET:
                if (i > 0) break;
                {
                    int r = sz < 4 ? 3 : (int)sz;
                    int px = 340 - (int)(cam_x * 0.03f), py = 80 - (int)(cam_y * 0.03f);
                    gsgfx_disc(g, px, py, r, c, 255);
                    gsgfx_disc(g, px - r / 4, py - r / 4, r * 3 / 4, mul565(c, 1.3f, 1.3f, 1.3f), 60);
                    if (sz < 4) gsgfx_glow(g, px, py, 10, gsg_rgb(90, 140, 255));
                }
                break;
            case L_RING:
                if (i > 2) break;
                arc_a(g, 340 - cam_x * 0.03f, 80 - cam_y * 0.03f, sz * (1.4f + 0.35f * i), 0, TAU_F, c, a / 2);
                break;
            }
        }
    }
}

/* ---- hulls ---------------------------------------------------------------------- */
void draw_player_ship(gsgfx *g, float px, float py, float angle, int level, float s, float flash, int thrust, float t)
{
    int tier = player_tier(level);
    float hue = fmodf(0.44f + level * 0.014f, 1.f);
    uint16_t dark = hsv565(hue, 0.58f, 0.50f), mid = hsv565(hue, 0.5f, 0.72f), edge = hsv565(hue, 0.32f, 0.98f);
    if (flash > 0) {
        mid = mix565(mid, gsg_rgb(255, 128, 115), fminf(1, flash * 2));
        edge = mix565(edge, gsg_rgb(255, 255, 255), fminf(1, flash * 2));
    }
    float fx = cosf(angle), fy = sinf(angle);
    float eng[8];
    int ne = player_engines(tier, eng);
    if (thrust) {
        float flick = 0.7f + 0.3f * sinf(t * 34.f);
        for (int i = 0; i < ne; i++) {
            float ax, ay;
            lpt(eng[i * 2], eng[i * 2 + 1], s, angle, px, py, &ax, &ay);
            float flame = (6.f + fabsf(eng[i * 2 + 1]) * 0.35f) * s * flick;
            float tri[6] = {ax - fy * 2.2f * s, ay + fx * 2.2f * s, ax + fy * 2.2f * s, ay - fx * 2.2f * s, ax - fx * flame, ay - fy * flame};
            poly_fill(g, tri, 3, gsg_rgb(90, 217, 255), 190);
            line_add(g, ax, ay, ax - fx * flame * 1.5f, ay - fy * flame * 1.5f, gsg_rgb(120, 130, 140));
        }
    }
    float panels[8 * 16], w[32];
    int counts[8];
    int np = player_panels(tier, panels, counts);
    uint16_t pc = mul565(dark, 1.15f, 1.15f, 1.2f);
    for (int i = 0; i < np; i++) {
        xform(panels + i * 16, counts[i], s, s, angle, px, py, w);
        poly_fill(g, w, counts[i], pc, 245);
        outline(g, w, counts[i], mid, 180);
    }
    float body[32];
    int nb = player_hull_points(tier, body);
    xform(body, nb, s, s, angle, px, py, w);
    poly_fill(g, w, nb, dark, 255);
    outline(g, w, nb, mid, 255);
    float lines[64];
    int nl = player_detail_lines(tier, lines);
    for (int i = 0; i < nl; i++) {
        float ax, ay, bx, by;
        lpt(lines[i * 4], lines[i * 4 + 1], s, angle, px, py, &ax, &ay);
        lpt(lines[i * 4 + 2], lines[i * 4 + 3], s, angle, px, py, &bx, &by);
        line_a(g, ax, ay, bx, by, edge, 255);
    }
    float ca, cb, cx, cy, nx, ny;
    player_canopy(tier, &ca, &cb);
    lpt(ca, 0, s, angle, px, py, &cx, &cy);
    lpt(cb, 0, s, angle, px, py, &nx, &ny);
    line_a(g, cx, cy, nx, ny, edge, 255);
    square(g, cx, cy, 2, gsg_rgb(255, 242, 178), 242);
    if (tier >= 3) {
        for (int side = -1; side <= 1; side += 2) {
            float mx, my;
            lpt(2.f + tier * 0.3f, 4.f * side + side * tier * 0.4f, s, angle, px, py, &mx, &my);
            gsgfx_disc(g, (int)mx, (int)my, 1, gsg_rgb(158, 173, 194), 255);
        }
    }
}

static void draw_enemy(gsgfx *g, const apo_enemy *e)
{
    uint16_t base = hsv565(e->hue, e->sat, e->kind == EK_DRONE ? 0.98f : e->bri);
    if (e->flash > 0) base = mix565(base, gsg_rgb(255, 255, 255), e->flash);
    if (e->frozen > 0) base = mix565(base, gsg_rgb(56, 158, 255), 0.94f);
    if (e->stun > 0) base = mix565(base, gsg_rgb(205, 158, 255), 0.5f);
    uint16_t shell = mul565(base, 0.34f, 0.30f, 0.44f);
    uint16_t plate = mul565(base, 0.55f, 0.5f, 0.62f);
    uint16_t inner = mul565(base, 0.78f, 0.72f, 0.82f);
    float ang = e->facing + sinf(e->age * 2.f + e->phase) * 0.07f;
    float r = e->radius;
    float pan[8 * 16], w[32];
    int counts[8];
    int np = enemy_panels(e->kind, pan, counts);
    for (int i = 0; i < np; i++) {
        xform(pan + i * 16, counts[i], r * e->hull_len, r * e->hull_wid * e->wing_span, ang, e->x, e->y, w);
        poly_fill(g, w, counts[i], plate, 242);
        outline(g, w, counts[i], base, 255);
    }
    float fit[16], fit2[16];
    int nf = fitting_shape(e->wing_style, fit);
    for (int i = 0; i < nf; i++) { fit2[i * 2] = fit[(nf - 1 - i) * 2]; fit2[i * 2 + 1] = -fit[(nf - 1 - i) * 2 + 1]; }
    xform(fit, nf, r * e->hull_len, r * e->hull_wid * e->wing_span, ang, e->x, e->y, w);
    poly_fill(g, w, nf, plate, 242);
    outline(g, w, nf, base, 200);
    xform(fit2, nf, r * e->hull_len, r * e->hull_wid * e->wing_span, ang, e->x, e->y, w);
    poly_fill(g, w, nf, plate, 242);
    outline(g, w, nf, base, 200);
    float body[24];
    int nb = enemy_hull_shape(e->kind, e->sides, e->phase, body);
    xform(body, nb, r * e->hull_len, r * e->hull_wid, ang, e->x, e->y, w);
    poly_fill(g, w, nb, shell, 242);
    float core[24];
    xform(body, nb, r * e->hull_len * 0.56f, r * e->hull_wid * 0.56f, ang, e->x, e->y, core);
    poly_fill(g, core, nb, inner, 242);
    outline(g, w, nb, base, 255);
    float trim[24];
    int nt = enemy_trim(e->kind, trim);
    for (int i = 0; i < nt; i++) {
        float ax, ay, bx, by;
        lpt(trim[i * 4] * e->hull_len, trim[i * 4 + 1] * e->hull_wid, r, ang, e->x, e->y, &ax, &ay);
        lpt(trim[i * 4 + 2] * e->hull_len, trim[i * 4 + 3] * e->hull_wid, r, ang, e->x, e->y, &bx, &by);
        line_a(g, ax, ay, bx, by, base, 255);
    }
    if (e->hull_tier >= 1)
        for (int sd = -1; sd <= 1; sd += 2) {
            float ax, ay, bx, by;
            lpt(-1.f, 0.35f * sd, r, ang, e->x, e->y, &ax, &ay);
            lpt(-1.5f, 0.62f * sd, r, ang, e->x, e->y, &bx, &by);
            line_a(g, ax, ay, bx, by, base, 255);
        }
    if (e->hull_tier >= 2)
        for (int sd = -1; sd <= 1; sd += 2) {
            float ax, ay, bx, by;
            lpt(0.95f, 0.5f * sd, r, ang, e->x, e->y, &ax, &ay);
            lpt(1.35f, 0.78f * sd, r, ang, e->x, e->y, &bx, &by);
            line_a(g, ax, ay, bx, by, base, 255);
        }
    uint16_t accent = mix565(hsv565(e->accent_hue, 0.55f, 1.f), gsg_rgb(255, 255, 255), 0.25f);
    if (e->flash > 0) accent = mix565(accent, gsg_rgb(255, 255, 255), e->flash);
    float ax, ay, bx, by;
    switch (e->paint_style) {
    case 0:
        lpt(0.55f * e->hull_len, 0, r, ang, e->x, e->y, &ax, &ay);
        lpt(-0.72f * e->hull_len, 0, r, ang, e->x, e->y, &bx, &by);
        line_a(g, ax, ay, bx, by, accent, 255);
        break;
    case 1:
        for (int sd = -1; sd <= 1; sd += 2) {
            lpt(0.45f * e->hull_len, 0.28f * e->hull_wid * sd, r, ang, e->x, e->y, &ax, &ay);
            lpt(-0.55f * e->hull_len, 0.42f * e->hull_wid * sd, r, ang, e->x, e->y, &bx, &by);
            line_a(g, ax, ay, bx, by, accent, 255);
        }
        break;
    case 2:
        lpt(-0.15f * e->hull_len, -0.55f * e->hull_wid, r, ang, e->x, e->y, &ax, &ay);
        lpt(-0.15f * e->hull_len, 0.55f * e->hull_wid, r, ang, e->x, e->y, &bx, &by);
        line_a(g, ax, ay, bx, by, accent, 255);
        break;
    case 3:
        for (int sd = -1; sd <= 1; sd += 2) {
            lpt(0, 0.47f * e->hull_wid * sd, r, ang, e->x, e->y, &ax, &ay);
            square(g, ax, ay, 2, accent, 255);
        }
        break;
    default: break;
    }
    lpt(0.28f * e->hull_len, 0, r, ang, e->x, e->y, &ax, &ay);
    square(g, ax, ay, 2, mix565(base, gsg_rgb(255, 255, 255), 0.6f), 255);
    if (e->kind == EK_ORBITER || e->kind == EK_DISC) arc_a(g, e->x, e->y, r * 1.28f, e->rot, e->rot + TAU_F, base, 140);
    if (e->kind == EK_LINKER) arc_a(g, e->x, e->y, r * 1.3f, e->rot, e->rot + 1.6f, gsg_rgb(255, 242, 255), 230);
    if (e->kind == EK_BROOD)
        for (int i = 0; i < 4; i++) {
            float a = e->rot * 0.6f + TAU_F * i / 4.f;
            square(g, e->x + cosf(a) * r * 1.18f, e->y + sinf(a) * r * 1.18f, 2, mix565(base, gsg_rgb(255, 204, 128), 0.55f), 255);
        }
    if (e->kind == EK_MINER) arc_a(g, e->x, e->y, r * 1.32f, e->rot, e->rot + 2.2f, gsg_rgb(255, 204, 115), 178);
    if (e->frozen > 0) {
        poly_fill(g, w, nb, gsg_rgb(56, 173, 255), 80);
        arc_a(g, e->x, e->y, r * 1.18f, e->age * 0.45f, e->age * 0.45f + 4.8f, gsg_rgb(163, 224, 255), 216);
    }
    if (e->dot_t > 0) gsgfx_pixel_add(g, (int)(e->x + sinf(e->age * 9) * r * 0.5f), (int)(e->y + cosf(e->age * 7) * r * 0.5f), gsg_rgb(140, 255, 70));
    if (e->max_hp > 30.f && e->hp < e->max_hp) {
        float bw = r * 1.6f;
        gsgfx_rect(g, (int)(e->x - bw * 0.5f), (int)(e->y - r - 5), (int)bw, 1, gsg_rgb(64, 13, 26), 230);
        gsgfx_rect(g, (int)(e->x - bw * 0.5f), (int)(e->y - r - 5), (int)(bw * clampf(e->hp / e->max_hp, 0, 1)), 1, gsg_rgb(255, 115, 89), 242);
    }
}

static void draw_shot(gsgfx *g, const apo_shot *b, int hostile)
{
    float sp = sqrtf(b->vx * b->vx + b->vy * b->vy);
    float ux = sp > 0 ? b->vx / sp : 1, uy = sp > 0 ? b->vy / sp : 0;
    int r = (int)(b->radius + 0.5f);
    switch (b->kind) {
    case WK_LASER: case WK_RAIL: case WK_ION: case WK_FLECHETTE: {
        float len = b->kind == WK_RAIL ? 14.f : 7.f;
        line_add(g, b->x - ux * len, b->y - uy * len, b->x, b->y, b->color);
        gsgfx_pixel(g, (int)b->x, (int)b->y, gsg_rgb(255, 255, 255));
        break;
    }
    case WK_ORB: case WK_TORPEDO: case WK_BOMB: case WK_STICKY: case WK_GRENADE: case WK_BARREL: case WK_NAPALM: case WK_ACID: case WK_GLOB: case WK_SQUID:
        gsgfx_glow(g, (int)b->x, (int)b->y, r + 3, mul565(b->color, 0.5f, 0.5f, 0.5f));
        gsgfx_disc(g, (int)b->x, (int)b->y, r, b->color, 230);
        gsgfx_disc(g, (int)b->x, (int)b->y, r / 2, gsg_rgb(255, 255, 255), 200);
        if (b->kind == WK_BOMB && b->fuse > 0 && ((int)(b->fuse * 12) & 1)) gsgfx_circle(g, (int)b->x, (int)b->y, r + 3, gsg_rgb(255, 80, 60));
        break;
    case WK_WAVE:
        arc_a(g, b->x, b->y, b->radius, atan2f(uy, ux) - 1.1f, atan2f(uy, ux) + 1.1f, b->color, (int)(255 * clampf(b->life / b->max_life, 0.2f, 1)));
        break;
    case WK_FLAME:
        gsgfx_disc(g, (int)b->x, (int)b->y, r, mix565(gsg_rgb(255, 240, 160), b->color, 1.f - b->life / b->max_life), 160);
        break;
    case WK_MISSILE:
        line_a(g, b->x - ux * 4, b->y - uy * 4, b->x, b->y, hostile ? b->color : gsg_rgb(230, 230, 230), 255);
        gsgfx_pixel(g, (int)b->x, (int)b->y, b->color);
        gsgfx_pixel_add(g, (int)(b->x - ux * 5), (int)(b->y - uy * 5), gsg_rgb(255, 160, 60));
        break;
    case WK_SAW: {
        float a = b->life * 20.f;
        for (int k = 0; k < 3; k++) line_add(g, b->x, b->y, b->x + cosf(a + k * 2.09f) * (r + 1), b->y + sinf(a + k * 2.09f) * (r + 1), b->color);
        break;
    }
    default:
        if (hostile) {
            gsgfx_disc(g, (int)b->x, (int)b->y, r, b->color, 255);
            gsgfx_pixel(g, (int)b->x, (int)b->y, gsg_rgb(255, 240, 240));
        } else {
            line_add(g, b->x - ux * 3, b->y - uy * 3, b->x, b->y, b->color);
            gsgfx_rect(g, (int)b->x - (r > 1), (int)b->y - (r > 1), r > 1 ? 2 : 1, r > 1 ? 2 : 1, b->color, 255);
        }
        break;
    }
}

/* Drops as Pickup.gd draws them: chips of three pixels, a 9 px ward, a 13 px
 * super nanite cross and a spinning coin. `spin` runs at 2 rad/s from a random
 * start, so it stands in for each drop's own phase. Over its last 3 s a drop
 * flickers out. */
static void draw_pickup(gsgfx *g, const apo_pickup *k, float t)
{
    float fade = !k->vacuum && k->age > 11.f ? 0.35f + 0.65f * fabsf(sinf((14.f - k->age) * 12.f)) : 1.f;
    int a = (int)(255 * fade);
    int x = (int)floorf(k->x), y = (int)floorf(k->y);
    uint16_t white = gsg_rgb(255, 255, 255);
    switch (k->kind) {
    case PK_ENERGY: {
        /* Four spokes rocking a quarter step: plus, then cross. */
        uint16_t c = gsg_rgb(115, 242, 255);
        float turn = 0.5f + 0.5f * cosf(k->spin * 0.85f);
        gsgfx_rect(g, x - 1, y - 1, 3, 3, c, a * 51 / 255);
        static const signed char ORTH[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}}, DIAG[4][2] = {{1, 1}, {1, -1}, {-1, -1}, {-1, 1}};
        for (int i = 0; i < 4; i++) {
            gsgfx_pixel_a(g, x + ORTH[i][0], y + ORTH[i][1], c, (int)(a * 0.92f * turn));
            gsgfx_pixel_a(g, x + DIAG[i][0], y + DIAG[i][1], c, (int)(a * 0.92f * (1.f - turn)));
        }
        gsgfx_pixel_a(g, x, y, white, a * 230 / 255);
        break;
    }
    case PK_NANITE: {
        uint16_t c = gsg_rgb(255, 56, 51);
        gsgfx_rect(g, x - 1, y, 3, 1, c, a * 242 / 255);
        gsgfx_rect(g, x, y - 1, 1, 3, c, a * 242 / 255);
        break;
    }
    case PK_SUPER: {
        /* A red cross with four-pixel bars and a breathing halo. */
        float beat = 0.5f + 0.5f * sinf(k->spin * 2.1f);
        gsgfx_disc(g, x, y, (int)(12.f + beat * 2.f), gsg_rgb(255, 89, 82), a * 26 / 255);
        gsgfx_disc(g, x, y, (int)(9.5f + beat * 1.2f), gsg_rgb(255, 71, 66), a * 41 / 255);
        uint16_t bar = gsg_rgb(235, 46, 51), edge = gsg_rgb(255, 143, 122);
        gsgfx_rect(g, x - 2, y - 6, 4, 12, bar, a * 245 / 255);
        gsgfx_rect(g, x - 6, y - 2, 12, 4, bar, a * 245 / 255);
        gsgfx_rect(g, x - 2, y - 6, 1, 12, edge, a * 178 / 255);
        gsgfx_rect(g, x - 6, y - 2, 12, 1, edge, a * 178 / 255);
        gsgfx_rect(g, x - 1, y - 1, 2, 2, gsg_rgb(255, 194, 178), (int)(a * (0.85f + 0.15f * beat)));
        arc_a(g, (float)x, (float)y, 14.f + beat * 2.f, 0, TAU_F, gsg_rgb(255, 115, 102), (int)(a * (0.52f - 0.30f * beat)));
        break;
    }
    case PK_SHIELD: {
        uint16_t c = gsg_rgb(184, 158, 255);
        float pulse = 0.6f + 0.4f * sinf(k->spin * 3.5f);
        gsgfx_rect(g, x - 1, y - 1, 3, 3, c, (int)(a * 0.22f * pulse));
        gsgfx_rect(g, x, y, 2, 2, c, a * 242 / 255);
        gsgfx_pixel_a(g, x, y, white, (int)(a * 0.85f * pulse));
        break;
    }
    case PK_WARD: {
        /* A violet core in a darker shell, two rings swelling out on the beat. */
        float beat = 0.5f + 0.5f * sinf(k->spin * 2.6f), swell = 8.5f + beat * 2.f;
        gsgfx_disc(g, x, y, (int)(9.5f + beat * 1.5f), gsg_rgb(140, 56, 242), a * 26 / 255);
        gsgfx_disc(g, x, y, 6, gsg_rgb(107, 31, 184), a * 242 / 255);
        gsgfx_disc(g, x, y, 5, gsg_rgb(184, 87, 255), a * 250 / 255);
        gsgfx_disc(g, x, y, 3, gsg_rgb(230, 184, 255), a * 242 / 255);
        gsgfx_rect(g, x - 1, y - 2, 2, 1, white, a * 230 / 255);
        arc_a(g, (float)x, (float)y, swell, 0, TAU_F, gsg_rgb(219, 153, 255), (int)(a * (0.55f - 0.35f * beat)));
        arc_a(g, (float)x, (float)y, swell + 3.f, 0, TAU_F, gsg_rgb(168, 102, 255), (int)(a * (0.30f - 0.22f * beat)));
        break;
    }
    case PK_LIGHTNING: draw_special_icon(g, SP_LIGHTNING, x, y, t, a); break;
    case PK_HOMER: draw_special_icon(g, SP_HOMER, x, y, t, a); break;
    case PK_FATMAN: draw_special_icon(g, SP_FATMAN, x, y, t, a); break;
    case PK_SPIKE: draw_special_icon(g, SP_SPIKE, x, y, t, a); break;
    case PK_GOLD: {
        /* A coin turning edge-on and back: seven rows that narrow with the spin. */
        float sp = cosf(k->spin * 1.7f), half = fmaxf(0.5f, (1.f + 4.f * fabsf(sp)) * 0.5f);
        static const float ROWS[7] = {2, 3, 4, 5, 4, 3, 2};
        gsgfx_rect(g, (int)floorf(x - half - 1.f), y - 5, (int)(half * 2.f + 2.f), 10, gsg_rgb(255, 204, 77), a * 26 / 255);
        for (int dy = 0; dy < 7; dy++) {
            float wd = fmaxf(1.f, roundf(ROWS[dy] * half / 2.5f));
            gsgfx_rect(g, (int)floorf(x - wd * 0.5f), y - 3 + dy, (int)wd, 1, gsg_rgb(255, 212, 82), a);
        }
        int rw = (int)fmaxf(1.f, roundf(half));
        gsgfx_rect(g, (int)floorf(x - half), y - 3, rw, 1, gsg_rgb(189, 125, 26), a);
        gsgfx_rect(g, (int)floorf(x - half), y + 3, rw, 1, gsg_rgb(189, 125, 26), a);
        gsgfx_rect(g, (int)floorf(x - fmaxf(1.f, roundf(half * 0.5f))), y - 1, 1, 2, gsg_rgb(255, 245, 189), (int)(a * (sp > 0 ? 0.95f : 0.35f)));
        break;
    }
    default:
        gsgfx_glow(g, x, y, 4, gsg_rgb(20, 60, 80));
        gsgfx_rect(g, x - 1, y - 1, 3, 3, gsg_rgb(120, 230, 255), a);
        break;
    }
}

/* ---- lightning ------------------------------------------------------------------- */
/* A jagged polyline between two points, ends pinned, middle wandering by up
 * to `wob` px; rebuilt from the bolt's seed each frame, so it holds still. */
static int bolt_arc(uint32_t seed, float fx, float fy, float tx, float ty, int segs, float wob, float *xy)
{
    float sx = tx - fx, sy = ty - fy, l = fmaxf(0.01f, lenf(sx, sy));
    float nx = -sy / l, ny = sx / l;
    uint32_t base = seed + (uint32_t)(int)(fx * 3.f) + (uint32_t)(int)(ty * 7.f) + (uint32_t)segs;
    for (int i = 0; i <= segs; i++) {
        float f = (float)i / segs;
        float bend = (i == 0 || i == segs) ? 0.f : sinf(f * PI_F) * (hashf(base + (uint32_t)i * 977u) * 2.f - 1.f) * wob;
        xy[i * 2] = fx + sx * f + nx * bend;
        xy[i * 2 + 1] = fy + sy * f + ny * bend;
    }
    return segs + 1;
}

/* One polyline drawn `width` px wide, its inner vertices swaying with a
 * flicker faster than the frame rate so it reads as electricity. */
static void bolt_line(gsgfx *g, const float *xy, int n, uint16_t c, int a, int width, float jitter, float wob)
{
    for (int i = 0; i < n - 1; i++) {
        float ax = xy[i * 2], ay = xy[i * 2 + 1], bx = xy[i * 2 + 2], by = xy[i * 2 + 3];
        if (i > 0 && i < n - 2) {
            float wx = sinf(i * 2.7f + wob) * jitter, wy = cosf(i * 1.9f - wob) * jitter;
            ax += wx; ay += wy; bx += wx * 0.6f; by += wy * 0.6f;
        }
        float dx = bx - ax, dy = by - ay, l = fmaxf(0.01f, lenf(dx, dy));
        float px = -dy / l, py = dx / l;
        for (int w = 0; w < width; w++) {
            float o = w - (width - 1) * 0.5f;
            line_a(g, ax + px * o, ay + py * o, bx + px * o, by + py * o, c, a);
        }
    }
}

/* Two short forks off interior vertices, at a sharp angle, three steps each. */
static void bolt_forks(gsgfx *g, const float *xy, int n, float reach, uint32_t seed, int salt, float alpha)
{
    if (n < 3) return;
    for (int k = 0; k < 2; k++) {
        uint32_t h = seed + (uint32_t)salt * 1013u + (uint32_t)k * 271u + 7u;
        int i = 1 + (int)(hash32(h) % (uint32_t)(n - 2));
        float rx = xy[i * 2], ry = xy[i * 2 + 1];
        float hx = xy[i * 2 + 2] - xy[i * 2 - 2], hy = xy[i * 2 + 3] - xy[i * 2 - 1], hl = lenf(hx, hy);
        if (hl < 0.1f) { hx = 0; hy = 1; } else { hx /= hl; hy /= hl; }
        float side = hashf(h + 1) < 0.5f ? 1.f : -1.f;
        float ang = side * (0.6f + 0.55f * hashf(h + 2)), ca = cosf(ang), sa = sinf(ang);
        float ax = hx * ca - hy * sa, ay = hx * sa + hy * ca, len = reach * (0.55f + 0.45f * hashf(h + 3));
        float f[8];
        for (int st = 0; st <= 3; st++) {
            float q = st / 3.f, j = st == 3 ? 0.f : (hashf(h + 10 + st) * 1.6f - 0.8f) * q;
            f[st * 2] = rx + ax * len * q - hy * side * j;
            f[st * 2 + 1] = ry + ay * len * q + hx * side * j;
        }
        bolt_line(g, f, 4, gsg_rgb(128, 189, 255), (int)(77 * alpha), 2, 0, 0);
        bolt_line(g, f, 4, gsg_rgb(235, 250, 255), (int)(184 * alpha), 1, 0, 0);
    }
}

static void draw_bolt(gsgfx *g, const apo_bolt *l)
{
    float path[20 * 2];
    int n = l->rail ? bolt_arc(l->seed, l->x, l->y - 18.f, l->x, l->y, 5, 7.f, path)
                    : bolt_arc(l->seed, l->x, -10.f, l->x, l->y, 9, 14.f, path);
    if (l->t < BOLT_TELEGRAPH) {
        /* Warning: a faint column, a closing ring, a filling disc. */
        float warn = clampf(l->t / BOLT_TELEGRAPH, 0, 1);
        line_a(g, path[0], path[1], l->x, l->y, gsg_rgb(184, 219, 255), (int)(255 * (0.10f + warn * 0.26f)));
        arc_a(g, l->x, l->y, BOLT_SPLASH + 14.f * (1 - warn), 0, TAU_F, gsg_rgb(204, 235, 255), (int)(255 * (0.25f + warn * 0.5f)));
        gsgfx_disc(g, (int)l->x, (int)l->y, (int)(BOLT_SPLASH * warn), gsg_rgb(204, 230, 255), (int)(255 * (0.08f + warn * 0.16f)));
        return;
    }
    float f = 1.f - clampf((l->t - BOLT_TELEGRAPH) / BOLT_STRIKE, 0, 1);
    float wob = sinf(l->t * 90.f + l->phase);
    bolt_line(g, path, n, gsg_rgb(140, 191, 255), (int)(51 * f), 4, 0, wob);
    bolt_line(g, path, n, gsg_rgb(204, 235, 255), (int)(217 * f), 2, 1.4f, wob * 1.4f);
    bolt_line(g, path, n, gsg_rgb(255, 255, 255), (int)(255 * f), 1, 3.1f, wob * 3.1f);
    bolt_forks(g, path, n, l->rail ? 7.f : 9.f, l->seed, 1, f);
    for (int i = 0; i + 1 < l->nlinks; i++) {
        float arc[6 * 2];
        int m = bolt_arc(l->seed, l->lx[i], l->ly[i], l->lx[i + 1], l->ly[i + 1], 5, 9.f, arc);
        bolt_line(g, arc, m, gsg_rgb(179, 217, 255), (int)(128 * f), 3, 0, wob);
        bolt_line(g, arc, m, gsg_rgb(255, 255, 255), (int)(242 * f), 1, 2.2f, wob * 2.2f);
        bolt_forks(g, arc, m, 7.f, l->seed, i + 2, f);
    }
    /* A bright ring and a small hot core at the landing point. */
    float fl = f * f;
    arc_a(g, l->x, l->y, BOLT_SPLASH * 1.4f * (1.2f - 0.4f * f), 0, TAU_F, gsg_rgb(204, 235, 255), (int)(166 * fl));
    gsgfx_disc(g, (int)l->x, (int)l->y, (int)(BOLT_SPLASH * 0.5f), gsg_rgb(255, 255, 255), (int)(140 * fl));
}

/* ---- hazards ------------------------------------------------------------------------ */
/* A line `w` px wide, as a stack of parallel one-pixel lines. */
static void thick_line(gsgfx *g, float ax, float ay, float bx, float by, uint16_t c, int a, float w)
{
    float dx = bx - ax, dy = by - ay, l = fmaxf(0.01f, lenf(dx, dy)), px = -dy / l, py = dx / l;
    int n = imax(1, (int)(w + 0.5f));
    for (int k = 0; k < n; k++) {
        float o = k - (n - 1) * 0.5f;
        line_a(g, ax + px * o, ay + py * o, bx + px * o, by + py * o, c, a);
    }
}

/* Industrial junk outlines from Asteroid.gd: bent plate, pipe housing, ladder,
 * girder flange, hull shred and dead instrument panel. */
static const signed char JUNK_OUT[6][10][2] = {
    {{-82, -38}, {-55, -72}, {-8, -55}, {18, -72}, {76, -44}, {62, 5}, {85, 36}, {30, 66}, {-28, 48}, {-72, 60}},
    {{-68, -42}, {-38, -68}, {62, -52}, {72, 38}, {35, 62}, {-62, 42}},
    {{-62, -70}, {-38, -58}, {-38, 70}, {-72, 54}},
    {{-82, -28}, {-58, -48}, {55, 18}, {78, 2}, {68, 48}, {42, 58}, {-42, 8}, {-72, 35}},
    {{-86, 20}, {-18, -15}, {76, -68}, {48, -12}, {88, 28}, {10, 12}, {-60, 62}},
    {{-68, -52}, {55, -62}, {72, -32}, {60, 48}, {-55, 62}, {-72, 24}},
};
static const int JUNK_N[6] = {10, 6, 4, 8, 7, 6};
/* Two detail strokes per variant: crease, pipe, rung, brace, fold, display. */
static const signed char JUNK_LINE[6][2][4] = {
    {{-45, -45, 13, -12}, {-24, 28, 24, 43}},
    {{-30, 62, -30, 10}, {-30, 10, 53, -38}},
    {{-53, -8, 42, -4}, {-53, 26, 42, 30}},
    {{-63, -30, 51, 38}, {-8, -7, 12, 53}},
    {{-58, 31, 55, -40}, {-18, 3, 48, 17}},
    {{-36, -30, 22, -30}, {35, 48, 69, 84}},
};

static void junk_pt(const apo_asteroid *a, float u, float v, float *ox, float *oy)
{
    float c = cosf(a->rot), s = sinf(a->rot), x = u * a->radius * 0.01f, y = v * a->radius * 0.01f;
    *ox = floorf(a->x) + x * c - y * s;
    *oy = floorf(a->y) + x * s + y * c;
}

static void draw_asteroid(gsgfx *g, const apo_asteroid *a)
{
    if (a->junk) {
        int var = ((int)(a->phase * 17.f)) % 6;
        float xy[20];
        int n = JUNK_N[var];
        for (int i = 0; i < n; i++) junk_pt(a, JUNK_OUT[var][i][0], JUNK_OUT[var][i][1], &xy[i * 2], &xy[i * 2 + 1]);
        uint16_t fill = mix565(gsg_rgb(92, 102, 110), gsg_rgb(255, 247, 217), clampf(a->flash, 0, 1));
        uint16_t edge = gsg_rgb(184, 191, 186), rust = gsg_rgb(145, 79, 48), bolt = gsg_rgb(222, 194, 138);
        poly_fill(g, xy, n, fill, 255);
        for (int i = 0; i < n; i++) line_a(g, xy[i * 2], xy[i * 2 + 1], xy[(i + 1) % n * 2], xy[(i + 1) % n * 2 + 1], edge, 255);
        for (int k = 0; k < 2; k++) {
            float x0, y0, x1, y1;
            junk_pt(a, JUNK_LINE[var][k][0], JUNK_LINE[var][k][1], &x0, &y0);
            junk_pt(a, JUNK_LINE[var][k][2], JUNK_LINE[var][k][3], &x1, &y1);
            line_a(g, x0, y0, x1, y1, k ? rust : gsg_rgb(27, 33, 38), 255);
        }
        float rx, ry;
        junk_pt(a, -50, -36, &rx, &ry);
        gsgfx_pixel(g, (int)rx, (int)ry, bolt);
        junk_pt(a, 50, 40, &rx, &ry);
        gsgfx_pixel(g, (int)rx, (int)ry, bolt);
        if (a->hp < a->max_hp) {
            float x0, y0, x1, y1;
            junk_pt(a, -12, -10, &x0, &y0);
            junk_pt(a, 18, 38, &x1, &y1);
            line_a(g, x0, y0, x1, y1, gsg_rgb(27, 33, 38), 255);
        }
        return;
    }
    float px = floorf(a->x), py = floorf(a->y), c = cosf(a->rot), s = sinf(a->rot);
    uint16_t fill = gsg_rgb(74, 65, 57), rim = gsg_rgb(120, 105, 89);
    /* Small rocks are a shade paler so a cloud of fragments still reads. */
    if (a->tier == 2) fill = mix565(fill, gsg_rgb(107, 97, 87), 0.35f);
    if (a->flash > 0) fill = mix565(fill, gsg_rgb(255, 245, 230), clampf(a->flash, 0, 1));
    float xy[18];
    for (int i = 0; i < 9; i++) {
        float ang = TAU_F * i / 9.f, r = a->radius * a->shape[i];
        float vx = cosf(ang) * r, vy = sinf(ang) * r;
        xy[i * 2] = px + vx * c - vy * s;
        xy[i * 2 + 1] = py + vx * s + vy * c;
    }
    poly_fill(g, xy, 9, fill, 255);
    for (int i = 0; i < 9; i++) line_a(g, xy[i * 2], xy[i * 2 + 1], xy[(i + 1) % 9 * 2], xy[(i + 1) % 9 * 2 + 1], rim, 255);
    uint16_t crater = gsgfx_scale(rim, 141);
    for (int k = 0; k < 2; k++) {
        float an = a->phase + k * 2.1f;
        gsgfx_rect(g, (int)floorf(px + cosf(an) * a->radius * 0.36f), (int)floorf(py + sinf(an) * a->radius * 0.36f), 2, 2, crater, 255);
    }
    if (a->tier == 0 && a->hp < a->max_hp) {
        float an = a->phase * 1.7f;
        line_a(g, px, py, px + cosf(an) * a->radius * 0.85f, py + sinf(an) * a->radius * 0.85f, gsg_rgb(31, 26, 23), 204);
    }
}

static void draw_meteor(gsgfx *g, const apo_meteor *m)
{
    /* Tail oldest first, tapering and cooling, so it reads as fire left behind. */
    for (int i = 0; i < METEOR_TAIL - 1; i++) {
        float f = (float)i / (METEOR_TAIL - 1);
        float ax = m->trail[i][0], ay = m->trail[i][1], bx = m->trail[i + 1][0], by = m->trail[i + 1][1];
        thick_line(g, ax, ay, bx, by, gsg_rgb(255, 140, 51), (int)(255 * (0.04f + f * 0.34f)), 1.f + f * 4.f);
        thick_line(g, ax, ay, bx, by, gsg_rgb(255, 219, 128), (int)(255 * (0.06f + f * 0.5f)), 0.6f + f * 1.4f);
    }
    float px = m->x, py = m->y, r = m->radius;
    gsgfx_disc(g, (int)px, (int)py, (int)(r * 2.1f + sinf(m->age * 22.f + m->phase) * 1.2f), gsg_rgb(255, 128, 46), 33);
    gsgfx_disc(g, (int)px, (int)py, (int)(r * 1.35f), gsg_rgb(255, 158, 61), 56);
    float xy[16];
    for (int i = 0; i < 8; i++) {
        float ang = m->rot + TAU_F * i / 8.f, rr = r * (0.82f + 0.24f * fabsf(sinf(i * 2.3f + m->phase)));
        xy[i * 2] = px + cosf(ang) * rr;
        xy[i * 2 + 1] = py + sinf(ang) * rr;
    }
    poly_fill(g, xy, 8, gsg_rgb(133, 54, 20), 255);
    float l = fmaxf(0.01f, lenf(m->vx, m->vy)), cx = px + m->vx / l * r * 0.25f, cy = py + m->vy / l * r * 0.25f;
    gsgfx_disc(g, (int)cx, (int)cy, (int)(r * 0.45f + 0.5f), gsg_rgb(255, 189, 77), 217);
    gsgfx_disc(g, (int)cx, (int)cy, (int)(r * 0.22f + 0.5f), gsg_rgb(255, 245, 199), 255);
    for (int i = 0; i < 8; i++) line_a(g, xy[i * 2], xy[i * 2 + 1], xy[(i + 1) % 8 * 2], xy[(i + 1) % 8 * 2 + 1], gsg_rgb(255, 184, 82), 242);
    for (int k = 0; k < 2; k++) {
        float a2 = m->rot * 1.3f + k * PI_F * 0.7f + sinf(m->age * 6.f + k) * 0.2f, dx = cosf(a2), dy = sinf(a2);
        line_a(g, px - dx * r * 0.5f, py - dy * r * 0.5f, px + dx * r * 0.75f, py + dy * r * 0.75f, gsg_rgb(255, 237, 153), 230);
    }
    gsgfx_rect(g, (int)floorf(px - 1), (int)floorf(py - 1), 2, 2, gsg_rgb(255, 247, 217), 255);
}

static void draw_comet(gsgfx *g, const apo_comet *c)
{
    /* Snowflakes go under the comet: they are where it has been. */
    for (int k = 0; k < c->nflakes; k++) {
        const apo_flake *f = &c->flakes[k];
        float t = f->t / f->life, a = 1.f - t, arm = f->arm * (0.6f + 0.6f * (1.f - t)), ang = f->spin * f->t;
        for (int q = 0; q < 3; q++) {
            float dx = cosf(ang + PI_F * q / 3.f) * arm, dy = sinf(ang + PI_F * q / 3.f) * arm;
            line_a(g, f->x - dx, f->y - dy, f->x + dx, f->y + dy, gsg_rgb(209, 247, 255), (int)(242 * a));
        }
        gsgfx_pixel_a(g, (int)f->x, (int)f->y, gsg_rgb(255, 255, 255), (int)(255 * a));
    }
    float r = c->radius, pulse = 1.f + 0.05f * sinf(c->age * 3.f + c->phase);
    gsgfx_disc(g, (int)c->x, (int)c->y, (int)(r * 1.30f * pulse), gsg_rgb(89, 199, 255), 18);
    gsgfx_disc(g, (int)c->x, (int)c->y, (int)(r * 1.05f * pulse), gsg_rgb(115, 217, 255), 33);
    /* A lump of ice, not a planet: a wobbling silhouette. */
    float xy[22];
    for (int i = 0; i < 11; i++) {
        float a = c->rot + TAU_F * i / 11.f, rr = r * (1.f + 0.08f * sinf(i * 2.7f + c->phase));
        xy[i * 2] = c->x + cosf(a) * rr;
        xy[i * 2 + 1] = c->y + sinf(a) * rr;
    }
    poly_fill(g, xy, 11, gsg_rgb(77, 148, 230), 255);
    for (int i = 0; i < 11; i++) line_a(g, xy[i * 2], xy[i * 2 + 1], xy[(i + 1) % 11 * 2], xy[(i + 1) % 11 * 2 + 1], gsg_rgb(184, 242, 255), 230);
    gsgfx_disc(g, (int)(c->x - r * 0.18f), (int)(c->y - r * 0.18f), (int)(r * 0.62f), gsg_rgb(153, 214, 255), 255);
    gsgfx_disc(g, (int)(c->x - r * 0.26f), (int)(c->y - r * 0.26f), (int)(r * 0.34f), gsg_rgb(224, 247, 255), 255);
    for (int k = 0; k < 2; k++) {
        float a2 = c->rot + k * 2.2f, dx = cosf(a2), dy = sinf(a2);
        line_a(g, c->x + dx * r * 0.25f, c->y + dy * r * 0.25f, c->x + dx * r * 0.8f, c->y + dy * r * 0.8f, gsg_rgb(61, 117, 189), 166);
    }
    /* A cold ring, so the freeze radius is legible before contact. */
    arc_a(g, c->x, c->y, r + 2.f, 0, TAU_F, gsg_rgb(179, 237, 255), 87);
}

static void draw_egg(gsgfx *g, const apo_egg *e)
{
    float px = floorf(e->x), py = floorf(e->y), r = e->radius * (1.f + 0.05f * sinf(e->age * 3.2f + e->phase));
    float heat = clampf(e->age / 13.f, 0, 1);
    gsgfx_disc(g, (int)px, (int)py, (int)(r * 1.5f), gsg_rgb(89, 242, 128), (int)(255 * (0.05f + heat * 0.06f)));
    /* The shell: an ovoid, tilted a little, pale so it reads at a glance. */
    float xy[20], c = cosf(e->rot), s = sinf(e->rot);
    for (int i = 0; i < 10; i++) {
        float a = TAU_F * i / 10.f, vx = cosf(a) * r * 0.88f, vy = sinf(a) * r * 1.05f;
        xy[i * 2] = px + vx * c - vy * s;
        xy[i * 2 + 1] = py + vx * s + vy * c;
    }
    poly_fill(g, xy, 10, gsg_rgb(204, 207, 201), 255);
    for (int i = 0; i < 10; i++) line_a(g, xy[i * 2], xy[i * 2 + 1], xy[(i + 1) % 10 * 2], xy[(i + 1) % 10 * 2 + 1], gsg_rgb(242, 245, 237), 255);
    /* Specks: the brood showing through, brighter as it ripens. */
    for (int k = 0; k < 6; k++) {
        float a2 = e->phase + k * 1.31f + e->rot;
        gsgfx_rect(g, (int)floorf(px + cosf(a2) * r * 0.52f), (int)floorf(py + sinf(a2) * r * 0.52f), 2, 2,
                   gsg_rgb(56, 199, 77), (int)(255 * (0.7f + heat * 0.3f)));
    }
    if (e->ripe || e->hp < e->max_hp) {
        float a3 = e->rot + e->phase * 0.4f, dx = cosf(a3), dy = sinf(a3);
        line_a(g, px - dx * r * 0.7f, py - dy * r * 0.7f, px + dx * r * 0.7f, py + dy * r * 0.7f, gsg_rgb(66, 77, 66), 230);
    }
    if (e->flash > 0) arc_a(g, px, py, r + 1.f, 0, TAU_F, gsg_rgb(255, 255, 230), (int)(255 * clampf(e->flash, 0, 1)));
}

static void draw_nibbler(gsgfx *g, const apo_nibbler *n)
{
    float px = floorf(n->x), py = floorf(n->y);
    uint16_t skin = gsg_rgb(41, 184, 77), light = gsg_rgb(77, 224, 107), limb = gsg_rgb(26, 128, 56), knob = gsg_rgb(217, 41, 36);
    uint16_t blood = gsg_rgb(143, 41, 219);
    if (n->flash > 0) {
        skin = mix565(skin, gsg_rgb(255, 255, 255), clampf(n->flash, 0, 1));
        light = mix565(light, gsg_rgb(255, 255, 255), clampf(n->flash, 0, 1));
    }
    if (n->wounded) {
        skin = mix565(skin, gsg_rgb(87, 31, 133), 0.42f);
        light = mix565(light, gsg_rgb(107, 46, 153), 0.30f);
    }
    if (n->blood > 0) skin = mix565(skin, gsg_rgb(93, 27, 143), clampf(n->blood * 0.6f, 0, 0.65f));
    if (n->grow < 1.f) {
        /* Gestation: a green comma with its red knob already showing. */
        float t = n->grow, bead = 2.f + (8.f - 2.f) * t;
        gsgfx_disc(g, (int)px, (int)py, (int)(bead + 1.5f), gsg_rgb(102, 255, 128), (int)(255 * (0.10f + 0.08f * t)));
        gsgfx_disc(g, (int)px, (int)py, (int)(bead + 0.5f), skin, 255);
        if (t > 0.25f) {
            float cx = cosf(n->phase + t * 3.f), cy = sinf(n->phase + t * 3.f);
            line_a(g, px + cx * bead * 0.4f, py + cy * bead * 0.4f, px + cx * bead * 1.5f, py + cy * bead * 1.5f, limb, 255);
        }
        if (t > 0.4f) gsgfx_rect(g, (int)floorf(px + bead * 0.55f), (int)floorf(py - bead * 0.55f), 2, 2, knob, 255);
        return;
    }
    float r = n->radius, fx = cosf(n->facing), fy = sinf(n->facing), ux = -fy, uy = fx;
    /* Four splayed limbs: two arms out, two legs back. */
    for (int sd = -1; sd <= 1; sd += 2) {
        float aa = n->facing + sd * 1.15f, la = n->facing + sd * 2.45f;
        float ax = cosf(aa), ay = sinf(aa), lx = cosf(la), ly = sinf(la);
        float shx = px + ax * r * 0.5f, shy = py + ay * r * 0.5f;
        float ex = shx + ax * r * 0.7f + fx * r * 0.2f, ey = shy + ay * r * 0.7f + fy * r * 0.2f;
        thick_line(g, shx, shy, ex, ey, light, 255, 2);
        line_a(g, ex, ey, shx + ax * r * 0.95f - fx * r * 0.1f, shy + ay * r * 0.95f - fy * r * 0.1f, skin, 255);
        float hx = px + lx * r * 0.45f, hy = py + ly * r * 0.45f;
        thick_line(g, hx, hy, hx + lx * r * 0.95f, hy + ly * r * 0.95f, light, 255, 2);
    }
    gsgfx_disc(g, (int)px, (int)py, (int)(r * 0.95f + 0.5f), skin, 255);
    float hx = px + fx * r * 0.32f, hy = py + fy * r * 0.32f;
    gsgfx_disc(g, (int)hx, (int)hy, (int)(r * 0.66f + 0.5f), light, 255);
    for (int sd = -1; sd <= 1; sd += 2)
        gsgfx_rect(g, (int)floorf(hx + ux * sd * r * 0.66f + fx * r * 0.1f - 0.5f), (int)floorf(hy + uy * sd * r * 0.66f + fy * r * 0.1f - 0.5f), 2, 2, knob, 255);
    /* The mouth: a wedge hinged behind the teeth, opening toward facing. */
    float open = n->mouth, gape = 0.10f + open * 0.85f, len = r * (0.55f + 0.85f * open);
    float hgx = hx - fx * r * 0.35f, hgy = hy - fy * r * 0.35f, sg = sinf(gape) * len;
    float upx = hgx + fx * len + ux * sg, upy = hgy + fy * len + uy * sg;
    float lox = hgx + fx * len - ux * sg, loy = hgy + fy * len - uy * sg;
    float tri[6] = {hgx, hgy, upx, upy, lox, loy};
    poly_fill(g, tri, 3, gsg_rgb(41, 8, 10), 255);
    uint16_t tooth = gsg_rgb(245, 250, 240);
    if (open > 0.12f) {
        thick_line(g, hgx + (upx - hgx) * 0.3f, hgy + (upy - hgy) * 0.3f, hgx + (upx - hgx) * 0.95f, hgy + (upy - hgy) * 0.95f, tooth, 255, 2);
        thick_line(g, hgx + (lox - hgx) * 0.3f, hgy + (loy - hgy) * 0.3f, hgx + (lox - hgx) * 0.95f, hgy + (loy - hgy) * 0.95f, tooth, 255, 2);
    } else
        line_a(g, hx + ux * r * 0.35f + fx * r * 0.1f, hy + uy * r * 0.35f + fy * r * 0.1f,
               hx - ux * r * 0.35f + fx * r * 0.1f, hy - uy * r * 0.35f + fy * r * 0.1f, tooth, 255);
    line_a(g, hgx, hgy, upx, upy, light, 255);
    line_a(g, hgx, hgy, lox, loy, light, 255);
    if (n->wounded)
        line_a(g, hx + fx * r * 0.4f, hy + fy * r * 0.4f, hx + fx * r * 0.4f + ux * r * 0.5f, hy + fy * r * 0.4f + uy * r * 0.5f,
               blood, (int)(255 * (0.45f + 0.5f * clampf(n->blood, 0, 1))));
}

/* ---- specials and crates ---------------------------------------------------------- */
/* Special icons from Pickup.gd: a lightning bolt in a blue orb, a finned green
 * missile with an eye, and a squat iron bomb with a hazard band and a fuse. */
static int owned_any(const apo_player *p)
{
    int n = 0;
    for (int k = 0; k < SP_COUNT; k++) n += p->sp[k];
    return n > 0;
}

void draw_special_icon(gsgfx *g, int kind, int x, int y, float t, int a)
{
    float beat = 0.5f + 0.5f * sinf(t * 5.6f);
    switch (kind) {
    case SP_LIGHTNING: {
        gsgfx_disc(g, x, y, 7 + (int)beat, gsg_rgb(64, 179, 255), a * 36 / 255);
        gsgfx_disc(g, x, y, 5, gsg_rgb(20, 82, 148), a * 242 / 255);
        float bolt[12] = {x + 0.f, y - 5.f, x - 3.f, y + 1.f, x + 0.f, y + 1.f, x - 1.f, y + 5.f, x + 4.f, y - 2.f, x + 1.f, y - 2.f};
        poly_fill(g, bolt, 6, gsg_rgb(209, 250, 255), a);
        arc_a(g, (float)x, (float)y, 6.f, 0, TAU_F, gsg_rgb(115, 224, 255), (int)(a * (0.45f + 0.35f * beat)));
        break;
    }
    case SP_SPIKE: {
        /* A boarding spike: a dark shaft with a lit core, a crossguard and a
         * bright tip, in a soft teal glow. */
        gsgfx_disc(g, x, y, 7 + (int)beat, gsg_rgb(89, 255, 209), a * 31 / 255);
        gsgfx_rect(g, x - 1, y - 4, 3, 8, gsg_rgb(51, 66, 71), a);
        gsgfx_rect(g, x, y - 4, 1, 8, gsg_rgb(158, 255, 224), a);
        gsgfx_rect(g, x - 2, y + 3, 5, 1, gsg_rgb(107, 219, 184), a);
        gsgfx_pixel_a(g, x, y - 6, gsg_rgb(230, 255, 242), a);
        break;
    }
    case SP_HOMER: {
        uint16_t body = gsg_rgb(107, 199, 77), lit = gsg_rgb(173, 255, 122), dark = gsg_rgb(41, 77, 36);
        gsgfx_disc(g, x, y, 8 + (int)beat, gsg_rgb(140, 255, 102), a * 26 / 255);
        gsgfx_rect(g, x - 5, y - 2, 9, 5, dark, a);
        gsgfx_rect(g, x - 4, y - 2, 8, 4, body, a);
        gsgfx_rect(g, x + 3, y - 1, 3, 3, lit, a);
        float f1[6] = {x - 5.f, y - 2.f, x - 8.f, y - 4.f, x - 4.f, y + 0.f}, f2[6] = {x - 5.f, y + 2.f, x - 8.f, y + 4.f, x - 4.f, y + 0.f};
        poly_fill(g, f1, 3, lit, a);
        poly_fill(g, f2, 3, lit, a);
        gsgfx_rect(g, x + 1, y - 2, 1, 4, dark, a);
        gsgfx_disc(g, x + 3, y - 1, 2, gsg_rgb(245, 255, 235), a);
        gsgfx_pixel_a(g, x + 3, y - 1, gsg_rgb(20, 41, 20), a);
        arc_a(g, (float)x, (float)y, 7.f + beat, 0, TAU_F, gsg_rgb(158, 255, 107), (int)(a * (0.35f + 0.30f * beat)));
        break;
    }
    default: {
        uint16_t band = gsg_rgb(255, 184, 61), brass = gsg_rgb(168, 143, 87);
        gsgfx_disc(g, x, y, 7 + (int)beat, band, a * 18 / 255);
        gsgfx_disc(g, x, y, 4, gsg_rgb(26, 28, 36), a);
        gsgfx_disc(g, x, y, 3, gsg_rgb(112, 120, 140), a);
        gsgfx_disc(g, x - 1, y - 1, 2, gsg_rgb(148, 158, 179), a);
        gsgfx_rect(g, x - 3, y - 1, 7, 2, band, a);
        gsgfx_rect(g, x - 5, y + 2, 2, 2, brass, a);
        gsgfx_rect(g, x + 4, y + 2, 2, 2, brass, a);
        gsgfx_rect(g, x + 2, y - 5, 1, 2, brass, a);
        gsgfx_pixel_a(g, x + 3 + (int)(beat + 0.5f), y - 6, gsg_rgb(255, 235, 153), a);
        break;
    }
    }
}

/* A painted box, bobbing a pixel: the paint band says what is inside. */
static void draw_crate(gsgfx *g, const apo_crate *c)
{
    uint16_t paint = c->flavour == 0 ? gsg_rgb(255, 92, 77) : c->flavour == 1 ? gsg_rgb(107, 242, 128) : gsg_rgb(97, 179, 255);
    float beat = 0.5f + 0.5f * sinf(c->age * 3.4f + c->phase), hot = clampf(c->flash, 0, 1);
    int bob = fmodf(c->age, 1.8f) < 0.9f ? 1 : 0;
    int px = (int)floorf(c->x), py = (int)floorf(c->y) - bob;
    uint16_t white = gsg_rgb(255, 255, 255);
    gsgfx_disc(g, (int)c->x, (int)c->y, (int)(11.f + beat * 1.5f), paint, 20);
    gsgfx_rect(g, px - 7, py - 6, 14, 12, mix565(gsg_rgb(87, 77, 61), white, hot), 255);
    gsgfx_rect(g, px - 6, py - 3, 12, 5, mix565(paint, white, hot), 242);
    uint16_t strap = mix565(gsg_rgb(51, 43, 36), white, hot);
    gsgfx_rect(g, px - 4, py - 5, 1, 10, strap, 230);
    gsgfx_rect(g, px + 3, py - 5, 1, 10, strap, 230);
    uint16_t edge = mix565(gsg_rgb(173, 148, 102), white, hot);
    gsgfx_rect(g, px - 7, py - 6, 14, 1, edge, 255);
    gsgfx_rect(g, px - 7, py + 5, 14, 1, edge, 255);
    gsgfx_rect(g, px - 7, py - 6, 1, 12, edge, 255);
    gsgfx_rect(g, px + 6, py - 6, 1, 12, edge, 255);
    uint16_t bolt = gsg_rgb(235, 230, 209);
    gsgfx_pixel(g, px - 6, py - 5, bolt); gsgfx_pixel(g, px + 5, py - 5, bolt);
    gsgfx_pixel(g, px + 5, py + 4, bolt); gsgfx_pixel(g, px - 6, py + 4, bolt);
}

/* A rupture: a flash in the crate's paint, then the tally counting the drops
 * as the fan opens. */
static void draw_crate_burst(gsgfx *g, const apo_crate_burst *b)
{
    if (b->t < 0.26f) {
        float k = b->t / 0.26f;
        arc_a(g, b->x, b->y, 6.f + 18.f * k, 0, TAU_F, b->paint, (int)(255 * (1.f - k)));
        gsgfx_disc(g, (int)b->x, (int)b->y, (int)(8.f * (1.f - k)) + 1, gsg_rgb(255, 250, 230), (int)(200 * (1.f - k)));
    }
    char buf[8];
    snprintf(buf, sizeof buf, "+%d", b->shown);
    float fade = clampf((b->life - b->t) / 0.3f, 0, 1);
    pf_text(g, (int)b->x - pf_width(buf, 1) / 2, (int)(b->y - 16.f - b->t * 10.f), 1, mix565(gsg_rgb(10, 10, 20), b->paint, fade), buf);
}

/* The chain from the ship through every hull it struck, fading out. */
static void draw_player_lightning(apo_state *s, gsgfx *g)
{
    if (s->plz_t <= 0 || s->plz_n < 2) return;
    float alpha = s->plz_t / 0.45f;
    for (int i = 0; i + 1 < s->plz_n; i++) {
        float arc[6 * 2];
        int m = bolt_arc(s->plz_seed + (uint32_t)i * 131u, s->plz[i][0], s->plz[i][1], s->plz[i + 1][0], s->plz[i + 1][1], 5, 8.f, arc);
        bolt_line(g, arc, m, gsg_rgb(102, 191, 255), (int)(90 * alpha), 4, 0, 0);
        bolt_line(g, arc, m, gsg_rgb(242, 255, 255), (int)(255 * alpha), 1, 0, 0);
        bolt_forks(g, arc, m, 7.f, s->plz_seed, i + 2, alpha);
    }
}

/* The fatman's front: the frame bends outward in a band around it, with a
 * thin lit seam on the front, as the original's ripple shader does. */
static void draw_nuke(apo_state *s, gsgfx *g)
{
    static uint16_t copy[APO_W * APO_H];
    if (s->nuke_t < 0) return;
    float k = clampf(s->nuke_t / 0.95f, 0, 1), r = nuke_radius(s);
    float bend = 4.f * fminf(clampf(k / 0.10f, 0, 1), clampf((1.f - k) / 0.25f, 0, 1));
    const float band = 34.f;
    for (int y = 0; y < APO_H; y++) memcpy(copy + y * APO_W, g->fb + y * g->pitch, APO_W * sizeof(uint16_t));
    float seam_k = fminf(bend * 0.12f, 0.55f);
    for (int y = 0; y < APO_H; y++) {
        uint16_t *row = g->fb + y * g->pitch;
        float dy = y - s->nuke_y;
        dy -= APO_H * floorf(dy / APO_H + 0.5f);
        for (int x = 0; x < APO_W; x++) {
            float dx = x - s->nuke_x;
            dx -= APO_W * floorf(dx / APO_W + 0.5f);
            float dist = fmaxf(sqrtf(dx * dx + dy * dy), 0.0001f), q = (dist - r) / band;
            if (q > 3.f || q < -3.f) continue;
            float ring = expf(-q * q);
            float edge = clampf(fminf(fminf((float)x, (float)(APO_W - 1 - x)), fminf((float)y, (float)(APO_H - 1 - y))) / 12.f, 0, 1);
            float off = ring * bend * edge;
            int sx = (int)(x + dx / dist * off + 0.5f), sy = (int)(y + dy / dist * off + 0.5f);
            sx = sx < 0 ? 0 : sx >= APO_W ? APO_W - 1 : sx;
            sy = sy < 0 ? 0 : sy >= APO_H ? APO_H - 1 : sy;
            uint16_t c = copy[sy * APO_W + sx];
            float sq = (dist - r) / 2.5f, seam = expf(-sq * sq) * seam_k;
            if (seam > 0.01f) c = gsgfx_add(c, gsgfx_scale(gsg_rgb(166, 230, 255), (int)(256 * seam)));
            row[x] = c;
        }
    }
}

/* A mine: four diagonal spikes round an eight-sided shell, amber at rest and
 * red-hot while hunting, with a tick per extra hit it can take. It blinks out
 * over its last 3.5 s. */
static void draw_mine(gsgfx *g, const apo_mine *m)
{
    float fade = m->life < 3.5f ? 0.35f + 0.65f * fabsf(sinf(m->life * 9.f)) : 1.f;
    if (m->flash > 0) fade = 1.f;
    int a = (int)(255 * fade);
    uint16_t metal = gsg_rgb(158, 168, 194), shell = gsg_rgb(66, 74, 92), white = gsg_rgb(255, 255, 255);
    if (m->seeking) { shell = mix565(shell, gsg_rgb(148, 43, 38), 0.6f); metal = mix565(metal, gsg_rgb(255, 133, 107), 0.3f); }
    if (m->flash > 0) { metal = mix565(metal, white, m->flash); shell = mix565(shell, white, fminf(m->flash, 0.6f)); }
    float px = floorf(m->x), py = floorf(m->y), r = m->radius;
    for (int i = 0; i < 4; i++) {
        float an = m->rot + PI_F * 0.25f + TAU_F * i / 4.f, dx = cosf(an), dy = sinf(an);
        line_a(g, px + dx * r * 0.8f, py + dy * r * 0.8f, px + dx * r * 1.75f, py + dy * r * 1.75f, metal, a);
    }
    float body[16];
    for (int i = 0; i < 8; i++) {
        float an = m->rot + TAU_F * i / 8.f;
        body[i * 2] = px + cosf(an) * r; body[i * 2 + 1] = py + sinf(an) * r;
    }
    poly_fill(g, body, 8, shell, a);
    outline(g, body, 8, metal, a);
    float blink = 0.45f + 0.55f * fabsf(sinf(m->age * (m->seeking ? 4.2f : 2.1f) + m->phase));
    uint16_t hot = m->seeking ? gsg_rgb(255, 77, 61) : gsg_rgb(255, 184, 82);
    if (m->seeking) gsgfx_disc(g, (int)m->x, (int)m->y, (int)(r + 1.f), gsg_rgb(255, 71, 56), (int)(255 * (0.10f + 0.06f * blink)));
    gsgfx_rect(g, (int)px - 1, (int)py - 1, 2, 2, mix565(hot, white, blink * 0.3f), a);
    if (m->seeking) arc_a(g, m->x, m->y, r + 2.5f, 0, TAU_F, gsg_rgb(255, 102, 82), (int)(255 * (0.45f + 0.3f * blink)));
    int pips = (int)m->max_hp - 1;
    for (int i = 0; i < pips; i++) {
        float an = m->rot - PI_F * 0.5f + (i - (pips - 1) * 0.5f) * 0.6f;
        gsgfx_pixel_a(g, (int)floorf(px + cosf(an) * (r + 2.f)), (int)floorf(py + sinf(an) * (r + 2.f)), gsg_rgb(235, 240, 255), (int)(153 * fade));
    }
}

/* A mine's warhead: a faint disc, a pulsing rim and an inner ring, fading. */
static void draw_mblast(gsgfx *g, const apo_mblast *b)
{
    float k = clampf(b->t / fmaxf(b->life, 0.01f), 0, 1), fade = 1.f - k, pulse = 0.5f + 0.5f * sinf(b->t * 34.f);
    gsgfx_disc(g, (int)b->x, (int)b->y, (int)(b->r * 0.5f), b->color, (int)(255 * 0.10f * fade));
    for (int w = 0; w < 2; w++)
        arc_a(g, b->x, b->y, b->r - w, 0, TAU_F, b->color, (int)(255 * (0.45f + 0.45f * pulse) * fade));
    arc_a(g, b->x, b->y, b->r * (0.86f + 0.05f * pulse), 0, TAU_F, b->color, (int)(255 * (0.16f + 0.20f * pulse) * fade));
}

/* A raider: black dart hull over swept plate wings, red trim, a skull on the
 * spine, engine wash behind and an hp bar once hurt. */
static void draw_pirate(gsgfx *g, const apo_pirate *r)
{
    float bx = floorf(r->x), by = floorf(r->y), fx = cosf(r->facing), fy = sinf(r->facing), sx = -fy, sy = fx;
    uint16_t black = gsg_rgb(14, 13, 16), plate = gsg_rgb(36, 31, 38), trim = gsg_rgb(240, 33, 43), bone = gsg_rgb(240, 230, 209);
    uint16_t white = gsg_rgb(255, 255, 255);
    if (r->flash > 0) {
        float w = clampf(r->flash, 0, 1);
        black = mix565(black, white, w * 0.7f); plate = mix565(plate, white, w * 0.7f); trim = mix565(trim, white, w * 0.5f);
    }
#define PP(f, s_) bx + fx * (f) + sx * (s_), by + fy * (f) + sy * (s_)
    gsgfx_disc(g, (int)(bx - fx * 9.f), (int)(by - fy * 9.f), 3, gsg_rgb(230, 46, 51), 51);
    gsgfx_disc(g, (int)(bx - fx * 8.f), (int)(by - fy * 8.f), 2, gsg_rgb(255, 107, 87), 115);
    for (int k = -1; k <= 1; k += 2) {
        float wing[8] = {PP(4.f, 1.5f * k), PP(-1.5f, 9.5f * k), PP(-6.5f, 9.f * k), PP(-5.f, 1.f * k)};
        poly_fill(g, wing, 4, plate, 255);
    }
    float hull[16] = {PP(11.f, 0), PP(4.f, 3.f), PP(0, 4.2f), PP(-6.5f, 3.f), PP(-8.f, 0), PP(-6.5f, -3.f), PP(0, -4.2f), PP(4.f, -3.f)};
    poly_fill(g, hull, 8, black, 255);
    outline(g, hull, 8, plate, 255);
    float t0[2] = {PP(10.f, 0)}, t1[2] = {PP(2.f, 6.f)}, t2[2] = {PP(2.f, -6.f)};
    line_a(g, t0[0], t0[1], t1[0], t1[1], trim, 255);
    line_a(g, t0[0], t0[1], t2[0], t2[1], trim, 255);
    float b0[2] = {PP(-3.5f, 3.4f)}, b1[2] = {PP(-3.5f, -3.4f)}, s0[2] = {PP(6.f, 0)}, s1[2] = {PP(-5.f, 0)};
    line_a(g, b0[0], b0[1], b1[0], b1[1], trim, 255);
    line_a(g, s0[0], s0[1], s1[0], s1[1], trim, 140);
    gsgfx_pixel_a(g, (int)floorf(bx - fx * 8.f), (int)floorf(by - fy * 8.f), gsg_rgb(255, 140, 115), 230);
#undef PP
    gsgfx_rect(g, (int)bx - 2, (int)by - 2, 5, 5, gsg_rgb(77, 10, 15), 242);
    static const char *const SKULL[4] = {".##.", "####", "#..#", ".##."};
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (SKULL[y][x] == '#') gsgfx_pixel(g, (int)bx - 2 + x, (int)by - 2 + y, bone);
    if (r->hp < r->max_hp) {
        gsgfx_rect(g, (int)bx - 7, (int)by - 14, 14, 1, gsg_rgb(56, 10, 15), 230);
        gsgfx_rect(g, (int)bx - 7, (int)by - 14, (int)(14.f * clampf(r->hp / r->max_hp, 0, 1) + 0.5f), 1, gsg_rgb(242, 56, 61), 242);
    }
    if (r->flash > 0.35f)
        line_a(g, bx + r->aim_x * 8.f, by + r->aim_y * 8.f, bx + r->aim_x * 13.f, by + r->aim_y * 13.f, gsg_rgb(255, 115, 102), (int)(178 * r->flash));
}

/* ---- credits ------------------------------------------------------------------- */
/* Apolune 1K's music-synthesis screen (Main.gd _draw 707-753,
 * _draw_loading_astronaut 778): an astronaut adrift on warm burnt-orange space,
 * holding a red balloon on a string, both bobbing out of step over three
 * drifting star fields. The synthesis caption and dots give way to the credit. */
static void credit_shape(gsgfx *g, const float *xy, int n, uint16_t c)
{
    poly_fill(g, xy, n, c, 255);
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        thick_line(g, xy[i * 2], xy[i * 2 + 1], xy[j * 2], xy[j * 2 + 1], gsg_rgb(2, 2, 4), 255, 3.f);
    }
}

static void credit_astronaut(gsgfx *g, float px, float py)
{
    uint16_t orange = gsg_rgb(255, 87, 9), amber = gsg_rgb(255, 156, 10), black = gsg_rgb(4, 4, 5);
#define Q(x, y) px + (x), py + (y)
    /* Legs, boots and rear arm behind the body. */
    { float a[] = {Q(-7, 23), Q(8, 20), Q(30, 49), Q(19, 58), Q(5, 47)}; credit_shape(g, a, 5, amber); }
    { float a[] = {Q(10, 23), Q(24, 18), Q(43, 39), Q(36, 50), Q(22, 44)}; credit_shape(g, a, 5, amber); }
    { float a[] = {Q(19, 53), Q(31, 47), Q(42, 55), Q(39, 62), Q(26, 65)}; credit_shape(g, a, 5, black); }
    { float a[] = {Q(36, 44), Q(44, 37), Q(56, 44), Q(61, 51), Q(54, 56)}; credit_shape(g, a, 5, black); }
    { float a[] = {Q(16, -8), Q(33, -6), Q(45, 9), Q(37, 18), Q(22, 12)}; credit_shape(g, a, 5, amber); }
    { float a[] = {Q(39, 11), Q(47, 8), Q(52, 20), Q(47, 25), Q(39, 22)}; credit_shape(g, a, 5, black); }
    /* Outstretched arm and glove holding the string. */
    { float a[] = {Q(-15, -10), Q(-43, -11), Q(-50, -4), Q(-43, 3), Q(-13, 4)}; credit_shape(g, a, 5, amber); }
    gsgfx_disc(g, (int)(px - 54), (int)(py - 4), 7, black, 255);
    { float a[] = {Q(-14, -15), Q(12, -18), Q(25, -7), Q(22, 24), Q(3, 32), Q(-14, 23), Q(-20, 2)}; credit_shape(g, a, 7, orange); }
    /* Green helmet, blue visor, gold face. */
    { float a[] = {Q(-17, -15), Q(-20, -33), Q(-6, -42), Q(8, -39), Q(15, -25), Q(11, -17), Q(-1, -12)}; credit_shape(g, a, 7, gsg_rgb(51, 173, 9)); }
#undef Q
    gsgfx_disc(g, (int)(px - 8), (int)(py - 28), 10, black, 255);
    gsgfx_disc(g, (int)(px - 10), (int)(py - 28), 8, gsg_rgb(61, 84, 227), 255);
    gsgfx_disc(g, (int)(px - 3), (int)(py - 28), 7, gsg_rgb(255, 184, 15), 255);
    gsgfx_rect(g, (int)(px - 5), (int)(py - 31), 2, 5, black, 255);
    gsgfx_rect(g, (int)(px - 1), (int)(py - 31), 2, 5, black, 255);
    /* Chest panel with four lamps. */
    gsgfx_rect(g, (int)(px - 11), (int)(py - 7), 15, 10, black, 255);
    static const uint8_t LAMP[4][3] = {{255, 0, 0}, {50, 205, 50}, {255, 255, 0}, {0, 255, 255}};
    for (int i = 0; i < 4; i++)
        gsgfx_disc(g, (int)(px - 8 + i * 3), (int)(py - 3), 1, gsg_rgb(LAMP[i][0], LAMP[i][1], LAMP[i][2]), 255);
}

/* Decoding text: each character cycles random glyphs, dimmed, until its own
 * lock tick, then flashes white as it settles. Lock ticks run left to right
 * from `start` over `span`, with up to 6 ticks of jitter. The glyphs come from
 * a hash of the tick (changing every 3) and the character's place, so a
 * replay draws the same frames and the sim's own generator is untouched. */
static uint32_t decode_hash(uint32_t a, uint32_t b)
{
    uint32_t h = a * 2654435761u ^ (b + 0x9E3779B9u) * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}

static void decode_text(gsgfx *g, int y, int scale, uint16_t c, const char *str, int ticks, int start, int span, int salt, int x0)
{
    static const char POOL[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#$%&*+=?<>/";
    int n = (int)strlen(str);
    int x = x0 >= 0 ? x0 : (APO_W - pf_width(str, scale)) / 2;
    for (int i = 0; i < n; i++, x += 6 * scale) {
        if (str[i] == ' ') continue;
        int lock = start + (n > 1 ? span * i / (n - 1) : 0) + (int)(decode_hash((uint32_t)salt, (uint32_t)i) % 7u);
        char ch[2] = {str[i], 0};
        uint16_t col = c;
        if (ticks < lock) {
            ch[0] = POOL[decode_hash((uint32_t)(ticks / 3) * 131u + (uint32_t)salt, (uint32_t)i) % (sizeof POOL - 1)];
            col = mix565(c, gsg_rgb(48, 27, 14), 0.45f);
        } else if (ticks - lock < 8) col = mix565(c, gsg_rgb(255, 255, 255), 1.f - (ticks - lock) / 8.f);
        text_shadow(g, x, y, scale, col, ch);
    }
}

void draw_credits(gsgfx *g, int ticks)
{
    float t = ticks / 60.f;
    gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(48, 27, 14), 255);
    /* Three star fields drifting at their own speeds read as depth. */
    for (int layer = 0; layer < 3; layer++)
        for (int i = 0; i < 45; i++) {
            float x = fmodf((float)((i * 137 + layer * 71) % 480) + t * (4.f + layer * 8.f), 480.f);
            int y = (i * 79 + layer * 43 + i * i * 13) % 270;
            float b = 0.32f + layer * 0.2f;
            int sz = layer == 2 ? 2 : 1;
            gsgfx_rect(g, (int)x, y, sz, sz, gsg_rgb((uint8_t)(242 * b), (uint8_t)(158 * b), (uint8_t)(82 * b)), 255);
        }
    float drift = sinf(t * 0.48f) * 5.f, bob = sinf(t * 1.15f) * 5.f;
    float bx = 166.f + drift, by = 69.f + bob;
    float px = 269.f + drift, py = 142.f + sinf(t * 1.15f - 0.35f) * 5.f;
    float kx = bx, ky = by + 29.f, gx = px - 56.f, gy = py - 4.f;
    float rope[8] = {kx, ky, kx + 5.f, ky + 10.f, (kx + gx) * 0.5f + 2.f, (ky + gy) * 0.5f + 6.f, gx, gy};
    for (int i = 0; i < 3; i++) thick_line(g, rope[i * 2], rope[i * 2 + 1], rope[i * 2 + 2], rope[i * 2 + 3], gsg_rgb(3, 3, 5), 255, 3.f);
    for (int i = 0; i < 3; i++) line_a(g, rope[i * 2], rope[i * 2 + 1], rope[i * 2 + 2], rope[i * 2 + 3], gsg_rgb(153, 163, 173), 255);
    /* The red balloon, lit from the upper left. */
    gsgfx_disc(g, (int)(bx + 1), (int)(by + 1), 30, gsg_rgb(0, 0, 1), 255);
    gsgfx_disc(g, (int)bx, (int)by, 27, gsg_rgb(201, 4, 9), 255);
    gsgfx_disc(g, (int)(bx - 5), (int)(by - 6), 19, gsg_rgb(242, 6, 11), 255);
    gsgfx_disc(g, (int)(bx - 11), (int)(by - 12), 5, gsg_rgb(255, 102, 97), 204);
    { float a[] = {kx - 4, ky - 3, kx + 4, ky - 3, kx + 3, ky + 3, kx - 3, ky + 3}; credit_shape(g, a, 4, gsg_rgb(143, 3, 5)); }
    credit_astronaut(g, px, py);
    /* The title, as the title screen sets it: APOLUNE 1K in near-white at 3x
     * with GSG after it in teal, on one line above the balloon. */
    /* Text decodes in turn: title settled by 1 s, the credit line by about
     * 1.9 s and the Ko-fi line by 2.5 s. */
    {
        int wa = pf_width("APOLUNE 1K ", 3), wb = pf_width("GSG", 3), x0 = (APO_W - wa - wb) / 2;
        decode_text(g, 5, 3, gsg_rgb(235, 245, 255), "APOLUNE 1K", ticks, 6, 38, 1, x0);
        decode_text(g, 5, 3, gsg_rgb(115, 242, 217), "GSG", ticks, 46, 8, 2, x0 + wa);
    }
    decode_text(g, 216, 1, gsg_rgb(196, 219, 235), "THIS FREE GAME WAS MADE BY LOST ASTRONAUT STUDIOS", ticks, 50, 58, 3, -1);
    decode_text(g, 232, 1, gsg_rgb(255, 214, 120), "LIKE IT? TIP ME ON THE WEB KO-FI.COM/LAGAMES", ticks, 90, 54, 4, -1);
    /* After 5 s (300 ticks) an arcade INSERT COIN, red, double size, decoding
     * in 0.3 s and then blinking half a second on and half off. */
    if (ticks >= CREDITS_COIN_TICKS && (ticks < CREDITS_COIN_TICKS + 30 || ((ticks - CREDITS_COIN_TICKS) / 30) % 2 == 0))
        decode_text(g, 248, 2, gsg_rgb(255, 46, 46), "INSERT COIN", ticks, CREDITS_COIN_TICKS, 12, 5, -1);
}

void draw_world(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    for (int i = 0; i < MAX_BLASTS; i++) {
        apo_blast *b = &s->blasts[i];
        if (!b->alive) continue;
        float k = b->t / b->max;
        arc_a(g, b->x, b->y, b->r * (0.3f + 0.7f * k), 0, TAU_F, b->color, (int)(255 * (1 - k)));
        if (k < 0.3f) gsgfx_glow(g, (int)b->x, (int)b->y, (int)(b->r * 0.6f), mul565(b->color, 0.4f, 0.4f, 0.4f));
    }
    for (int i = 0; i < MAX_PICKUPS; i++)
        if (s->pickups[i].alive) draw_pickup(g, &s->pickups[i], s->elapsed);
    for (int i = 0; i < MAX_MINES; i++)
        if (s->mines[i].alive) draw_mine(g, &s->mines[i]);
    for (int i = 0; i < MAX_CRATES; i++)
        if (s->crates[i].alive) draw_crate(g, &s->crates[i]);
    for (int i = 0; i < MAX_COMETS; i++)
        if (s->comets[i].alive) draw_comet(g, &s->comets[i]);
    for (int i = 0; i < MAX_ASTEROIDS; i++)
        if (s->asteroids[i].alive) draw_asteroid(g, &s->asteroids[i]);
    for (int i = 0; i < MAX_EGGS; i++)
        if (s->eggs[i].alive) draw_egg(g, &s->eggs[i]);
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (s->enemies[i].alive) draw_enemy(g, &s->enemies[i]);
    /* Captured hulls draw over the swarm, each in a teal ring. */
    for (int i = 0; i < MAX_HIJACKS; i++) {
        const apo_enemy *h = &s->hijacks[i].e;
        if (!h->alive) continue;
        draw_enemy(g, h);
        arc_a(g, h->x, h->y, h->radius * 1.4f, 0, TAU_F, gsg_rgb(140, 255, 217), 178);
    }
    for (int i = 0; i < MAX_NIBBLERS; i++)
        if (s->nibblers[i].alive) draw_nibbler(g, &s->nibblers[i]);
    for (int i = 0; i < MAX_METEORS; i++)
        if (s->meteors[i].alive) draw_meteor(g, &s->meteors[i]);
    for (int i = 0; i < MAX_PIRATES; i++)
        if (s->pirates[i].alive) draw_pirate(g, &s->pirates[i]);
    for (int i = 0; i < MAX_EBEAMS; i++) {
        apo_ebeam *b = &s->ebeams[i];
        if (!b->alive) continue;
        if (!b->fired) {
            int a = (int)(60 + 120 * (b->t / EB_TELEGRAPH_F));
            line_a(g, b->x, b->y, b->x + b->dx * b->len, b->y + b->dy * b->len, gsg_rgb(255, 120, 90), ((int)(b->t * 20) & 1) ? a : a / 2);
        } else {
            for (int w = -2; w <= 2; w++)
                line_add(g, b->x - b->dy * w, b->y + b->dx * w, b->x + b->dx * b->len - b->dy * w, b->y + b->dy * b->len + b->dx * w,
                         w == 0 ? gsg_rgb(255, 240, 200) : gsg_rgb(160, 60, 40));
        }
    }
    if (p->beaming) {
        int hw = (int)(p->beam_w * 0.5f + 0.5f);
        float dx = p->beam_x1 - p->beam_x0, dy = p->beam_y1 - p->beam_y0, l = sqrtf(dx * dx + dy * dy);
        dx /= l; dy /= l;
        for (int w = -hw; w <= hw; w++)
            line_add(g, p->beam_x0 - dy * w, p->beam_y0 + dx * w, p->beam_x1 - dy * w, p->beam_y1 + dx * w,
                     w == 0 ? gsg_rgb(255, 255, 255) : mul565((uint16_t)p->beam_color, 0.6f, 0.6f, 0.6f));
    }
    if (p->cone_len > 0) {
        float tri[6] = {p->x, p->y,
                        p->x + cosf(p->angle - p->cone_half) * p->cone_len, p->y + sinf(p->angle - p->cone_half) * p->cone_len,
                        p->x + cosf(p->angle + p->cone_half) * p->cone_len, p->y + sinf(p->angle + p->cone_half) * p->cone_len};
        poly_fill(g, tri, 3, gsg_rgb(255, 72, 66), 90);
        line_a(g, tri[0], tri[1], tri[2], tri[3], gsg_rgb(255, 170, 150), 200);
        line_a(g, tri[0], tri[1], tri[4], tri[5], gsg_rgb(255, 170, 150), 200);
    }
    for (int i = 0; i < MAX_PBULLETS; i++)
        if (s->pshots[i].alive) draw_shot(g, &s->pshots[i], 0);
    for (int i = 0; i < MAX_EBULLETS; i++)
        if (s->eshots[i].alive) draw_shot(g, &s->eshots[i], 1);
    for (int i = 0; i < MAX_RSHOTS; i++)
        if (s->rshots[i].alive) draw_shot(g, &s->rshots[i], 1);
    for (int i = 0; i < MAX_BOLTS; i++)
        if (s->bolts[i].alive) draw_bolt(g, &s->bolts[i]);
    draw_player_lightning(s, g);
    for (int i = 0; i < MAX_CRATE_BURSTS; i++)
        if (s->crate_bursts[i].alive) draw_crate_burst(g, &s->crate_bursts[i]);
    for (int i = 0; i < MAX_MBLASTS; i++)
        if (s->mblasts[i].alive) draw_mblast(g, &s->mblasts[i]);
    for (int i = 0; i < MAX_VISITORS; i++)
        if (s->visitors[i].alive) draw_visitor(g, &s->visitors[i]);
    if (p->alive && !(p->invuln > 0 && ((int)(p->invuln * 15) & 1))) {
        float sc = player_scale(p);
        draw_player_ship(g, p->x, p->y, p->angle, p->ship_level, sc, p->hit_flash, p->thrusting, p->time_alive);
        draw_nose_tools(s, g);
        float ss = sc / 0.8f;
        if (p->shield_active && (p->energy > 0 || p->overshield > 0)) {
            float r = 9.5f * ss + 2.5f * sinf(p->time_alive * 9.f);
            int a = (int)(255 * (0.45f + 0.25f * sinf(p->time_alive * 12.f)));
            arc_a(g, p->x, p->y, r, p->angle - 2.2f, p->angle + 2.2f, gsg_rgb(115, 242, 255), a);
        }
        float rr = 12.f * ss + 2.f;
        if (p->overshield > 0) {
            float frac = clampf(p->overshield / 44.f, 0, 1);
            arc_a(g, p->x, p->y, rr, 0, TAU_F, gsg_rgb(158, 128, 242), (int)(255 * (0.2f + 0.2f * frac)));
            arc_a(g, p->x, p->y, rr, -PI_F * 0.5f, -PI_F * 0.5f + TAU_F * frac, gsg_rgb(204, 189, 250), (int)(255 * (0.55f + 0.25f * frac)));
        }
        for (int i = 0; i < 4; i++) {
            float life = p->shield_marks[i][1] / 0.42f;
            if (life <= 0) continue;
            float half = 0.35f + 0.55f * (1 - life), a = p->shield_marks[i][0];
            arc_a(g, p->x, p->y, rr, a - half, a + half, gsg_rgb(255, 255, 255), (int)(255 * (0.3f + 0.65f * life)));
            if (life > 0.45f) arc_a(g, p->x, p->y, rr + 1, a - half, a + half, gsg_rgb(255, 255, 255), (int)(200 * life));
        }
        if (p->charge > 0.01f) {
            float cr = 10.5f * ss + 5.f;
            arc_a(g, p->x, p->y, cr, 0, TAU_F, gsg_rgb(128, 115, 102), 70);
            arc_a(g, p->x, p->y, cr, -PI_F * 0.5f, -PI_F * 0.5f + TAU_F * p->charge, gsg_rgb(255, 242, 153), (int)(255 * (0.35f + 0.5f * p->charge)));
        }
    }
    for (int i = 0; i < MAX_PARTS; i++) {
        apo_part *q = &s->parts[i];
        if (q->life <= 0) continue;
        uint16_t c = gsgfx_scale(q->color, (int)(256 * clampf(q->life / q->max, 0, 1)));
        if (q->size > 1) {
            gsgfx_pixel_add(g, (int)q->x, (int)q->y, c);
            gsgfx_pixel_add(g, (int)q->x + 1, (int)q->y, c);
            gsgfx_pixel_add(g, (int)q->x, (int)q->y + 1, c);
            gsgfx_pixel_add(g, (int)q->x + 1, (int)q->y + 1, c);
        } else gsgfx_pixel_add(g, (int)q->x, (int)q->y, c);
    }
    draw_nuke(s, g);
    if (s->warp_t > 0) {
        /* Hyperspace streaks radiate from the ship while the locale changes. */
        float k = 1.f - fabsf((float)s->warp_t / 45.f - 1.f);
        uint16_t c = rgb565(APO_BIOMES[s->biome].accent);
        for (int i = 0; i < 140; i++) {
            float a = TAU_F * (float)((i * 2654435761u) & 0xFFFF) / 65536.f;
            float r0 = 20.f + (float)((i * 40503u) % 300) * k, len = 10.f + 70.f * k;
            line_add(g, p->x + cosf(a) * r0, p->y + sinf(a) * r0, p->x + cosf(a) * (r0 + len), p->y + sinf(a) * (r0 + len), gsgfx_scale(c, (int)(256 * k)));
        }
        if (s->warp_t > 35 && s->warp_t < 55) gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(255, 255, 255), (int)(200 * (1.f - fabsf((float)s->warp_t - 45.f) / 10.f)));
    }
}

/* ---- HUD -------------------------------------------------------------------------- */
static void bar(gsgfx *g, int x, int y, int w, int h, float frac, uint16_t c, uint16_t back)
{
    gsgfx_rect(g, x - 1, y - 1, w + 2, h + 2, gsg_rgb(0, 0, 0), 160);
    gsgfx_rect(g, x, y, w, h, back, 200);
    gsgfx_rect(g, x, y, (int)(w * clampf(frac, 0, 1)), h, c, 255);
}

/* SHD gauge: a clean bar of the energy your shield draws on, pulsing
 * toward white with a SHIELD readout while X or Y holds it up, and the
 * overshield charge as a violet strip along its lower edge. */
#define SG_X 30
#define SG_Y 21
#define SG_W 64
#define SG_H 4
static void shield_gauge(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    int up = p->shield_active;
    float pulse = up ? 0.5f + 0.5f * sinf(s->elapsed * 14.f) : 0.f;
    uint16_t c = up ? mix565(gsg_rgb(115, 242, 255), gsg_rgb(255, 255, 255), 0.5f * pulse) : gsg_rgb(70, 160, 200);
    bar(g, SG_X, SG_Y, SG_W, SG_H, p->energy / fmaxf(p->energy_max, 1), c, gsg_rgb(15, 30, 50));
    float os = clampf(p->overshield / 44.f, 0, 1);
    if (os > 0) gsgfx_rect(g, SG_X, SG_Y + SG_H - 1, (int)(SG_W * os), 2, gsg_rgb(170, 140, 255), 230);
    if (up) text_shadow(g, SG_X + SG_W + 5, SG_Y - 1, 1, c, "SHIELD");
}

/* Keypad slot strip, bottom centre: each cell shows its key, the gun's code
 * (01-45) and a swatch in the gun's colour. A dot marks a reprogrammed slot,
 * a white frame marks the gun now on Y. While reprogramming, a panel above it
 * shows the mode, the target slot and the digits typed; afterwards it shows
 * the outcome for a moment. */
#define KS_W 24
#define KS_H 15
#define KS_GAP 1
#define KS_X0 ((APO_W - (KSLOTS * KS_W + (KSLOTS - 1) * KS_GAP)) / 2)
#define KS_Y (APO_H - KS_H - 3)

static void draw_keyslots(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    char buf[64];
    int blink = (s->mode_t / 8) & 1;
    int target = -1;
    if (p->kp_mode == KP_CODE_DIGITS) target = p->kp_slot;
    else if (p->kp_note_t > 0 && p->kp_note != KN_ABORT && p->kp_note != KN_RESET) target = p->kp_note_slot;
    for (int k = 0; k < KSLOTS; k++) {
        int x = KS_X0 + k * (KS_W + KS_GAP), y = KS_Y;
        const apo_weapon *w = &APO_WEAPONS[p->kslot[k]];
        uint16_t wc = c8(w->color);
        int choosing = p->kp_mode == KP_RANDOM_SLOT || p->kp_mode == KP_CODE_SLOT;
        gsgfx_rect(g, x, y, KS_W, KS_H, gsg_rgb(4, 6, 14), choosing ? 235 : 190);
        uint16_t edge = gsgfx_scale(wc, 110);
        if (p->weapon[0] == p->kslot[k]) edge = gsg_rgb(255, 255, 255);
        if (choosing && blink) edge = gsg_rgb(255, 230, 120);
        if (k == target && blink) edge = gsg_rgb(255, 230, 120);
        gsgfx_frame(g, x, y, KS_W, KS_H, edge);
        char key[2] = {(char)('0' + (k + 1) % 10), 0};
        pf_text(g, x + 2, y + 2, 1, gsg_rgb(150, 165, 195), key);
        gsgfx_rect(g, x + 9, y + 2, 1, 7, gsg_rgb(60, 66, 84), 255);
        snprintf(buf, sizeof buf, "%02d", p->kslot[k] + 1);
        pf_text(g, x + KS_W - 12, y + 2, 1, gsg_rgb(235, 242, 255), buf);
        gsgfx_rect(g, x + 2, y + KS_H - 4, KS_W - 4, 2, wc, 255);
        if (p->kslot_custom & (1 << k)) gsgfx_rect(g, x + 2, y + 10, 5, 1, gsg_rgb(255, 200, 90), 255);
    }

    int mode = p->kp_mode, note = p->kp_note_t > 0 ? p->kp_note : KN_NONE;
    if (mode == KP_IDLE && note == KN_NONE) return;
    int pw = 220, ph = 34, px = (APO_W - pw) / 2, py = KS_Y - ph - 4;
    uint16_t random_c = gsg_rgb(220, 150, 255), code_c = gsg_rgb(110, 225, 255);
    uint16_t head = mode == KP_RANDOM_SLOT ? random_c : code_c;
    if (mode == KP_IDLE) head = note == KN_NO_SUCH || note == KN_LOCKED ? gsg_rgb(255, 110, 100)
                              : note == KN_ABORT ? gsg_rgb(150, 160, 185)
                              : note == KN_RESET ? rgb565(APO_BIOMES[s->biome].accent) : gsg_rgb(140, 255, 160);
    int a = mode != KP_IDLE ? 230 : imin(230, p->kp_note_t * 8);
    gsgfx_rect(g, px, py, pw, ph, gsg_rgb(4, 6, 14), a);
    gsgfx_frame(g, px, py, pw, ph, gsgfx_scale(head, a + 1));
    const char *l1 = "", *l3 = "";
    char l2[64] = "";
    switch (mode) {
    case KP_RANDOM_SLOT:
        l1 = "REPROGRAM: RANDOM";
        snprintf(l2, sizeof l2, "SLOT %c", blink ? '_' : ' ');
        l3 = "PRESS 0-9 FOR A SLOT   * OR # ABORTS";
        break;
    case KP_CODE_SLOT:
        l1 = "REPROGRAM: CODE";
        snprintf(l2, sizeof l2, "SLOT %c   CODE --", blink ? '_' : ' ');
        l3 = "PRESS 0-9 FOR A SLOT   * OR # ABORTS";
        break;
    case KP_CODE_DIGITS:
        l1 = "REPROGRAM: CODE";
        if (p->kp_digits == 0) snprintf(l2, sizeof l2, "SLOT %d   CODE %c-", (p->kp_slot + 1) % 10, blink ? '_' : ' ');
        else snprintf(l2, sizeof l2, "SLOT %d   CODE %d%c", (p->kp_slot + 1) % 10, p->kp_code, blink ? '_' : ' ');
        l3 = "TYPE GUN CODE 01-45   * OR # ABORTS";
        break;
    default:
        switch (note) {
        case KN_SET_RANDOM: case KN_SET_CODE:
            l1 = note == KN_SET_RANDOM ? "RANDOM GUN SET" : "CODE GUN SET";
            snprintf(l2, sizeof l2, "SLOT %d = %02d %s", (p->kp_note_slot + 1) % 10, p->kp_note_w + 1, APO_WEAPONS[p->kp_note_w].name);
            break;
        case KN_NO_SUCH:
            l1 = "NO SUCH GUN";
            snprintf(l2, sizeof l2, "CODE %02d   USE 01-%d", p->kp_note_code, APO_WEAPON_COUNT);
            break;
        case KN_LOCKED:
            l1 = "GUN LOCKED";
            snprintf(l2, sizeof l2, "%02d %s: ECHELON %d", p->kp_note_code, APO_WEAPONS[p->kp_note_w].name, APO_WEAPONS[p->kp_note_w].req);
            break;
        case KN_ABORT: l1 = "REPROGRAM ABORTED"; break;
        case KN_RESET: l1 = "SLOTS RESET TO BEST 10"; break;
        }
    }
    uint16_t txt = gsgfx_scale(gsg_rgb(235, 242, 255), a + 1);
    text_center(g, py + 4, 1, gsgfx_scale(head, a + 1), l1);
    if (l2[0]) text_center(g, py + 14, 1, txt, l2);
    if (l3[0]) text_center(g, py + 24, 1, gsgfx_scale(gsg_rgb(130, 145, 175), a + 1), l3);
}

/* ---- GameStation Go controller schematic ------------------------------------------ */
/* Positions and proportions follow AGSGE's device skin (src/sim/skin.cpp) at a
 * quarter of its size: paddle, D-pad and trackball down the left, screen in the
 * middle, face buttons and keypad on the right, shoulders on top and
 * Select / Start / Home / Coin under the screen. Highlighted controls glow. */
static void round_box(gsgfx *g, int x, int y, int w, int h, int r, uint16_t c, int a)
{
    gsgfx_rect(g, x + r, y, w - 2 * r, h, c, a);
    gsgfx_rect(g, x, y + r, r, h - 2 * r, c, a);
    gsgfx_rect(g, x + w - r, y + r, r, h - 2 * r, c, a);
    /* Quarter discs at the corners, drawn pixel by pixel so alpha stays even. */
    for (int dy = 0; dy < r; dy++)
        for (int dx = 0; dx < r; dx++) {
            int ox = r - dx - 1, oy = r - dy - 1;
            if (ox * ox + oy * oy >= r * r) continue;
            gsgfx_pixel_a(g, x + dx, y + dy, c, a);
            gsgfx_pixel_a(g, x + w - 1 - dx, y + dy, c, a);
            gsgfx_pixel_a(g, x + dx, y + h - 1 - dy, c, a);
            gsgfx_pixel_a(g, x + w - 1 - dx, y + h - 1 - dy, c, a);
        }
}

static void label_center(gsgfx *g, int cx, int y, uint16_t c, const char *str)
{
    pf_text(g, cx - pf_width(str, 1) / 2, y, 1, c, str);
}

void draw_controller(gsgfx *g, int ox, int oy, unsigned hi, float t, int *screen_xywh)
{
    uint16_t glow = gsg_rgb(56, 214, 255);
    int pulse = 150 + (int)(100 * sinf(t * 6.f));
    uint16_t lab = gsg_rgb(138, 144, 160), lab_hi = gsg_rgb(200, 245, 255);
    uint16_t key = gsg_rgb(74, 77, 87), key_hi = gsg_rgb(142, 134, 112);
    #define HI(bit) ((hi & (bit)) != 0)
    #define GLOW(cx, cy, r) gsgfx_glow(g, (cx), (cy), (r), gsgfx_scale(glow, pulse))

    /* Shoulders, behind the body. */
    static const struct { int x; const char *l; } sh[4] = {{17, "L2"}, {52, "L1"}, {325, "R1"}, {360, "R2"}};
    for (int i = 0; i < 4; i++) {
        int on = HI(CT_SHOULDER);
        if (on) GLOW(ox + sh[i].x + 16, oy + 8, 22);
        round_box(g, ox + sh[i].x, oy + 3, 32, 14, 3, on ? gsg_rgb(106, 112, 128) : gsg_rgb(58, 62, 72), 255);
        label_center(g, ox + sh[i].x + 16, oy + 4, on ? lab_hi : lab, sh[i].l);
    }
    /* Body and screen bezel. */
    round_box(g, ox + 5, oy + 10, 400, 190, 23, gsg_rgb(36, 38, 44), 255);
    round_box(g, ox + 6, oy + 11, 398, 188, 22, gsg_rgb(30, 32, 37), 255);
    gsgfx_rect(g, ox + 75, oy + 197, 260, 1, gsg_rgb(224, 99, 42), 200);
    round_box(g, ox + 71, oy + 22, 268, 162, 6, gsg_rgb(8, 9, 11), 255);
    int sx = ox + 77, sy = oy + 28, sw = 256, sh2 = 150;
    gsgfx_rect(g, sx, sy, sw, sh2, gsg_rgb(2, 3, 8), 255);
    if (screen_xywh) { screen_xywh[0] = sx; screen_xywh[1] = sy; screen_xywh[2] = sw; screen_xywh[3] = sh2; }

    /* Paddle. */
    int pcx = ox + 38, pcy = oy + 50;
    if (HI(CT_PADDLE)) GLOW(pcx, pcy, 30);
    gsgfx_disc(g, pcx, pcy, 18, gsg_rgb(11, 12, 14), 255);
    for (int i = 0; i < 24; i++) {
        float a = TAU_F * i / 24;
        gsgfx_pixel(g, pcx + (int)lroundf(cosf(a) * 15), pcy + (int)lroundf(sinf(a) * 15), gsg_rgb(85, 89, 106));
    }
    gsgfx_disc(g, pcx, pcy, 13, HI(CT_PADDLE) ? gsg_rgb(96, 102, 120) : gsg_rgb(60, 64, 76), 255);
    float pa = HI(CT_PADDLE) ? sinf(t * 1.5f) * 2.4f : 0.f;
    gsgfx_line(g, pcx + (int)(sinf(pa) * 3), pcy - (int)(cosf(pa) * 3), pcx + (int)(sinf(pa) * 11), pcy - (int)(cosf(pa) * 11), gsg_rgb(242, 242, 242), 0);
    label_center(g, pcx, pcy + 21, HI(CT_PADDLE) ? lab_hi : lab, "PADDLE");

    /* D-pad. */
    int dcx = ox + 38, dcy = oy + 107;
    if (HI(CT_DPAD)) GLOW(dcx, dcy, 26);
    uint16_t dc = HI(CT_DPAD) ? gsg_rgb(96, 102, 120) : gsg_rgb(60, 64, 76);
    round_box(g, dcx - 5, dcy - 16, 11, 33, 2, dc, 255);
    round_box(g, dcx - 16, dcy - 5, 33, 11, 2, dc, 255);
    gsgfx_disc(g, dcx, dcy, 3, gsg_rgb(30, 32, 37), 255);

    /* Trackball. */
    int bcx = ox + 38, bcy = oy + 165;
    if (HI(CT_BALL)) GLOW(bcx, bcy, 34);
    gsgfx_disc(g, bcx, bcy, 21, gsg_rgb(6, 6, 7), 255);
    gsgfx_disc(g, bcx, bcy, 17, HI(CT_BALL) ? gsg_rgb(240, 84, 66) : gsg_rgb(170, 52, 40), 255);
    gsgfx_disc(g, bcx - 5, bcy - 6, 5, gsg_rgb(255, 160, 140), 90);
    if (HI(CT_BALL)) {
        float a = t * 2.f;
        int ax = (int)(cosf(a) * 26), ay = (int)(sinf(a) * 26);
        gsgfx_line(g, bcx + ax / 2, bcy + ay / 2, bcx + ax, bcy + ay, lab_hi, 0);
    }
    label_center(g, bcx, bcy + 24, HI(CT_BALL) ? lab_hi : lab, "TRACKBALL");

    /* Face buttons: Y left, X top, A right, B bottom, in AGSGE's skin colours. */
    static const struct { int dx, dy; const char *l; uint8_t r, gg, b; } face[4] = {
        {0, -1, "X", 79, 141, 255}, {1, 0, "A", 255, 79, 94}, {0, 1, "B", 255, 194, 63}, {-1, 0, "Y", 63, 214, 138}};
    int fcx = ox + 371, fcy = oy + 54;
    if (HI(CT_FACE)) GLOW(fcx, fcy, 30);
    for (int i = 0; i < 4; i++) {
        int x = fcx + face[i].dx * 14, y = fcy + face[i].dy * 14;
        uint16_t c = gsg_rgb(face[i].r, face[i].gg, face[i].b);
        gsgfx_disc(g, x, y, 8, gsg_rgb(12, 12, 14), 255);
        gsgfx_disc(g, x, y, 7, HI(CT_FACE) ? c : gsgfx_scale(c, 120), 255);
        pf_text(g, x - 2, y - 3, 1, gsg_rgb(16, 16, 20), face[i].l);
    }

    /* Keypad: phone order, * 0 # on the bottom row. */
    static const char *kl = "123456789*0#";
    int kx0 = ox + 345, ky0 = oy + 106;
    if (HI(CT_KEYPAD)) GLOW(kx0 + 26, ky0 + 31, 44);
    round_box(g, kx0 - 4, ky0 - 4, 61, 70, 4, gsg_rgb(16, 17, 20), 255);
    for (int i = 0; i < 12; i++) {
        int x = kx0 + (i % 3) * 18, y = ky0 + (i / 3) * 16;
        round_box(g, x, y, 16, 13, 2, HI(CT_KEYPAD) ? key_hi : key, 255);
        char c[2] = {kl[i], 0};
        pf_text(g, x + 6, y + 3, 1, gsg_rgb(240, 240, 240), c);
    }
    label_center(g, kx0 + 26, ky0 + 66, HI(CT_KEYPAD) ? lab_hi : lab, "KEYPAD");

    /* System buttons under the screen. */
    static const struct { int x; unsigned bit; const char *l; } sys[4] = {
        {127, CT_SELECT, "SELECT"}, {170, CT_START, "START"}, {212, CT_HOME, "HOME"}, {255, CT_COIN, "COIN"}};
    for (int i = 0; i < 4; i++) {
        int on = HI(sys[i].bit);
        int x = ox + sys[i].x, y = oy + 186;
        if (on) GLOW(x + 14, y + 4, 18);
        round_box(g, x, y, 28, 9, 4, on ? gsg_rgb(106, 112, 128) : gsg_rgb(58, 62, 72), 255);
        label_center(g, x + 14, y + 11, on ? lab_hi : lab, sys[i].l);
    }
    #undef HI
    #undef GLOW
}

/* ---- star merchant ------------------------------------------------------------ */
/* Ware pictograms, after UI.gd _draw_merchant_icon: the ram is the yellow V
 * the ship wears, the drill an auger, overshield two violet rings, the
 * fatman its own icon, and a gun a stock and barrel with its family's mark in
 * its own colour. */
void draw_ware_icon(gsgfx *g, const apo_ware *it, int x, int y)
{
    float cx = (float)x, cy = (float)y;
    switch (it->id) {
    case MI_RAM: {
        float a[6] = {cx - 9, cy - 8, cx + 7, cy, cx - 9, cy - 1}, b[6] = {cx - 9, cy + 8, cx + 7, cy, cx - 9, cy + 1};
        poly_fill(g, a, 3, gsg_rgb(255, 217, 71), 255);
        poly_fill(g, b, 3, gsg_rgb(219, 179, 51), 255);
        break;
    }
    case MI_DRILL: {
        uint16_t steel = gsg_rgb(209, 219, 235);
        line_a(g, cx - 10, cy + 6, cx + 7, cy - 4, steel, 255);
        line_a(g, cx - 10, cy + 7, cx + 7, cy - 3, steel, 255);
        for (int k = 0; k < 3; k++) line_a(g, cx - 6 + k * 5, cy + 4 - k * 3, cx - 9 + k * 5, cy + 1 - k * 3, steel, 255);
        gsgfx_rect(g, x + 7, y - 5, 2, 2, gsg_rgb(255, 224, 128), 255);
        break;
    }
    case MI_SHIELD:
        arc_a(g, cx, cy, 9, 0, TAU_F, gsg_rgb(191, 128, 255), 255);
        arc_a(g, cx, cy, 8, 0, TAU_F, gsg_rgb(191, 128, 255), 255);
        arc_a(g, cx, cy, 5, -PI_F * 0.8f, PI_F * 0.8f, gsg_rgb(230, 204, 255), 255);
        arc_a(g, cx, cy, 4, -PI_F * 0.8f, PI_F * 0.8f, gsg_rgb(230, 204, 255), 255);
        break;
    case MI_BOMB: draw_special_icon(g, SP_FATMAN, x, y - 1, 0, 255); break;
    case MI_VISITOR: {
        /* One saucer per place the bundle buys. */
        int n = imax(1, imin(3, it->arg));
        float sz = n == 1 ? 1.f : 0.6f;
        for (int k = 0; k < n; k++) {
            float ox = cx + (k - (n - 1) * 0.5f) * 10.f;
            gsgfx_disc(g, (int)ox, (int)(cy - 4 * sz), (int)(4 * sz + 0.5f), gsg_rgb(102, 217, 140), 255);
            gsgfx_rect(g, (int)(ox - 9 * sz), (int)(cy + 1 * sz), (int)(18 * sz), imax(1, (int)(4 * sz)), gsg_rgb(204, 89, 255), 255);
            line_a(g, ox - 6 * sz, cy + 5 * sz, ox + 6 * sz, cy + 5 * sz, gsg_rgb(242, 153, 255), 255);
        }
        break;
    }
    case MI_WEAPON: {
        const apo_weapon *w = &APO_WEAPONS[it->arg];
        uint16_t c = rgb565(w->color), stock = gsg_rgb(153, 173, 194);
        gsgfx_rect(g, x - 10, y + 3, 11, 3, stock, 255);
        line_a(g, cx - 3, cy + 5, cx - 5, cy + 9, stock, 255);
        line_a(g, cx - 2, cy + 5, cx - 4, cy + 9, stock, 255);
        switch (w->kind) {
        case WK_BEAM: case WK_LASER: case WK_RAIL: case WK_ION:
            line_a(g, cx + 1, cy, cx + 12, cy - 5, c, 255);
            line_a(g, cx + 1, cy + 1, cx + 12, cy - 4, c, 255);
            break;
        case WK_BOMB: case WK_GRENADE: case WK_BARREL: case WK_NAPALM:
            gsgfx_disc(g, x + 7, y - 2, 4, c, 255);
            line_a(g, cx + 7, cy - 7, cx + 9, cy - 9, gsg_rgb(255, 255, 255), 255);
            break;
        case WK_ORB: case WK_GLOB: case WK_STICKY:
            gsgfx_disc(g, x + 7, y - 2, 4, c, 255);
            arc_a(g, cx + 7, cy - 2, 6, PI_F, TAU_F, c, 255);
            break;
        case WK_WAVE: case WK_PUSH: case WK_CONE: case WK_FLAME: case WK_CRYO:
            arc_a(g, cx + 1, cy + 1, 9, -PI_F * 0.65f, PI_F * 0.1f, c, 255);
            arc_a(g, cx + 1, cy + 1, 8, -PI_F * 0.65f, PI_F * 0.1f, c, 255);
            break;
        case WK_GRAPPLE:
            line_a(g, cx, cy, cx + 10, cy - 5, c, 255);
            arc_a(g, cx + 9, cy - 5, 3, -PI_F, 0.3f, c, 255);
            break;
        case WK_MISSILE: case WK_SMART: case WK_TORPEDO: case WK_SQUID: {
            float tri[6] = {cx + 12, cy - 5, cx + 2, cy - 6, cx + 3, cy};
            poly_fill(g, tri, 3, c, 255);
            break;
        }
        default: {
            int n = imax(1, imin(3, w->count));
            for (int k = 0; k < n; k++) gsgfx_rect(g, x + 4 + k * 3, y - 1 - (k - n / 2) * 3, 2, 2, c, 255);
            break;
        }
        }
        if (w->pierce > 0) line_a(g, cx + 2, cy - 8, cx + 10, cy - 8, c, 160);
        if (w->charge) arc_a(g, cx - 5, cy - 3, 3, 0, TAU_F, c, 200);
        break;
    }
    default: break;
    }
}

/* UI.gd _draw_merchant at 480x270: the merchant's ship crossing the top, a
 * pie clock of the visit, spacebucks, and a 6 x 3 page of wares with prices,
 * the chosen one framed, an arrow under it and a ring filling while A is held. */
static void draw_merchant(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    char buf[64];
    uint16_t accent = gsg_rgb(115, 242, 217), accent_dim = gsg_rgb(46, 97, 87);
    uint16_t text = gsg_rgb(209, 230, 242), dim = gsg_rgb(110, 125, 150);
    /* Clock: a pie that empties as the visit runs down. */
    int cx = 80, cy = 66;
    float frac = clampf(s->m_time / MERCHANT_TIME, 0, 1);
    gsgfx_disc(g, cx, cy, 16, gsg_rgb(8, 13, 23), 230);
    if (frac > 0) {
        int segs = imax(1, (int)ceilf(frac * 40.f));
        float pie[2 * 44];
        pie[0] = (float)cx; pie[1] = (float)cy;
        for (int i = 0; i <= segs; i++) {
            float a = -PI_F * 0.5f + TAU_F * frac * i / segs;
            pie[2 + i * 2] = cx + cosf(a) * 14.f;
            pie[3 + i * 2] = cy + sinf(a) * 14.f;
        }
        if (frac >= 0.999f) gsgfx_disc(g, cx, cy, 14, gsg_rgb(92, 224, 199), 205);
        else for (int i = 0; i < segs; i++) {
            float tri[6] = {pie[0], pie[1], pie[2 + i * 2], pie[3 + i * 2], pie[4 + i * 2], pie[5 + i * 2]};
            poly_fill(g, tri, 3, gsg_rgb(92, 224, 199), 205);
        }
    }
    arc_a(g, (float)cx, (float)cy, 16.f, 0, TAU_F, accent, 255);
    snprintf(buf, sizeof buf, "%d", (int)ceilf(s->m_time));
    pf_text(g, cx - pf_width(buf, 1) / 2, cy - 3, 1, gsg_rgb(255, 255, 255), buf);
    text_shadow(g, 385 - pf_width("SPACEBUCKS", 1) / 2, 43, 1, gsg_rgb(255, 199, 89), "SPACEBUCKS");
    snprintf(buf, sizeof buf, "%d", p->coins);
    text_shadow(g, 385 - pf_width(buf, 2) / 2, 54, 2, gsg_rgb(255, 235, 148), buf);
    /* The ship flies over the readouts on its way in and out. */
    int sx = (int)s->m_x - 64, sy = 60 - 24;
    for (int y = 0; y < 48; y++)
        for (int x = 0; x < 128; x++) {
            uint16_t c = MERCHANT_SPRITE[y * 128 + x];
            if (c) gsgfx_pixel(g, sx + x, sy + y, c);
        }
    if (s->m_state != 2) return;
    int page = s->m_sel / MERCHANT_PAGE, start = page * MERCHANT_PAGE;
    int count = imin(MERCHANT_PAGE, s->m_n - start);
    for (int i = 0; i < count; i++) {
        int index = start + i;
        apo_ware *it = &s->m_items[index];
        int x = 45 + (i % MERCHANT_COLUMNS) * 66, y = 100 + (i / MERCHANT_COLUMNS) * 45;
        int sel = index == s->m_sel, afford = p->coins >= it->price;
        gsgfx_rect(g, x - 27, y - 14, 54, 35, gsg_rgb(6, 10, 18), 235);
        gsgfx_frame(g, x - 27, y - 14, 54, 35, sel ? accent : accent_dim);
        draw_ware_icon(g, it, x, y);
        /* Keypad digit for the cells it can reach, and a gun's code. */
        if (i < 10) {
            snprintf(buf, sizeof buf, "%d", (i + 1) % 10);
            pf_text(g, x - 25, y - 12, 1, sel ? accent : dim, buf);
        }
        if (it->id == MI_WEAPON) {
            snprintf(buf, sizeof buf, "%02d", it->arg + 1);
            pf_text(g, x + 25 - pf_width(buf, 1), y - 12, 1, dim, buf);
        }
        snprintf(buf, sizeof buf, "$%d", it->price);
        pf_text(g, x - pf_width(buf, 1) / 2, y + 10, 1, afford ? gsg_rgb(255, 204, 89) : dim, buf);
        if (sel) {
            float pulse = 0.55f + 0.45f * sinf(s->elapsed * 6.f);
            int a = (int)(255 * pulse), ay = y + 25;
            float tri[6] = {(float)x, ay - 5.f, x - 4.f, (float)ay, x + 4.f, (float)ay};
            poly_fill(g, tri, 3, gsg_rgb(166, 255, 224), a);
            gsgfx_rect(g, x - 1, ay, 2, 3, gsg_rgb(166, 255, 224), a);
            if (s->m_hold > 0) {
                float end = -PI_F * 0.5f + TAU_F * s->m_hold / MERCHANT_HOLD;
                arc_a(g, (float)x, (float)y, 16.f, -PI_F * 0.5f, end, gsg_rgb(255, 230, 128), 255);
                arc_a(g, (float)x, (float)y, 15.f, -PI_F * 0.5f, end, gsg_rgb(255, 230, 128), 255);
            }
        }
    }
    if (s->m_n > 0) {
        apo_ware *it = &s->m_items[s->m_sel];
        static const char *const ufos[3] = {"PURPLE UFO", "TWO UFOS", "THREE UFOS"};
        const char *name = it->id == MI_RAM ? "BATTERING RAM" : it->id == MI_DRILL ? "HULL DRILL"
                         : it->id == MI_SHIELD ? "OVERSHIELD" : it->id == MI_BOMB ? "FATMAN"
                         : it->id == MI_VISITOR ? ufos[imax(1, imin(3, it->arg)) - 1] : APO_WEAPONS[it->arg].name;
        if (it->id == MI_WEAPON) snprintf(buf, sizeof buf, "%s %02d  $%d", name, it->arg + 1, it->price);
        else snprintf(buf, sizeof buf, "%s  $%d", name, it->price);
        text_center(g, 239, 1, text, buf);
        text_center(g, 253, 1, dim, "D-PAD PADDLE OR KEYPAD PICKS   HOLD A 3 SEC BUYS   B LEAVES");
        int pages = (s->m_n + MERCHANT_PAGE - 1) / MERCHANT_PAGE;
        if (pages > 1) {
            snprintf(buf, sizeof buf, "%d/%d", page + 1, pages);
            pf_text(g, 474 - pf_width(buf, 1), 239, 1, dim, buf);
        }
    }
}

/* The friendly saucer, after Visitor.gd draw: engine wash, a dark-bellied
 * purple oval with its rim picked out, three pink gems, the green pilot
 * under a pale glass dome, a muzzle flash along its aim and a red seam
 * once it has been hit. */
static void oval_pts(float cx, float cy, float rx, float ry, float *xy)
{
    for (int i = 0; i < 12; i++) {
        float a = TAU_F * i / 12.f;
        xy[i * 2] = cx + cosf(a) * rx;
        xy[i * 2 + 1] = cy + sinf(a) * ry;
    }
}

static void draw_visitor(gsgfx *g, const apo_visitor *v)
{
    float bob = sinf(v->age * 2.4f) * 0.8f;
    float bx = floorf(v->x), by = floorf(v->y) + bob;
    float f = clampf(v->flash, 0, 1);
    uint16_t hull = mix565(gsg_rgb(140, 46, 158), gsg_rgb(255, 255, 255), f);
    uint16_t rim = mix565(gsg_rgb(189, 87, 214), gsg_rgb(255, 255, 255), f);
    uint16_t gem = gsg_rgb(245, 107, 219);
    float xy[24];
    gsgfx_disc(g, (int)bx, (int)(by + 4), 4, gsg_rgb(184, 107, 255), 46);
    oval_pts(bx, by + 1.5f, 8.5f, 4.2f, xy);
    poly_fill(g, xy, 12, gsg_rgb(92, 26, 107), 255);
    oval_pts(bx, by, 8.5f, 3.4f, xy);
    poly_fill(g, xy, 12, hull, 255);
    for (int i = 0; i < 8; i++) {
        float a0 = PI_F + TAU_F * i / 8.f, a1 = PI_F + TAU_F * (i + 1) / 8.f;
        line_a(g, bx + cosf(a0) * 8.5f, by + sinf(a0) * 3.4f + 0.4f, bx + cosf(a1) * 8.5f, by + sinf(a1) * 3.4f + 0.4f, rim, 255);
    }
    for (int k = -1; k <= 1; k++) {
        int gx = (int)(bx + k * 6), gy = (int)(by + (k == 0 ? 2 : 1));
        gsgfx_rect(g, gx, gy, 2, 2, gem, 255);
        gsgfx_pixel_a(g, gx, gy, gsg_rgb(255, 219, 255), 230);
    }
    int hx = (int)bx, hy = (int)(by - 5);
    gsgfx_disc(g, hx, hy, 3, gsg_rgb(87, 204, 92), 255);
    gsgfx_disc(g, hx - 1, hy - 1, 1, gsg_rgb(133, 240, 140), 255);
    gsgfx_rect(g, hx, hy - 1, 2, 1, gsg_rgb(13, 26, 15), 255);
    gsgfx_pixel_a(g, hx + 1, hy - 1, gsg_rgb(255, 255, 255), 230);
    gsgfx_disc(g, hx, hy, 5, gsg_rgb(140, 204, 255), 51);
    gsgfx_disc(g, hx, hy + 1, 4, gsg_rgb(107, 168, 242), 31);
    arc_a(g, (float)hx, (float)hy, 5.f, PI_F * 1.10f, PI_F * 1.90f, gsg_rgb(217, 242, 255), 153);
    if (v->flash > 0.2f)
        line_a(g, bx + v->aim_x * 7, by + v->aim_y * 7, bx + v->aim_x * 11, by + v->aim_y * 11, gsg_rgb(255, 179, 255), (int)(178 * v->flash));
    if (v->hp < 15.f) line_a(g, bx - 5, by, bx + 4, by + 1, gsg_rgb(242, 64, 77), 204);
}

/* Nose tools, after Player.gd: the drill takes the nose while it has bite,
 * its length its wear and its flutes turning; the ram is a yellow V plough
 * that dims and cracks as its charges go. */
static void draw_nose_tools(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    if (p->drill <= 0 && p->ram <= 0) return;
    float sc = player_scale(p) / 0.8f;
    float fx = cosf(p->angle), fy = sinf(p->angle), sxn = -fy, syn = fx;
    float nx = p->x + fx * 7.f * sc, ny = p->y + fy * 7.f * sc;
    if (p->drill > 0) {
        float wear = clampf((float)p->drill / DRILL_MAX, 0, 1);
        uint16_t steel = mix565(gsg_rgb(112, 107, 102), gsg_rgb(219, 224, 235), wear);
        if (p->drill_flash > 0) steel = mix565(steel, gsg_rgb(255, 255, 255), p->drill_flash * 0.6f);
        float reach = (4.5f + 5.5f * wear) * sc;
        line_a(g, nx, ny, nx + fx * reach, ny + fy * reach, steel, 255);
        line_a(g, nx + sxn * 0.7f, ny + syn * 0.7f, nx + fx * reach + sxn * 0.7f, ny + fy * reach + syn * 0.7f, steel, 255);
        for (int k = 0; k < 3; k++) {
            float along = reach * (0.22f + 0.28f * k), wob = sinf(p->drill_spin + k * 2.f) * 1.5f * sc;
            float ax = nx + fx * along + sxn * wob, ay = ny + fy * along + syn * wob, side = (k % 2 ? -1.9f : 1.9f) * sc;
            line_a(g, ax - fx * 1.1f * sc, ay - fy * 1.1f * sc, ax + fx * 1.1f * sc, ay + fy * 1.1f * sc, steel, 255);
            line_a(g, ax, ay, ax + sxn * side, ay + syn * side, steel, 255);
        }
        square(g, nx + fx * reach, ny + fy * reach, 2, p->drill_flash > 0 ? gsg_rgb(255, 237, 158) : gsg_rgb(184, 235, 255), 255);
        return;
    }
    float wear = clampf((float)p->ram / RAM_MAX, 0, 1);
    uint16_t steel = mix565(gsg_rgb(117, 110, 79), gsg_rgb(250, 217, 61), wear);
    if (p->ram_flash > 0) steel = mix565(steel, gsg_rgb(255, 255, 255), p->ram_flash * 0.7f);
    float reach = (5.5f + 3.5f * wear) * sc, half = (5.f + 2.f * wear) * sc;
    float axp = nx + fx * reach, ayp = ny + fy * reach;
    for (int side = -1; side <= 1; side += 2) {
        float ox = nx + sxn * half * side, oy = ny + syn * half * side;
        float tri[6] = {ox, oy, axp, ayp, nx + sxn * half * 0.35f * side, ny + syn * half * 0.35f * side};
        poly_fill(g, tri, 3, steel, 255);
        line_a(g, ox, oy, axp, ayp, gsg_rgb(255, 245, 168), 217);
    }
    int cracks = (int)lroundf((1.f - wear) * 4.f);
    for (int k = 0; k < cracks; k++) {
        float off = 2.f * sc * (k % 2 ? -1.f : 1.f);
        float ax = nx + fx * reach * (0.25f + 0.16f * k) + sxn * off, ay = ny + fy * reach * (0.25f + 0.16f * k) + syn * off;
        line_a(g, ax, ay, ax + sxn * 3.f * sc, ay + syn * 3.f * sc, gsg_rgb(38, 33, 23), 230);
    }
}

void draw_hud(apo_state *s, gsgfx *g)
{
    apo_player *p = &s->p;
    char buf[64];
    uint16_t white = gsg_rgb(230, 240, 255), dim = gsg_rgb(140, 160, 190);
    uint16_t accent = rgb565(APO_BIOMES[s->biome].accent);
    /* Bars, top left, labelled as in the original: hull, energy, overshield, evolution. */
    int blink = p->hull < p->hull_max * 0.3f && ((int)(s->elapsed * 6) & 1);
    text_shadow(g, 5, 4, 1, dim, "HULL");
    bar(g, 30, 5, 64, 4, p->hull / fmaxf(p->hull_max, 1), blink ? gsg_rgb(255, 255, 255) : gsg_rgb(235, 90, 90), gsg_rgb(60, 20, 24));
    text_shadow(g, 5, 12, 1, dim, "NRG");
    bar(g, 30, 13, 64, 4, p->energy / fmaxf(p->energy_max, 1), gsg_rgb(90, 225, 245), gsg_rgb(15, 40, 60));
    text_shadow(g, 5, 20, 1, dim, "SHD");
    shield_gauge(s, g);
    text_shadow(g, 5, 28, 1, dim, "EVO");
    bar(g, 30, 29, 64, 4, ech_progress(p->kills), accent, gsg_rgb(22, 26, 40));
    int shop = s->m_state != 0;
    if (p->coins > 0 && !shop) {
        snprintf(buf, sizeof buf, "$%d", p->coins);
        text_shadow(g, 5, 37, 1, gsg_rgb(255, 220, 100), buf);
    }
    /* Special on Start, under the bars: its icon, name and charges. Select
     * flashes a frame round it; nothing shows until one is carried. */
    {
        int owned = 0;
        for (int k = 0; k < SP_COUNT; k++) owned += p->sp[k];
        float note = clampf(p->sp_note_t / 0.4f, 0, 1);
        if ((owned > 0 || note > 0) && !shop) {
            int y0 = 47, sel = p->sp_sel, have = p->sp[sel];
            if (owned > 0) {
                draw_special_icon(g, sel, 12, y0 + 6, s->elapsed, have > 0 ? 255 : 110);
                snprintf(buf, sizeof buf, "%s", SPECIAL_NAME[sel]);
                uint16_t nc = have > 0 ? mix565(gsg_rgb(200, 215, 235), gsg_rgb(255, 255, 255), note) : gsg_rgb(100, 110, 130);
                text_shadow(g, 23, y0, 1, nc, buf);
                int cx = 23;
                if (SPECIAL_MAX[sel] <= 3)
                    for (int k = 0; k < SPECIAL_MAX[sel]; k++)
                        gsgfx_rect(g, cx + k * 6, y0 + 9, 4, 3, k < have ? gsg_rgb(255, 220, 120) : gsg_rgb(50, 54, 70), 255);
                else {
                    snprintf(buf, sizeof buf, "X%d", have);
                    text_shadow(g, cx, y0 + 9, 1, have > 0 ? gsg_rgb(255, 220, 120) : gsg_rgb(100, 110, 130), buf);
                }
                /* Other specials carried, as small dots after the pips. */
                int ox = cx + 34;
                for (int k = 0; k < SP_COUNT; k++)
                    if (k != sel && p->sp[k] > 0) {
                        draw_special_icon(g, k, ox + 4, y0 + 10, 0, 150);
                        ox += 14;
                    }
                if (note > 0) gsgfx_frame(g, 3, y0 - 3, 20 + pf_width(SPECIAL_NAME[sel], 1) + 4, 20, mix565(gsg_rgb(20, 24, 36), gsg_rgb(255, 220, 120), note));
            } else text_shadow(g, 5, y0, 1, mix565(gsg_rgb(20, 24, 36), gsg_rgb(150, 160, 180), note), "NO SPECIALS");
        }
    }
    /* Kill count, top centre, with the score directly under it, as in
     * Apolune 1K's UI.gd _draw_kills: the count is 2x accent and pops to 3x,
     * flushing white, on each kill; the score is 1x dim accent at y 22 and
     * flushes toward text colour when it moves without a kill. Both carry a
     * one-pixel drop shadow. */
    uint16_t shadow = gsg_rgb(5, 8, 15);
    float pop = s->kills_popped / 12.f;
    int ksc = pop > 0.5f ? 3 : 2, ky = pop > 0.5f ? 0 : 6;
    uint16_t kc = mix565(gsg_rgb(115, 242, 217), gsg_rgb(255, 255, 255), fminf(1.f, pop * 1.6f));
    snprintf(buf, sizeof buf, "%d", p->kills);
    pf_text(g, APO_W / 2 - pf_width(buf, ksc) / 2 + 1, ky + 1, ksc, shadow, buf);
    pf_text(g, APO_W / 2 - pf_width(buf, ksc) / 2, ky, ksc, kc, buf);
    float spop = s->score_popped / 12.f;
    uint16_t scc = mix565(gsg_rgb(61, 128, 133), gsg_rgb(209, 230, 242), fminf(0.45f, spop * 0.45f));
    snprintf(buf, sizeof buf, "%d", p->score);
    pf_text(g, APO_W / 2 - pf_width(buf, 1) / 2 + 1, 23, 1, shadow, buf);
    pf_text(g, APO_W / 2 - pf_width(buf, 1) / 2, 22, 1, scc, buf);
    /* Echelon and its name, top right. */
    snprintf(buf, sizeof buf, "ECHELON %d %s", p->echelon, APO_TITLES[imin(p->echelon, MAX_ECHELON)]);
    text_shadow(g, APO_W - 5 - pf_width(buf, 1), 4, 1, accent, buf);
    if (p->ship_level < p->echelon) {
        snprintf(buf, sizeof buf, "HULL GEN %d", player_tier(p->ship_level) + 1);
        text_shadow(g, APO_W - 5 - pf_width(buf, 1), 13, 1, gsg_rgb(255, 170, 120), buf);
    }
    /* Nose tools, under the special line. */
    if (!shop && (p->ram > 0 || p->drill > 0)) {
        int ny = (owned_any(p) ? 63 : 47);
        if (p->drill > 0) snprintf(buf, sizeof buf, "DRILL %d", p->drill);
        else snprintf(buf, sizeof buf, "RAM %d", p->ram);
        text_shadow(g, 5, ny, 1, p->drill > 0 ? gsg_rgb(200, 215, 235) : gsg_rgb(250, 217, 61), buf);
    }
    if (shop) {
        draw_merchant(s, g);
        if (s->flash > 0) gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(220, 255, 250), (int)(s->flash * 60));
        return;
    }
    /* Guns, bottom left, by the GameStation Go button that fires them, each
     * with its # code (dimmer) so the keypad codes become familiar. The lines
     * sit above the slot strip's height so the longest name and code fit. */
    int gl[64], slots = owned_guns(p, gl);
    gun_line(g, 5, slots > 1 ? APO_H - 38 : APO_H - 29, 'A', p->weapon[0], white);
    if (slots > 1) gun_line(g, 5, APO_H - 29, 'B', p->weapon[1], white);
    if (p->charge > 0.01f) {
        snprintf(buf, sizeof buf, "CHARGE %d%%", (int)(p->charge * 100));
        text_shadow(g, 5, slots > 1 ? APO_H - 47 : APO_H - 38, 1, gsg_rgb(255, 242, 153), buf);
    }
    snprintf(buf, sizeof buf, "%d/%d WEAPONS", slots, APO_WEAPON_COUNT);
    text_shadow(g, APO_W - 5 - pf_width(buf, 1), APO_H - 11, 1, dim, buf);
    if (p->practice) text_shadow(g, APO_W - 5 - pf_width("PRACTICE", 1), APO_H - 20, 1, gsg_rgb(255, 200, 120), "PRACTICE");
    draw_keyslots(s, g);
    /* Rung banner: the locale and the new title, after each jump. */
    if (s->banner_t > 0 && s->warp_t == 0) {
        int a = s->banner_t > 150 ? (180 - s->banner_t) * 8 : s->banner_t < 40 ? s->banner_t * 6 : 255;
        if (a > 255) a = 255;
        uint16_t c1 = gsgfx_scale(accent, a + 1), c2 = gsgfx_scale(white, a + 1);
        snprintf(buf, sizeof buf, "ECHELON %d", p->echelon);
        text_center(g, 70, 1, c2, buf);
        text_center(g, 82, 2, c1, APO_TITLES[imin(p->echelon, MAX_ECHELON)]);
        text_center(g, 104, 1, gsgfx_scale(dim, a + 1), APO_BIOMES[s->biome].name);
    }
    if (s->flash > 0) gsgfx_rect(g, 0, 0, APO_W, APO_H, gsg_rgb(220, 255, 250), (int)(s->flash * 60));
}
