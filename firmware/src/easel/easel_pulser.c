/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Pulser: internal-rate clock or MIDI-clock-synced trigger generator.
 *
 * Internal mode advances a Q32 phase at `inc` (rate in ms) and emits a
 * Q15 spike on wrap. MIDI mode counts 24 ppqn clock ticks and emits a
 * pulse every `div` of them.
 */
#include "easel_modules.h"

/* Q32 phase increment for a 1 ms period at 44.1 kHz: 2^32*1000/FS, folded
 * to a compile-time constant (the target has no 64-bit divide). */
#define PULSER_INC_1MS ((uint32_t)(((uint64_t)1u << 32) * 1000u / 44100u))

void easel_pulser_init(easel_pulser_state_t *s)
{
    s->inc = 0;
    s->phase = 0;
    s->running = 0;
    s->sync = 0;
    s->div = 6;                     /* 24/6 = 4 clock = quarter note */
    s->cnt = 0;
    s->pulse = 0;
}

void easel_pulser_set_rate(easel_pulser_state_t *s, int32_t ms)
{
    /* 1 period / ms ms -> Q32 inc per sample at 44.1 kHz.
     * inc = 2^32 * 1000 / (ms * FS), folded to a constant divisor (the
     * pi32v2 has no 64-bit divide, so the whole quotient is computed as
     * PULSER_INC_1MS / ms in 32 bits). */
    if (ms <= 0) ms = 1;
    s->inc = PULSER_INC_1MS / (uint32_t)ms;
}

void easel_pulser_set_run(easel_pulser_state_t *s, uint8_t run)
{
    s->running = run ? 1u : 0u;
    if (!s->running)
        s->pulse = 0;
}

void easel_pulser_set_sync(easel_pulser_state_t *s, uint8_t on, uint16_t div)
{
    s->sync = on ? 1u : 0u;
    s->div = div ? div : 6u;
    s->cnt = 0;
}

void easel_pulser_midi_clock(easel_pulser_state_t *s)
{
    if (!s->running || !s->sync)
        return;
    if (++s->cnt >= s->div) {
        s->cnt = 0;
        s->pulse = 32767;
    }
}

/* Control-rate call: the phase advances by n samples at once (S1: the engine
 * calls this once per block, so the step must be n x inc). Returns a pulse
 * when the phase wrapped; at most one per call. */
int32_t easel_pulser_process_block(easel_pulser_state_t *s, uint32_t n)
{
    int32_t p = s->pulse;
    uint32_t step = s->inc * n, old;
    s->pulse = 0;
    if (!s->running || s->sync)
        return p;
    old = s->phase;
    s->phase += step;
    if (s->phase < old)             /* wrapped */
        p = 32767;
    return p;
}

int32_t easel_pulser_process(easel_pulser_state_t *s)
{
    int32_t p = s->pulse;
    s->pulse = 0;
    if (!s->running || s->sync)
        return p;
    s->phase += s->inc;
    if (s->phase < s->inc)          /* wrapped */
        p = 32767;
    return p;
}
