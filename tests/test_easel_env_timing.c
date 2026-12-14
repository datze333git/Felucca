/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: envelope, LPG and glide precision (E1, E2, G1). Logic test.
 */
#include "easel_common.h"

#include "../firmware/src/easel/easel_env.c"
#include "../firmware/src/easel/easel_dual_lpg.c"
#include "../firmware/src/easel/easel_218e.c"

int main(void)
{
    easel_env_state_t e;
    easel_dual_lpg_state_t lpg;
    easel_218e_state_t kb;
    uint32_t n, t_att, t_dec;
    int32_t note, v, peak;

    /* E1: default envelope decays all the way to 0 */
    easel_env_init(&e);
    easel_env_set_asd(&e, 12000, 12000, 0);
    easel_env_trigger(&e);
    for (n = 0; n < 60u * FS && e.stage; n++) easel_env_process(&e);
    CHECKEQ(e.env, 0, "default envelope reaches 0");
    CHECKEQ(e.stage, 0, "default envelope ends");

    /* attack = 32767 (3 s) still rises and tops out */
    easel_env_init(&e);
    easel_env_set_asd(&e, 32767, 1000, 0);
    easel_env_trigger(&e);
    for (n = 0; n < 2u * FS; n++) easel_env_process(&e);
    CHECK(e.env > 8000, "slowest attack rises (was stuck at 0)");
    for (t_att = 0; t_att < 10u * FS && e.stage == 1u; t_att++) easel_env_process(&e);
    CHECK(e.stage != 1u && e.env == 32767 || e.stage == 3u, "slowest attack finishes");

    /* attack time: 500 ms setting reaches the top within +-10 % of 500 ms */
    easel_env_init(&e);
    easel_env_set_asd(&e, (500 - 1) * 32767 / 2999, 4000, 0);
    easel_env_trigger(&e);
    for (t_att = 0; e.stage == 1u && t_att < 5u * FS; t_att++) easel_env_process(&e);
    CHECK(t_att > (FS / 2) * 90 / 100 && t_att < (FS / 2) * 110 / 100, "attack 500 ms +-10 %");

    /* decay: one time constant leaves ~36.8 % (+-10 % of the table time) */
    easel_env_init(&e);
    easel_env_set_asd(&e, 0, (400 - 1) * 32767 / 2999, 0);
    easel_env_trigger(&e);
    while (e.stage == 1u) easel_env_process(&e);
    peak = e.env;
    for (t_dec = 0; t_dec < (FS * 400u) / 1000u; t_dec++) easel_env_process(&e);
    v = e.env;
    CHECK(v > peak * 30 / 100 && v < peak * 44 / 100, "decay: 1 tau leaves ~37 %");

    /* E2: LPG decays below -60 dB (32/32767) and stops */
    easel_dual_lpg_init(&lpg);
    easel_dual_lpg_set_decay(&lpg, 0, 8000);
    easel_dual_lpg_strike(&lpg, 0, 32767);
    for (n = 0; n < 40u * FS && lpg.ch[0].struck; n++) easel_dual_lpg_process(&lpg, 0, 10000);
    CHECK(lpg.ch[0].env <= 32, "LPG decays below -60 dB");
    CHECKEQ(lpg.ch[0].struck, 0, "LPG stops ringing");

    /* G1: portamento 0 is exact for notes 41..79 */
    easel_218e_init(&kb);
    easel_218e_set_portamento(&kb, 0);
    for (note = 41; note <= 79; note++) {
        easel_218e_all_off(&kb);
        easel_218e_note_on(&kb, note << 8, 32767);
        CHECKEQ(easel_218e_pitch_cv(&kb), note << 8, "portamento 0: pitch is exact");
    }

    /* G1: glide 48 -> 60 reaches the target within 1 cent (Q8: 1 cent = 2.56) */
    easel_218e_init(&kb);
    easel_218e_set_portamento(&kb, 8000);
    easel_218e_note_on(&kb, 48 << 8, 32767);
    easel_218e_pitch_cv(&kb);
    easel_218e_all_off(&kb);
    easel_218e_note_on(&kb, 60 << 8, 32767);
    for (n = 0; n < 40u * FS; n++) v = easel_218e_pitch_cv(&kb);
    CHECK(v >= (60 << 8) - 2 && v <= (60 << 8) + 2, "glide 48 -> 60 arrives within 1 cent");
    /* ...and glides downward too */
    easel_218e_all_off(&kb);
    easel_218e_note_on(&kb, 48 << 8, 32767);
    for (n = 0; n < 40u * FS; n++) v = easel_218e_pitch_cv(&kb);
    CHECK(v >= (48 << 8) - 2 && v <= (48 << 8) + 2, "glide 60 -> 48 arrives within 1 cent");

    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: envelope / LPG / glide timing\n");
    return 0;
}
