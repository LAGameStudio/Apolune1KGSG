/*
 * merchant.c - star merchant, battering ram and hull drill, ported from
 * Apolune 1K World.gd (merchant_* 1160-1370, _begin_drill / _step_drill /
 * _finish_drill 6427-6496, _collide_player 6498) and Player.gd (RAM_MAX,
 * DRILL_MAX, buy_weapon). Included by sim.c ahead of collide_player, so it
 * shares sim.c's static helpers. All state lives in apo_state.
 */

/* Rungs whose completion brings the merchant, once the jump has ended. */
static const int MERCHANT_RUNGS[] = {5, 10, 15, 20, 30, 40, 50, 60, 70, 80, 90};

static int merchant_rung(int rung)
{
    for (int i = 0; i < (int)(sizeof MERCHANT_RUNGS / sizeof MERCHANT_RUNGS[0]); i++)
        if (MERCHANT_RUNGS[i] == rung) return 1;
    return 0;
}

/* Guns keep their free echelon unlocks; the shop sells single later guns
 * early, priced by the echelon that would unlock them. */
int merchant_price(int weapon) { return 2 + APO_WEAPONS[weapon].req / 2; }

static void ware(apo_state *s, int id, int arg, int price)
{
    if (s->m_n >= MERCHANT_MAX_ITEMS) return;
    apo_ware *it = &s->m_items[s->m_n++];
    it->id = (int16_t)id;
    it->arg = (int16_t)arg;
    it->price = (int16_t)price;
}

/* World.gd _merchant_refresh_items. The ram and drill are consumables that
 * come back once spent; one of overshield, fatman or a saucer escort sells
 * per visit, escorts only while none flies with the ship. The co-op hose
 * belongs to the two-player buddy and is left out. */
static void merchant_refresh(apo_state *s)
{
    apo_player *p = &s->p;
    int base = 3 + s->m_rung / 10;
    s->m_n = 0;
    if (p->ram <= 0) ware(s, MI_RAM, 0, base + 3);
    if (p->echelon >= DRILL_FROM_ECHELON && p->drill <= 0) ware(s, MI_DRILL, 0, base + 4);
    if (!s->m_special_bought) {
        if (p->overshield <= 0) ware(s, MI_SHIELD, 0, base);
        if (p->sp[SP_FATMAN] <= 0) ware(s, MI_BOMB, 0, base + 1);
        if (visitor_count(s) == 0)
            for (int c = 1; c <= helper_cap(p->echelon); c++) ware(s, MI_VISITOR, c, (base + 2) * c);
    }
    for (int i = 0; i < APO_WEAPON_COUNT; i++)
        if (!has_gun(p, i)) ware(s, MI_WEAPON, i, merchant_price(i));
    s->m_sel = imax(0, imin(s->m_sel, s->m_n - 1));
}

static int merchant_can_afford(const apo_state *s)
{
    for (int i = 0; i < s->m_n; i++)
        if (s->p.coins >= s->m_items[i].price) return 1;
    return 0;
}

static int merchant_can_buy_selected(const apo_state *s)
{
    return s->m_sel >= 0 && s->m_sel < s->m_n && s->p.coins >= s->m_items[s->m_sel].price;
}

/* A shop is not a firefight: drops still in flight are banked, and the
 * field is swept of everything that could hurt or be hurt. */
static void begin_merchant(apo_state *s)
{
    apo_player *p = &s->p;
    s->m_pending = 0;
    s->m_state = 1;
    s->m_x = -100.f;
    s->m_time = MERCHANT_TIME;
    s->m_hold = 0;
    s->m_release = 1;
    s->m_special_bought = 0;
    s->m_sel = 0;
    s->m_paddle = -1000000;
    for (int i = 0; i < MAX_PICKUPS; i++)
        if (s->pickups[i].alive) { collect(s, &s->pickups[i]); s->pickups[i].alive = 0; }
    memset(s->enemies, 0, sizeof s->enemies);
    memset(s->pshots, 0, sizeof s->pshots);
    memset(s->eshots, 0, sizeof s->eshots);
    memset(s->ebeams, 0, sizeof s->ebeams);
    memset(s->bolts, 0, sizeof s->bolts);
    memset(s->crates, 0, sizeof s->crates);
    memset(s->crate_bursts, 0, sizeof s->crate_bursts);
    clear_hazards(s, 1.f);
    s->nuke_t = -1.f;
    s->plz_t = 0;
    s->drill_target = -1;
    p->drilling = 0;
    p->vx = p->vy = 0;
    p->charge = 0;
    p->charge_slot = -1;
    p->beaming = p->coning = 0;
    p->shield_active = 0;
    s->merch_pos = 0;
    merchant_refresh(s);
}

