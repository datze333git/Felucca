/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * 218e touch keyboard: mono pitch CV (Q8, portamento applied), pressure
 * and velocity CV (Q15), pulse out, preset voltage plates, arpeggiator.
 *
 * Note list (V1 polish): up to 16 held notes, oldest first, 0..127, each with
 * an owner mask (keys / MIDI). A note-off clears only its owner's bit and
 * removes the entry when no owner is left (order-preserving shift). Mono
 * priority is the newest note. The arpeggiator only moves in
 * easel_218e_arp_clock(), which the engine calls on clock edges.
 *
 * Portamento is a one-pole slew in a Q8<<15 accumulator (no rounding
 * stall); portamento 0 switches it off. Only multiply-and-shift: no 64-bit
 * division.
 */
#include "easel_modules.h"

#define E218_ARP_MAX (EASEL_NOTES_MAX * 3u)

void easel_218e_init(easel_218e_state_t *s)
{
    uint8_t i;
    s->pitch_q8 = 69 << 8;
    s->glided_q8 = 69 << 8;
    s->glide_acc = (69 << 8) << 15;
    s->glide_k = 0;                 /* no portamento */
    s->pressure = 0;
    s->vel = 32767;
    s->gate = 0;
    for (i = 0; i < 12; i++)
        s->plate[i] = 0;
    s->arp_mode = EASEL_ARP_OFF;
    s->arp_oct = 1;
    s->arp_latch = 0;
    s->arp_gate = 50;
    s->nnotes = 0;
    for (i = 0; i < EASEL_NOTES_MAX; i++)
        s->notes[i] = s->frac[i] = s->own[i] = 0;
    s->arp_step = 0;
    s->rng = 0xBEEFu;
    s->pulse = 0;
}

/* remove entry i, keeping the order of the rest */
static void e218_remove(easel_218e_state_t *s, uint8_t i)
{
    for (; (uint8_t)(i + 1u) < s->nnotes; i++) {
        s->notes[i] = s->notes[i + 1u];
        s->frac[i] = s->frac[i + 1u];
        s->own[i] = s->own[i + 1u];
    }
    s->nnotes--;
}

/* after the list changed: gate, and (arp off) last-note priority */
static void e218_settle(easel_218e_state_t *s)
{
    s->gate = s->nnotes ? 1u : 0u;
    if (s->nnotes && s->arp_mode == EASEL_ARP_OFF)
        s->pitch_q8 = ((int32_t)s->notes[s->nnotes - 1u] << 8) | s->frac[s->nnotes - 1u];
}

static int e218_find(const easel_218e_state_t *s, uint8_t note)
{
    uint8_t i;
    for (i = 0; i < s->nnotes; i++)
        if (s->notes[i] == note)
            return (int)i;
    return -1;
}

static uint8_t e218_note_of(int32_t pitch_q8)
{
    int32_t n = pitch_q8 >> 8;
    return (uint8_t)(n < 0 ? 0 : n > 127 ? 127 : n);
}

/* drop the entries nobody owns (latched ones) */
static void e218_drop_latched(easel_218e_state_t *s)
{
    uint8_t i = 0;
    while (i < s->nnotes) {
        if (!s->own[i]) e218_remove(s, i); else i++;
    }
}

void easel_218e_note_on_own(easel_218e_state_t *s, int32_t pitch_q8, int32_t vel_q15, uint8_t own)
{
    uint8_t n = e218_note_of(pitch_q8);
    uint8_t fr = (pitch_q8 > 0 && (pitch_q8 >> 8) <= 127) ? (uint8_t)(pitch_q8 & 255) : 0u;
    uint8_t i, mask = own ? own : EASEL_OWN_KEY;
    int at;

    if (s->arp_latch && s->arp_mode != EASEL_ARP_OFF && s->nnotes) {
        uint8_t any = 0;                    /* every key released: this key starts a new set */
        for (i = 0; i < s->nnotes; i++)
            any |= s->own[i];
        if (!any)
            s->nnotes = 0;
    }
    at = e218_find(s, n);
    if (at >= 0) {
        mask |= s->own[at];
        e218_remove(s, (uint8_t)at);
    } else if (s->nnotes >= EASEL_NOTES_MAX) {
        e218_remove(s, 0);                  /* full: the oldest goes */
    }
    s->notes[s->nnotes] = n;
    s->frac[s->nnotes] = fr;
    s->own[s->nnotes] = mask;
    s->nnotes++;
    s->vel = clampi(vel_q15, 0, 32767);
    s->gate = 1;
    s->pulse = 32767;
    s->pitch_q8 = ((int32_t)n << 8) | fr;
}

