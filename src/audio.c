/*
 * audio.c - everything synthesised, as in the original: no sample files.
 *
 * Effects are short voices with a pitch slide. Music is one eight-second loop
 * at 120 bpm built from nine stems - pad, bass pulse, kick, snare, hats, two
 * arpeggios and two lead lines - and every echelon brings more of them in with
 * a crossfade. Each locale has its own root and its own four-bar lead phrase.
 */
#include "apo.h"

#define RATE GSG_AUDIO_RATE
#define STEP_SAMPLES (RATE / 8)     /* sixteenth notes at 120 bpm */
#define LOOP_STEPS 64               /* four bars: eight seconds */

enum { WV_SQUARE, WV_SAW, WV_TRI, WV_NOISE, WV_SINE };

static void voice(apo_state *s, float freq, float slide, int frames, int wave, float vol)
{
    int best = 0;
    for (int i = 0; i < MAX_VOICES; i++) {
        if (s->voices[i].age >= s->voices[i].len) { best = i; break; }
        if (s->voices[i].age > s->voices[best].age) best = i;
    }
    apo_voice *v = &s->voices[best];
    v->freq = freq; v->slide = slide; v->len = frames; v->age = 0; v->wave = wave; v->vol = vol; v->phase = 0;
}

/* A voice that starts `delay` samples from now: age counts up from minus the
 * delay, and the mixer stays silent until it reaches zero. */
static void voice_after(apo_state *s, int delay, float freq, float slide, int frames, int wave, float vol)
{
    voice(s, freq, slide, frames, wave, vol);
    for (int i = 0; i < MAX_VOICES; i++)
        if (s->voices[i].age == 0 && s->voices[i].len == frames && s->voices[i].freq == freq) { s->voices[i].age = -delay; break; }
}