static void merchant_purchase(apo_state *s)
{
    apo_player *p = &s->p;
    if (s->m_state != 2 || s->m_sel < 0 || s->m_sel >= s->m_n) return;
    apo_ware *it = &s->m_items[s->m_sel];
    if (p->coins < it->price) { sfx(s, SFX_UI_BACK, 0.8f); return; }
    switch (it->id) {
    case MI_RAM:
        if (p->ram > 0) return;
        p->ram = RAM_MAX;
        break;
    case MI_DRILL:
        if (p->drill > 0) return;
        p->drill = DRILL_MAX;
        break;
    case MI_SHIELD:
        if (s->m_special_bought || p->overshield > 0) return;
        p->overshield = OVERSHIELD_MAX;
        p->shield_broken = 0;
        s->m_special_bought = 1;
        break;
    case MI_BOMB:
        if (s->m_special_bought || p->sp[SP_FATMAN] > 0) return;
        gain_special(s, SP_FATMAN);
        s->m_special_bought = 1;
        break;
    case MI_VISITOR:
        if (s->m_special_bought || visitor_count(s) > 0 || it->arg < 1 || it->arg > helper_cap(p->echelon)) return;
        for (int c = 0; c < it->arg; c++) spawn_visitor(s, c > 0);
        s->m_special_bought = 1;
        break;
    case MI_WEAPON:
        if (has_gun(p, it->arg)) return;
        p->bought |= (uint64_t)1 << it->arg;
        /* Player.gd equip_weapon: odd-numbered guns to primary, even to secondary. */
        p->weapon[(it->arg + 1) % 2 == 1 ? 0 : 1] = it->arg;
        clamp_weapons(p);
        keyslots_refresh(p);
        break;
    default: return;
    }
    p->coins -= it->price;
    sfx(s, SFX_BUY, 1.1f);
    merchant_refresh(s);
}

/* World.gd _merchant_trade. Thirty seconds to shop; a hold on an item the
 * player can pay for adds its own time back, so the clock never cuts off a
 * three-second purchase, while a hold on one out of reach keeps costing. */
static void merchant_trade(apo_state *s, int nav, int button)
{
    float dt = APO_DT;
    int buying = button && !s->m_release && merchant_can_buy_selected(s);
    if (buying) s->m_time += dt;
    else s->m_time = fmaxf(0, s->m_time - dt);
    if (s->m_time <= 0 || !merchant_can_afford(s)) {
        s->m_state = 3;
        s->m_hold = 0;
        return;
    }
    if (nav != 0 && s->m_n > 0) {
        int to = imax(0, imin(s->m_n - 1, s->m_sel + nav));
        if (to != s->m_sel) sfx(s, SFX_UI_MOVE, 1.f);
        s->m_sel = to;
        s->m_hold = 0;
        s->m_release = 1;
    }
    if (!button) {
        s->m_release = 0;
        s->m_hold = 0;
        return;
    }
    if (s->m_release) return;
    s->m_hold += dt;
    if (s->m_hold >= MERCHANT_HOLD) {
        merchant_purchase(s);
        s->m_hold = 0;
        s->m_release = 1;
    }
}

/* GameStation Go controls: D-pad moves a cell (up and down a row of six),
 * paddle sweeps the stock, a keypad digit picks that cell on the page shown,
 * holding A buys and B sends the merchant on. */
static void step_merchant(apo_state *s, const gsg_input *in)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    switch (s->m_state) {
    case 1:
        s->m_x = fminf(APO_W * 0.5f, s->m_x + 200.f * dt);
        if (s->m_x >= APO_W * 0.5f) {
            s->m_state = 2;
            s->m_paddle = in->paddle;
        }
        break;
    case 2: {
        uint32_t pr = in->pressed;
        int nav = 0;
        if (pr & GSG_BTN_LEFT) nav = -1;
        else if (pr & GSG_BTN_RIGHT) nav = 1;
        else if (pr & GSG_BTN_UP) nav = -MERCHANT_COLUMNS;
        else if (pr & GSG_BTN_DOWN) nav = MERCHANT_COLUMNS;
        if (!nav && s->m_n > 1) {
            int d = in->paddle - s->m_paddle;
            if (d > PADDLE_DEADBAND * 4 || d < -PADDLE_DEADBAND * 4) {
                s->m_paddle = in->paddle;
                int at = (int)(((float)in->paddle + 32768.f) / 65536.f * s->m_n);
                nav = imax(0, imin(s->m_n - 1, at)) - s->m_sel;
            }
        }
        if (!nav)
            for (int k = 0; k <= 9; k++)
                if (in->keys_pressed & GSG_KEY(k)) {
                    int cell = (s->m_sel / MERCHANT_PAGE) * MERCHANT_PAGE + (k == 0 ? 9 : k - 1);
                    if (cell < s->m_n) nav = cell - s->m_sel;
                    break;
                }
        if (pr & GSG_BTN_B) {
            s->m_state = 3;
            s->m_hold = 0;
            sfx(s, SFX_UI_BACK, 1.f);
            break;
        }
        merchant_trade(s, nav, (in->held & GSG_BTN_A) != 0);
        break;
    }
    case 3:
        s->m_x += 200.f * dt;
        if (s->m_x > APO_W + 100.f) {
            s->m_state = 0;
            s->m_n = 0;
            s->spawn_timer = fmaxf(s->spawn_timer, 1.f);
            s->hazard_timer = fmaxf(s->hazard_timer, 1.f);
            /* The paddle picked wares; the shield keeps its strength. */
            p->paddle_last = in->paddle;
        }
        break;
    default: break;
    }
}