void easel_218e_note_off_own(easel_218e_state_t *s, int32_t pitch_q8, uint8_t own)
{
    int at = e218_find(s, e218_note_of(pitch_q8));
    if (at < 0)
        return;
    s->own[at] = (uint8_t)(s->own[at] & ~(own ? own : EASEL_OWN_KEY));
    if (!s->own[at] && !(s->arp_latch && s->arp_mode != EASEL_ARP_OFF))
        e218_remove(s, (uint8_t)at);
    e218_settle(s);
}

void easel_218e_release_owner(easel_218e_state_t *s, uint8_t own)
{
    uint8_t i = 0;
    int keep = s->arp_latch && s->arp_mode != EASEL_ARP_OFF;
    while (i < s->nnotes) {
        uint8_t had = s->own[i];
        s->own[i] = (uint8_t)(had & ~own);
        if (had && !s->own[i] && !keep)
            e218_remove(s, i);
        else
            i++;
    }
    e218_settle(s);
}

void easel_218e_all_off(easel_218e_state_t *s)
{
    s->nnotes = 0;
    s->gate = 0;
}

void easel_218e_note_on(easel_218e_state_t *s, int32_t pitch_q8, int32_t vel_q15)
{
    easel_218e_note_on_own(s, pitch_q8, vel_q15, EASEL_OWN_KEY);
}

void easel_218e_note_off(easel_218e_state_t *s)    /* legacy: the newest key-held note */
{
    int i;
    for (i = (int)s->nnotes - 1; i >= 0; i--)
        if (s->own[i] & EASEL_OWN_KEY) {
            easel_218e_note_off_own(s, (int32_t)s->notes[i] << 8, EASEL_OWN_KEY);
            return;
        }
}

void easel_218e_set_pressure(easel_218e_state_t *s, int32_t p_q15)
{
    s->pressure = clampi(p_q15, 0, 32767);
}

void easel_218e_set_portamento(easel_218e_state_t *s, int32_t glide_q15)
{
    uint32_t ms, t;
    uint64_t v;
    glide_q15 = clampi(glide_q15, 0, 32767);
    if (glide_q15 == 0) {               /* 0 = no glide at all */
        s->glide_k = 0;
        return;
    }
    /* quadratic glide time: ~5 ms at 1 %, ~5 s at 100 %. The old linear
     * 10..5000 ms map made even 1 % an already audible swoop (~60 ms) and
     * compressed the usable range; low settings now stay subtle and the
     * whole knob travel stays perceptible. */
    v = (uint64_t)glide_q15;
    ms = 5u + (uint32_t)((v * v * 4995u) / ((uint64_t)32767u * 32767u)); /* 5..5000 ms */
    t = (ms * 44100u) / 1000u + 1u;                             /* samples */
    s->glide_k = (int32_t)((1u << 24) / t);                     /* Q24 */
}

void easel_218e_set_plate(easel_218e_state_t *s, uint8_t plate, int32_t v_q15)
{
    if (plate < 12u)
        s->plate[plate] = v_q15;
}

void easel_218e_arp_reset(easel_218e_state_t *s)
{
    s->arp_step = 0;
}