void sfx(apo_state *s, int id, float pitch)
{
    const int ms = RATE / 1000;
    switch (id) {
    case SFX_SHOT: voice(s, 880 * pitch, -0.9997f, 60 * ms, WV_SQUARE, 0.10f); break;
    case SFX_SHOT_ALT: voice(s, 1320 * pitch, -0.9995f, 80 * ms, WV_SAW, 0.09f); break;
    case SFX_SHOT_HEAVY: voice(s, 220 * pitch, -0.9998f, 180 * ms, WV_SAW, 0.16f); voice(s, 0, 0, 120 * ms, WV_NOISE, 0.06f); break;
    case SFX_HIT: voice(s, 520 * pitch, -0.9994f, 40 * ms, WV_SQUARE, 0.05f); break;
    case SFX_EXPLODE: voice(s, 0, 0, 220 * ms, WV_NOISE, 0.16f * pitch); voice(s, 140 * pitch, -0.9998f, 200 * ms, WV_TRI, 0.12f); break;
    case SFX_EXPLODE_BIG: voice(s, 0, 0, 520 * ms, WV_NOISE, 0.26f); voice(s, 80 * pitch, -0.99992f, 500 * ms, WV_TRI, 0.2f); break;
    case SFX_PICKUP: voice(s, 990 * pitch, 1.0004f, 90 * ms, WV_TRI, 0.12f); break;
    case SFX_COIN: voice(s, 1320, 1.f, 50 * ms, WV_SQUARE, 0.08f); voice(s, 1760, 1.f, 140 * ms, WV_SQUARE, 0.06f); break;
    case SFX_SHIELD: voice(s, 300 * pitch, 1.0003f, 160 * ms, WV_SINE, 0.10f); break;
    case SFX_ECHELON:
        voice(s, 523, 1.f, 220 * ms, WV_SQUARE, 0.10f);
        voice(s, 659, 1.f, 320 * ms, WV_SQUARE, 0.08f);
        voice(s, 784, 1.00002f, 600 * ms, WV_TRI, 0.12f);
        voice(s, 110, 1.0002f, 1400 * ms, WV_SAW, 0.08f); /* riser */
        break;
    case SFX_HURT: voice(s, 180, -0.9996f, 120 * ms, WV_SQUARE, 0.12f); break;
    case SFX_SWITCH: voice(s, 660 * pitch, 1.f, 40 * ms, WV_TRI, 0.08f); break;
    case SFX_CHARGE: voice(s, 220, 1.0005f, 900 * ms, WV_SINE, 0.07f); break;
    case SFX_BEAM: voice(s, 70 * pitch, 1.f, 300 * ms, WV_SAW, 0.12f); break;
    case SFX_JUMP: voice(s, 200, 1.0009f, 200 * ms, WV_SAW, 0.12f); voice(s, 0, 0, 160 * ms, WV_NOISE, 0.08f); break;
    case SFX_REBIRTH: voice(s, 392, 1.0002f, 700 * ms, WV_TRI, 0.14f); voice(s, 0, 0, 600 * ms, WV_NOISE, 0.2f); break;
    case SFX_DIE: voice(s, 0, 0, 1400 * ms, WV_NOISE, 0.3f); voice(s, 110, -0.99995f, 1400 * ms, WV_SAW, 0.2f); break;
    case SFX_MENU: voice(s, 740 * pitch, 1.f, 50 * ms, WV_SQUARE, 0.07f); break;
    case SFX_WAVE: voice(s, 330 * pitch, -0.9997f, 260 * ms, WV_SINE, 0.16f); break;
    /* Keypad reprogramming: a rising chirp opens a sequence (higher for #),
     * blips count digits, a two-voice sweep confirms, a falling tone aborts,
     * a descending buzz marks a failed code, and a sweep with a hiss resets. */
    case SFX_KP_ENTER: voice(s, 520 * pitch, 1.00012f, 90 * ms, WV_SQUARE, 0.08f); voice(s, 1040 * pitch, 1.f, 40 * ms, WV_TRI, 0.05f); break;
    case SFX_KP_DIGIT: voice(s, 1000 * pitch, 1.f, 35 * ms, WV_TRI, 0.09f); break;
    case SFX_KP_SET: voice(s, 660, 1.0001f, 160 * ms, WV_SQUARE, 0.08f); voice(s, 1320, 1.00005f, 220 * ms, WV_TRI, 0.10f); break;
    case SFX_KP_ABORT: voice(s, 700, -0.9999f, 150 * ms, WV_SQUARE, 0.08f); break;
    /* Failed: a "denied" buzz, a low square tone then a lower one sagging
     * under a saw, about 330 ms in all. */
    case SFX_KP_FAILED:
        voice(s, 330, 1.f, 150 * ms, WV_SQUARE, 0.11f);
        voice_after(s, 130 * ms, 220, -0.99998f, 200 * ms, WV_SQUARE, 0.12f);
        voice_after(s, 130 * ms, 110, -0.99998f, 200 * ms, WV_SAW, 0.07f);
        break;
    case SFX_KP_RESET:
        voice(s, 330, 1.0001f, 260 * ms, WV_TRI, 0.12f);
        voice(s, 990, -0.99995f, 260 * ms, WV_SINE, 0.08f);
        voice(s, 0, 0, 120 * ms, WV_NOISE, 0.05f);
        break;
    /* Thunder: a 0.42 s noise crack over a saw falling 260 -> 52 Hz. The
     * railgun's discharge is the same sound 5 dB quieter. */
    case SFX_THUNDER: case SFX_THUNDER_SOFT: {
        float k = id == SFX_THUNDER ? 1.f : 0.56f;
        voice(s, 0, 0, 420 * ms, WV_NOISE, 0.30f * k);
        voice(s, 260 * pitch, -0.99992f, 400 * ms, WV_SAW, 0.20f * k);
        break;
    }
    /* Shield pressed at zero strength: a soft, short, low click. */
    case SFX_SHIELD_DUD: voice(s, 140, -0.9998f, 45 * ms, WV_TRI, 0.07f); break;
    /* Hazards, after Sfx.gd: a rock's dry crack with gravel and a low thud;
     * ice closing as glassy falling tones; a clutch ripening in two low wet
     * pulses a fourth apart; the shell bursting as a small high explosion. */
    case SFX_ROCK_CRACK:
        voice(s, 0, 0, 50 * ms, WV_NOISE, 0.20f);
        voice_after(s, 20 * ms, 0, 0, 280 * ms, WV_NOISE, 0.09f);
        voice_after(s, 10 * ms, 190 * pitch, -0.99988f, 200 * ms, WV_TRI, 0.14f);
        break;
    case SFX_FREEZE:
        voice(s, 2600 * pitch, -0.999973f, 480 * ms, WV_SINE, 0.07f);
        voice_after(s, 30 * ms, 3700 * pitch, -0.999973f, 450 * ms, WV_SINE, 0.04f);
        voice_after(s, 10 * ms, 1800 * pitch, -0.999974f, 400 * ms, WV_TRI, 0.04f);
        voice_after(s, 20 * ms, 0, 0, 140 * ms, WV_NOISE, 0.03f);
        break;
    case SFX_EGG_RIPE:
        voice(s, 120 * pitch, 1.00008f, 180 * ms, WV_SINE, 0.20f);
        voice(s, 0, 0, 220 * ms, WV_NOISE, 0.06f);
        voice_after(s, 340 * ms, 160 * pitch, 1.000069f, 220 * ms, WV_SINE, 0.20f);
        voice_after(s, 340 * ms, 0, 0, 260 * ms, WV_NOISE, 0.05f);
        break;
    case SFX_EGG_HATCH:
        voice(s, 0, 0, 220 * ms, WV_NOISE, 0.07f);
        voice(s, 182, -0.9998f, 200 * ms, WV_TRI, 0.06f);
        break;
    /* Specials: a two-note tick picks one, a low flat buzz finds nothing to
     * fire, the fatman is a long boom under a rising sweep, the Giant Homer a
     * soft swell with a riser, a crate a dull bang with a coin, and a special
     * pickup a chime under a brief link tone. */
    case SFX_SP_SELECT: voice(s, 880 * pitch, 1.f, 40 * ms, WV_SQUARE, 0.07f); voice_after(s, 45 * ms, 1320 * pitch, 1.f, 70 * ms, WV_TRI, 0.08f); break;
    case SFX_SP_EMPTY: voice(s, 150, -0.9999f, 120 * ms, WV_SQUARE, 0.07f); break;
    case SFX_NUKE:
        voice(s, 0, 0, 1100 * ms, WV_NOISE, 0.32f);
        voice(s, 58, -0.99997f, 1100 * ms, WV_TRI, 0.24f);
        voice(s, 140, 1.00004f, 900 * ms, WV_SAW, 0.07f);
        break;
    case SFX_HOMER:
        voice(s, 204, 1.00003f, 420 * ms, WV_SINE, 0.14f);
        voice(s, 180, 1.00006f, 700 * ms, WV_SAW, 0.05f);
        break;
    case SFX_CRATE_OPEN:
        voice(s, 0, 0, 220 * ms, WV_NOISE, 0.14f);
        voice(s, 109, -0.9998f, 200 * ms, WV_TRI, 0.10f);
        voice_after(s, 30 * ms, 1082, 1.f, 50 * ms, WV_SQUARE, 0.05f);
        voice_after(s, 80 * ms, 1443, 1.f, 120 * ms, WV_SQUARE, 0.04f);
        break;
    case SFX_SP_PICKUP:
        voice(s, 990 * pitch, 1.0004f, 90 * ms, WV_TRI, 0.12f);
        voice_after(s, 40 * ms, 660 * pitch, 1.00008f, 160 * ms, WV_SINE, 0.06f);
        break;
    /* Shop and nose tools, after Sfx.gd: ui_move is a 40 ms square blip at
     * 640 Hz, ui_back two falling squares, a purchase the coin chime pitched
     * up, the drill a low saw with a rasp, its last bite a clang. */
    case SFX_UI_MOVE: voice(s, 640 * pitch, 1.f, 40 * ms, WV_SQUARE, 0.05f); break;
    case SFX_UI_BACK:
        voice(s, 500 * pitch, 1.f, 90 * ms, WV_SQUARE, 0.06f);
        voice_after(s, 50 * ms, 330 * pitch, 1.f, 90 * ms, WV_SQUARE, 0.05f);
        break;
    case SFX_BUY:
        voice(s, 1320 * pitch, 1.f, 50 * ms, WV_SQUARE, 0.08f);
        voice_after(s, 50 * ms, 1760 * pitch, 1.f, 160 * ms, WV_SQUARE, 0.07f);
        voice_after(s, 110 * ms, 2640 * pitch, 1.f, 200 * ms, WV_TRI, 0.06f);
        break;
    case SFX_DRILL:
        voice(s, 132 * pitch, 0.999993f, 140 * ms, WV_SAW, 0.07f);
        voice(s, 0, 0, 140 * ms, WV_NOISE, 0.05f);
        break;
    case SFX_DRILL_BREAK:
        voice(s, 320, 0.99991f, 300 * ms, WV_SQUARE, 0.10f);
        voice(s, 0, 0, 240 * ms, WV_NOISE, 0.10f);
        break;
    /* A saucer arriving: a wide rising fifth on a soft tone, G5 then D6. */
    case SFX_VISITOR:
        voice(s, 784 * pitch, 1.f, 180 * ms, WV_SINE, 0.12f);
        voice_after(s, 110 * ms, 1175 * pitch, 1.f, 300 * ms, WV_SINE, 0.12f);
        break;
    /* A mine dropping: a sine falling 170 to 62 Hz over 0.24 s with a tick. */
    case SFX_MINE_DROP:
        voice(s, 170 * pitch, powf(62.f / 170.f, 1.f / (0.24f * RATE)), 240 * ms, WV_SINE, 0.16f);
        voice(s, 0, 0, 60 * ms, WV_NOISE, 0.05f);
        break;
    /* A raider arriving: a sour falling horn, saw on square a fifth apart. */
    case SFX_RAIDER:
        voice(s, 174 * pitch, powf(116.f / 174.f, 1.f / (0.55f * RATE)), 550 * ms, WV_SAW, 0.11f);
        voice(s, 246 * pitch, powf(164.f / 246.f, 1.f / (0.55f * RATE)), 550 * ms, WV_SQUARE, 0.06f);
        voice(s, 0, 0, 300 * ms, WV_NOISE, 0.05f);
        break;
    /* A link closing: a sine rising B5 to E6 over 0.16 s with a hiss. */
    case SFX_LINK_ON:
        voice(s, 987.8f * pitch, powf(1318.5f / 987.8f, 1.f / (0.16f * RATE)), 160 * ms, WV_SINE, 0.12f);
        voice(s, 0, 0, 80 * ms, WV_NOISE, 0.04f);
        break;
    case SFX_RAM:
        voice(s, 520 * pitch, -0.9994f, 60 * ms, WV_SQUARE, 0.08f);
        voice(s, 0, 0, 120 * ms, WV_NOISE, 0.08f);
        voice(s, 110 * pitch, -0.9998f, 160 * ms, WV_TRI, 0.10f);
        break;
    default: break;
    }
}

