/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * V1 polish: the 218e note list (A1..A4, owner bits, last-note priority)
 * and the arpeggiator. Logic test, no golden WAV.
 */
#include "easel_common.h"

#include "../firmware/src/easel/easel_218e.c"

#define K  EASEL_OWN_KEY
#define MI EASEL_OWN_MIDI

static void list_is(const easel_218e_state_t *s, int n, const int *want, const char *msg)
{
    int i, ok = (s->nnotes == n);
    for (i = 0; ok && i < n; i++)
        if (s->notes[i] != want[i]) ok = 0;
    if (!ok) {
        printf("FAIL %s: got [", msg);
        for (i = 0; i < s->nnotes; i++) printf("%d ", s->notes[i]);
        printf("] (line %d)\n", __LINE__);
        easel_test_failures++;
    }
}

static void test_list(void)
{
    easel_218e_state_t s;

    /* A1: hold 53/57/60, release 53 -> 57 and 60 remain */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 53 << 8, 30000, K);
    easel_218e_note_on_own(&s, 57 << 8, 30000, K);
    easel_218e_note_on_own(&s, 60 << 8, 30000, K);
    easel_218e_note_off_own(&s, 53 << 8, K);
    { const int w[] = {57, 60}; list_is(&s, 2, w, "A1 release the oldest keeps order"); }
    CHECKEQ(s.pitch_q8 >> 8, 60, "A1 pitch stays the newest note");

    /* A1 mono: hold 53 + 55, release 53 -> pitch stays 55; release 55 -> gate off */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 53 << 8, 30000, K);
    easel_218e_note_on_own(&s, 55 << 8, 30000, K);
    easel_218e_note_off_own(&s, 53 << 8, K);
    CHECKEQ(s.pitch_q8 >> 8, 55, "A1 mono: pitch stays 55");
    easel_218e_note_off_own(&s, 55 << 8, K);
    CHECKEQ(s.gate, 0, "A1 mono: gate drops with the last note");

    /* A2: last-note priority returns to the earlier note */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 60 << 8, 30000, MI);
    easel_218e_note_on_own(&s, 64 << 8, 30000, MI);
    easel_218e_note_off_own(&s, 64 << 8, MI);
    CHECKEQ(s.pitch_q8 >> 8, 60, "A2 note-off 64 returns to 60");
    easel_218e_note_off_own(&s, 60 << 8, MI);
    CHECKEQ(s.nnotes, 0, "A2 list empty after the last note-off");
    CHECKEQ(s.gate, 0, "A2 gate not stuck");

    /* A3: key + MIDI on the same note: releasing the key keeps the MIDI note */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 60 << 8, 30000, K);
    easel_218e_note_on_own(&s, 60 << 8, 30000, MI);
    easel_218e_note_off_own(&s, 60 << 8, K);
    CHECKEQ(s.nnotes, 1, "A3 MIDI still owns the note");
    CHECKEQ(s.gate, 1, "A3 gate stays on");
    easel_218e_note_off_own(&s, 60 << 8, MI);
    CHECKEQ(s.nnotes, 0, "A3 last owner gone -> removed");

    /* A4: out of range notes are clamped, never negative */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 130 << 8, 30000, MI);
    CHECKEQ(s.notes[0], 127, "A4 note 130 clamps to 127");
    easel_218e_note_on_own(&s, -5 * 256, 30000, MI);
    CHECKEQ(s.notes[1], 0, "A4 negative note clamps to 0");

    /* USB loss / flood: release_owner(MIDI) leaves key notes alone */
    easel_218e_init(&s);
    easel_218e_note_on_own(&s, 50 << 8, 30000, K);
    easel_218e_note_on_own(&s, 62 << 8, 30000, MI);
    easel_218e_release_owner(&s, MI);
    { const int w[] = {50}; list_is(&s, 1, w, "release_owner(MIDI) keeps the key note"); }
    CHECKEQ(s.gate, 1, "gate stays on for the key note");
    easel_218e_note_on_own(&s, 50 << 8, 30000, MI);
    easel_218e_release_owner(&s, K);
    { const int w[] = {50}; list_is(&s, 1, w, "key release leaves the MIDI-owned note"); }
}

int main(void)
{
    test_list();
    if (easel_test_failures) { printf("%d check(s) failed\n", easel_test_failures); return 1; }
    printf("ok: 218e note list / arpeggiator\n");
    return 0;
}