void easel_218e_set_arp(easel_218e_state_t *s, easel_arp_mode_t mode)
{
    s->arp_mode = (uint8_t)(mode >= EASEL_ARP_MODES ? EASEL_ARP_OFF : mode);
    s->arp_step = 0;
    if (s->arp_mode == EASEL_ARP_OFF) {
        e218_drop_latched(s);               /* latched notes end with the arp */
        e218_settle(s);                     /* back to mono: the newest note */
    }
}

void easel_218e_set_arp_oct(easel_218e_state_t *s, uint8_t oct)
{
    s->arp_oct = (uint8_t)(oct < 1u ? 1u : oct > 3u ? 3u : oct);
    s->arp_step = 0;
}

void easel_218e_set_arp_latch(easel_218e_state_t *s, uint8_t on)
{
    s->arp_latch = on ? 1u : 0u;
    if (!s->arp_latch) {
        e218_drop_latched(s);
        e218_settle(s);
    }
}

void easel_218e_arp_clock(easel_218e_state_t *s)
{
    uint8_t seq[E218_ARP_MAX], base[EASEL_NOTES_MAX];
    uint32_t n = s->nnotes, total, len, idx, i, o;
    uint8_t mode = s->arp_mode;

    if (mode == EASEL_ARP_OFF || n == 0u)
        return;
    for (i = 0; i < n; i++)
        base[i] = s->notes[i];
    if (mode != EASEL_ARP_ORDER) {          /* ascending (insertion sort, n <= 16) */
        for (i = 1; i < n; i++) {
            uint8_t v = base[i];
            uint32_t j = i;
            while (j > 0 && base[j - 1u] > v) { base[j] = base[j - 1u]; j--; }
            base[j] = v;
        }
    }
    total = 0;
    for (o = 0; o < s->arp_oct; o++)
        for (i = 0; i < n; i++) {
            uint32_t v = (uint32_t)base[i] + 12u * o;
            seq[total++] = (uint8_t)(v > 127u ? 127u : v);
        }
    len = (mode == EASEL_ARP_UPDOWN && total > 1u) ? 2u * total - 2u : total;
    idx = (uint32_t)s->arp_step % len;
    s->arp_step = (uint16_t)((idx + 1u) % len);
    switch (mode) {
    case EASEL_ARP_DOWN:
        idx = total - 1u - idx;
        break;
    case EASEL_ARP_RAND:
        idx = xorshift(&s->rng) % total;
        break;
    case EASEL_ARP_UPDOWN:
        if (idx >= total)
            idx = 2u * total - 2u - idx;
        break;
    default:                                /* UP, ORDER */
        break;
    }
    s->pitch_q8 = (int32_t)seq[idx] << 8;
    s->gate = 1;
    s->pulse = 32767;
}

int32_t easel_218e_pitch_cv(easel_218e_state_t *s)
{
    if (s->glide_k) {
        int32_t tgt = s->pitch_q8 << 15, err = tgt - s->glide_acc;
        if (err <= (2 << 15) && err >= -(2 << 15)) {
            s->glide_acc = tgt;                     /* within ~0.8 cent: arrive */
        } else {
            int64_t m = (int64_t)err * s->glide_k;
            if (err > 0)
                m += (1 << 24) - 1;                 /* round away from the stall in both directions */
            s->glide_acc += (int32_t)(m >> 24);
        }
        s->glided_q8 = (s->glide_acc + (1 << 14)) >> 15;
    } else {
        s->glided_q8 = s->pitch_q8;                 /* portamento 0: exact */
        s->glide_acc = s->pitch_q8 << 15;
    }
    return s->glided_q8;
}

int32_t easel_218e_pressure_cv(const easel_218e_state_t *s)
{
    return s->pressure;
}

int32_t easel_218e_velocity_cv(const easel_218e_state_t *s)
{
    return s->vel;
}

int32_t easel_218e_pulse(easel_218e_state_t *s)
{
    int32_t p = s->pulse;
    s->pulse = 0;
    return p;
}

uint8_t easel_218e_gate(const easel_218e_state_t *s)
{
    return s->gate;
}