/* ---- hull drill and battering ram ------------------------------------------ */
#define DRILL_TIME 0.45f
#define DRILL_SPARK_STEP 0.06f
#define DRILL_SOUND_STEP 0.13f

static float nose_reach(const apo_player *p) { return 5.5f * player_scale(p); }

static void begin_drill(apo_state *s, int i)
{
    apo_player *p = &s->p;
    apo_enemy *e = &s->enemies[i];
    s->drill_target = i;
    s->drill_t = DRILL_TIME;
    s->drill_spark_t = 0;
    s->drill_sound_t = 0;
    p->drilling = 1;
    p->drill_flash = 1.f;
    sim_burst(s, e->x, e->y, gsg_rgb(255, 219, 102), 4, 55.f, 0.22f, 1);
    sfx(s, SFX_HIT, 1.2f);
    sfx(s, SFX_DRILL, 1.f);
}

/* The hull comes apart on the bit; the last bite snaps the bit off. */
static void finish_drill(apo_state *s)
{
    apo_player *p = &s->p;
    int i = s->drill_target;
    s->drill_target = -1;
    p->drilling = 0;
    if (i < 0 || !s->enemies[i].alive) return;
    apo_enemy *e = &s->enemies[i];
    sim_burst(s, e->x, e->y, gsg_rgb(255, 230, 128), 12, 115.f, 0.42f, 2);
    sim_burst(s, e->x, e->y, gsg_rgb(255, 115, 64), 6, 60.f, 0.3f, 1);
    s->shake = fmaxf(s->shake, 1.6f);
    kill_enemy(s, i);
    p->drill = imax(0, p->drill - 1);
    if (p->drill <= 0) {
        float tx = p->x + cosf(p->angle) * 10.f, ty = p->y + sinf(p->angle) * 10.f;
        sim_burst(s, tx, ty, gsg_rgb(224, 219, 199), 8, 100.f, 0.42f, 1);
        sfx(s, SFX_DRILL_BREAK, 1.f);
        s->shake = fmaxf(s->shake, 1.2f);
    }
}

/* One frame of drilling: the hull is pinned to the nose and the ship flies on
 * with its catch, which makes the drill a tool for boring through a line. */
static void step_drill(apo_state *s)
{
    float dt = APO_DT;
    apo_player *p = &s->p;
    p->ram_flash = fmaxf(0, p->ram_flash - dt * 4.f);
    p->drill_flash = fmaxf(0, p->drill_flash - dt * 4.f);
    p->drill_spin += dt * (s->drill_target >= 0 ? 28.f : 4.f);
    if (p->drill_spin > TAU_F) p->drill_spin -= TAU_F;
    int i = s->drill_target;
    p->drilling = i >= 0;
    if (i < 0) return;
    if (!p->alive || !s->enemies[i].alive) { s->drill_target = -1; p->drilling = 0; return; }
    apo_enemy *e = &s->enemies[i];
    float fx = cosf(p->angle), fy = sinf(p->angle);
    float r = nose_reach(p) + e->radius + 1.f;
    e->x = p->x + fx * r;
    e->y = p->y + fy * r;
    e->vx = e->vy = 0;
    if ((s->drill_spark_t -= dt) <= 0) {
        s->drill_spark_t = DRILL_SPARK_STEP;
        float ax = e->x - fx * e->radius * 0.55f, ay = e->y - fy * e->radius * 0.55f;
        sim_burst(s, ax, ay, gsg_rgb(255, 219, 107), 2, 76.f, 0.22f, 1);
        sim_burst(s, ax, ay, gsg_rgb(255, 255, 224), 1, 40.f, 0.16f, 1);
    }
    if ((s->drill_sound_t -= dt) <= 0) {
        s->drill_sound_t = DRILL_SOUND_STEP;
        sfx(s, SFX_DRILL, apo_frand(s, 0.95f, 1.06f));
    }
    if ((s->drill_t -= dt) <= 0) finish_drill(s);
}

/* Contact with an alien when a nose tool is fitted. Returns 1 when the tool
 * took the contact: the drill holds the hull on its bit (one at a time), and
 * the ram eats the collision and the hull with it. */
static int nose_contact(apo_state *s, int i)
{
    apo_player *p = &s->p;
    apo_enemy *e = &s->enemies[i];
    if (s->drill_target >= 0) return 1;
    if (p->drill > 0) { begin_drill(s, i); return 1; }
    if (p->ram > 0) {
        p->ram--;
        p->ram_flash = 1.f;
        sim_burst(s, e->x, e->y, gsg_rgb(255, 219, 89), 9, 95.f, 0.35f, 1);
        sfx(s, SFX_RAM, 0.9f);
        s->shake = fmaxf(s->shake, 1.4f);
        kill_enemy(s, i);
        return 1;
    }
    return 0;
}