static float osc(int wave, uint32_t phase, uint32_t noise)
{
    float t = (float)phase / 4294967296.f;
    switch (wave) {
    case WV_SQUARE: return t < 0.5f ? 0.8f : -0.8f;
    case WV_SAW: return 2.f * t - 1.f;
    case WV_TRI: return t < 0.5f ? 4.f * t - 1.f : 3.f - 4.f * t;
    case WV_SINE: return sinf(t * TAU_F);
    default: return (float)(int32_t)noise / 2147483648.f;
    }
}

static float note_hz(int semis) { return 55.f * powf(2.f, (float)semis / 12.f); }

/* Minor key, i - VI - III - VII; each locale shifts the root. */
static const int PROG[4] = {0, 8, 3, 10};
static const int SCALE[7] = {0, 2, 3, 5, 7, 8, 10};

static float stem_sample(apo_state *s, int stem, uint32_t pos, int root)
{
    int step = (int)((pos / STEP_SAMPLES) % LOOP_STEPS);
    int bar = step / 16, beat_step = step % 16;
    float in_step = (float)(pos % STEP_SAMPLES) / STEP_SAMPLES;
    float t_sec = (float)pos / RATE;
    int chord = root + PROG[bar];
    uint32_t biome = (uint32_t)s->biome;
    switch (stem) {
    case 0: { /* pad: soft triad */
        float v = 0;
        static const int tri[3] = {0, 3, 7};
        for (int k = 0; k < 3; k++) v += sinf(t_sec * TAU_F * note_hz(chord + 24 + tri[k])) * 0.5f + 0.25f * sinf(t_sec * TAU_F * note_hz(chord + 36 + tri[k]) * 1.003f);
        return v * 0.07f;
    }
    case 1: { /* bass pulse on eighths */
        if (beat_step % 2) return 0;
        float env = expf(-in_step * 3.f);
        float ph = fmodf(t_sec * note_hz(chord + 12), 1.f);
        return (ph < 0.5f ? 1.f : -1.f) * env * 0.12f;
    }
    case 2: { /* kick on the beat */
        if (beat_step % 4) return 0;
        float tt = in_step * STEP_SAMPLES / (float)RATE;
        return sinf(TAU_F * (55.f * tt + 90.f * (1.f - expf(-tt * 30.f)) / 30.f)) * expf(-tt * 18.f) * 0.32f;
    }
    case 3: { /* snare on two and four */
        if (beat_step != 4 && beat_step != 12) return 0;
        float n = (float)(int32_t)hash32(pos * 2654435761u) / 2147483648.f;
        return n * expf(-in_step * 5.f) * 0.12f;
    }
    case 4: { /* hats on every sixteenth, accents on off-beats */
        float n = (float)(int32_t)hash32(pos * 40503u + 7) / 2147483648.f;
        float acc = (beat_step % 4 == 2) ? 1.f : 0.45f;
        return n * expf(-in_step * 14.f) * 0.05f * acc;
    }
    case 5: case 6: { /* arpeggios */
        static const int arp[4] = {0, 3, 7, 12};
        int idx = stem == 5 ? beat_step % 4 : 3 - (beat_step % 4);
        int oct = stem == 5 ? 36 : 48;
        if (stem == 6 && (beat_step % 2)) return 0;
        float ph = fmodf(t_sec * note_hz(chord + oct + arp[idx]), 1.f);
        float tri = ph < 0.5f ? 4.f * ph - 1.f : 3.f - 4.f * ph;
        return tri * expf(-in_step * 4.f) * (stem == 5 ? 0.06f : 0.045f);
    }
    default: { /* lead lines: a four-bar phrase that belongs to the locale */
        int slot = step / 2;
        uint32_t h = hash32(biome * 7919u + (uint32_t)slot * 31u + (uint32_t)(stem - 7) * 104729u);
        if ((h & 3) == 0) return 0;
        int deg = (int)((h >> 4) % 7);
        int note = root + SCALE[deg] + 48 + (stem == 8 ? 12 : 0);
        if (s->p.echelon > 12) note += 12 * (bar >= 2);
        float hold = ((step % 2) + in_step) / 2.f;
        float env = (1.f - expf(-hold * 40.f)) * expf(-hold * 1.6f);
        float f = note_hz(note) * (1.f + 0.004f * sinf(t_sec * 30.f));
        float ph = fmodf(t_sec * f, 1.f);
        float sq = (ph < 0.5f ? 1.f : -1.f) * 0.5f + (2.f * ph - 1.f) * 0.5f;
        return sq * env * (stem == 7 ? 0.05f : 0.035f);
    }
    }
}

