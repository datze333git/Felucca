/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * MIDI clock sync – handles Start/Continue/Stop/Tick messages.
 */

static uint32_t midi_ppqn = 0;
static uint32_t midi_interval_ms = 0;

void easel_midi_clock_reset(void)
{
    midi_ppqn = 0;
    midi_interval_ms = 0;
}

void easel_midi_clock_update(uint8_t status)
{
    (void)status;
}

uint32_t easel_engine_get_ppqn(void)
{
    return midi_ppqn;
}

uint32_t easel_engine_get_interval_ms(void)
{
    return midi_interval_ms;
}