/* The star merchant's own cue (Sfx.gd _build_merchant): 78 BPM, two bars a
 * chord through Am9, Fmaj9, Cmaj9 and G6/9, rolled like a hand on keys and
 * pumped under a kick on one and late in the bar, a brushed snare on two and
 * four, and a bass on the root that steps up to the fifth. */
#define MERCH_BEAT (60.f / 78.f)
static float midi_hz(float m) { return 440.f * powf(2.f, (m - 69.f) / 12.f); }

static float merchant_sample(uint32_t pos)
{
    static const int chords[4][5] = {{57, 60, 64, 67, 71}, {53, 57, 60, 64, 67},
                                     {48, 52, 55, 59, 62}, {55, 59, 62, 64, 69}};
    static const float kicks[2] = {0.f, 2.75f};
    static const int bass_steps[8] = {0, 0, 1, 0, 0, 0, 1, 0};
    float t = (float)(pos % (uint32_t)(MERCH_BEAT * 32.f * RATE)) / RATE;
    float beat = t / MERCH_BEAT;
    int bar = (int)(beat / 4.f);
    float in_bar = beat - bar * 4.f;
    const int *ch = chords[(bar / 2) % 4];
    float chord_t = t - (float)(bar - bar % 2) * 4.f * MERCH_BEAT;
    float v = 0, kick_env = 0;
    for (int k = 0; k < 2; k++) {
        float ko = (in_bar - kicks[k]) * MERCH_BEAT;
        if (ko >= 0 && ko < 0.34f) {
            float ph = TAU_F * (118.f * ko + (47.f - 118.f) * ko * ko / 0.42f);
            kick_env += expf(-ko * 11.f);
            v += sinf(ph) * expf(-ko * 12.f) * 0.38f;
        }
    }
    float keys = 0;
    for (int k = 0; k < 5; k++) {
        float age = chord_t - k * 0.012f;
        if (age < 0) continue;
        float ph = TAU_F * midi_hz((float)ch[k]) * 1.0008f * t;
        float env = fminf(1.f, age / 0.02f) * expf(-age * 0.70f);
        float room = 1.f + 0.045f * sinf(TAU_F * 0.31f * t + k);
        keys += (sinf(ph) + 0.26f * sinf(ph * 2.f) + 0.09f * sinf(ph * 3.f)) * env * room;
    }
    v += keys * 0.05f * (1.f - 0.55f * clampf(kick_env, 0, 1));
    float sb = fmodf(in_bar - 1.f + 4.f, 2.f);
    if (sb < 0.3f) {
        float n = (float)(int32_t)hash32(pos * 2246822519u + 3u) / 2147483648.f;
        v += n * expf(-sb * MERCH_BEAT * 18.f) * 0.05f;
    }
    int eighth = (int)(in_bar * 2.f) & 7;
    float bo = (in_bar * 2.f - floorf(in_bar * 2.f)) * MERCH_BEAT * 0.5f;
    float bf = midi_hz((float)ch[0] - 12.f + (bass_steps[eighth] ? 7.f : 0.f));
    v += sinf(TAU_F * bf * t) * expf(-bo * 3.f) * 0.16f;
    return v;
}

void audio_tick(apo_state *s, const gsg_host *host)
{
    int16_t buf[GSG_AUDIO_FRAMES_PER_TICK * 2];
    /* Which stems should be playing. */
    int stems;
    if (s->mode == MODE_PLAY || s->mode == MODE_PAUSE) stems = 2 + (s->p.echelon * 7 + 19) / 20;
    else stems = s->mode == MODE_TITLE || s->mode == MODE_CREDITS ? 6 : 3;
    if (stems > 9) stems = 9;
    static const int order[9] = {0, 1, 2, 4, 5, 3, 7, 6, 8};
    for (int k = 0; k < 9; k++) s->music_target[order[k]] = k < stems ? 1.f : 0.f;
    float duck = (s->warp_t > 0) ? 0.2f : (s->mode == MODE_PAUSE ? 0.35f : 1.f);
    /* The shop owns the front of the mix; the bed steps back to a fifth. */
    int shop = s->m_state != 0 && (s->mode == MODE_PLAY || s->mode == MODE_PAUSE);
    if (shop) duck *= 0.18f;
    float merch_step = 1.f / (0.45f * RATE);
    int root = (int)(hash32((uint32_t)s->biome * 13u) % 7u) - 2;
    float music_vol = s->cfg.music / 10.f, fx_vol = s->cfg.effects / 10.f;
    for (int i = 0; i < GSG_AUDIO_FRAMES_PER_TICK; i++) {
        float mix = 0;
        if ((i & 63) == 0)
            for (int k = 0; k < 9; k++) s->music_level[k] += (s->music_target[k] * duck - s->music_level[k]) * 0.004f;
        for (int k = 0; k < 9; k++)
            if (s->music_level[k] > 0.001f) mix += stem_sample(s, k, s->music_pos, root) * s->music_level[k];
        if (shop) s->merch_level = fminf(1.f, s->merch_level + merch_step);
        else s->merch_level = fmaxf(0.f, s->merch_level - merch_step);
        if (s->merch_level > 0.f) mix += merchant_sample(s->merch_pos++) * s->merch_level * (s->mode == MODE_PAUSE ? 0.35f : 1.f);
        mix *= 0.8f * music_vol;
        for (int v = 0; v < MAX_VOICES; v++) {
            apo_voice *vc = &s->voices[v];
            if (vc->age >= vc->len) continue;
            if (vc->age < 0) { vc->age++; continue; }
            float env = 1.f - (float)vc->age / vc->len;
            env *= env;
            uint32_t noise = hash32((uint32_t)vc->age * 2654435761u + (uint32_t)v);
            if (vc->wave == WV_NOISE && (vc->age & 1)) noise = hash32(vc->phase++);
            mix += osc(vc->wave, vc->phase, noise) * vc->vol * env * fx_vol;
            float f = vc->freq;
            if (vc->slide > 0) vc->freq *= vc->slide;
            else if (vc->slide < 0) vc->freq *= -vc->slide;
            if (vc->wave != WV_NOISE) vc->phase += (uint32_t)(f * 4294967296.0 / RATE);
            vc->age++;
        }
        float x = mix * 0.9f;
        x = x / (1.f + fabsf(x));  /* soft clip */
        int16_t smp = (int16_t)(x * 30000.f);
        buf[i * 2] = smp;
        buf[i * 2 + 1] = smp;
        s->music_pos++;
    }
    host->audio_push(buf, GSG_AUDIO_FRAMES_PER_TICK);
}
