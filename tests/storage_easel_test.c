/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Host test of the compile-time Easel storage switch (firmware/src/storage.c, FELUCCA_EASEL_STORAGE) on a
 * simulated NOR flash with a call counter on every access (read, erase, program).
 *
 *   cc -DT_EASEL=0 ...  Felucca build: ids >= OBJ_COUNT are rejected, with no flash access at all;
 *                       the sectors of every Felucca object are the ones of v1.8.2.
 *   cc -DT_EASEL=1 ...  Easel build: 32 slots 0xA0000..0xDFFFF; every id from OBJ_COUNT + 32 up is rejected
 *                       with no flash access, the Felucca objects keep their sectors. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#define __attribute__(x)   /* (the sources' .pool sections: no Mach-O section names) */

#ifndef T_EASEL
#error "define T_EASEL=0 (Felucca) or 1 (Easel)"
#endif
#define FELUCCA_EASEL_STORAGE T_EASEL

static uint8_t nor[0x100000];
static uint32_t io_calls, prog_calls, erase_calls;
static uint32_t last_off;

static int st_read(uint32_t off, void *dst, uint32_t n) { io_calls++; last_off = off; memcpy(dst, nor + off, n); return 0; }
static int st_erase(uint32_t off)
{
    io_calls++; erase_calls++; last_off = off;
    memset(nor + off, 0xFF, 4096);
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *s = src;
    uint32_t i;
    io_calls++; prog_calls++; last_off = off;
    for (i = 0; i < n; i++)
        nor[off + i] &= s[i];
    return 0;
}
#include "../firmware/src/storage.c"

static int bad;
static void check(const char *what, int ok)
{
    printf("%-72s %s\n", what, ok ? "ok" : "FAIL");
    if (!ok) bad++;
}

/* every flash access of a rejected request must be 0, and the flash image must stay as it was */
static void rejected(uint32_t obj, const char *name)
{
    char buf[64], msg[120];
    static uint8_t snap[sizeof nor];
    int rl, rs;
    memcpy(snap, nor, sizeof nor);
    io_calls = prog_calls = erase_calls = 0;
    memset(buf, 0x5A, sizeof buf);
    rl = st_load(obj, buf, sizeof buf);
    rs = st_save(obj, buf, sizeof buf);
    snprintf(msg, sizeof msg, "id %s: load and save fail, 0 flash accesses, flash unchanged", name);
    check(msg, rl < 0 && rs < 0 && io_calls == 0 && prog_calls == 0 && erase_calls == 0 &&
                   !memcmp(snap, nor, sizeof nor));
}

int main(void)
{
    char a[300], got[300];
    uint32_t o;
    memset(nor, 0xFF, sizeof nor);
    memset(a, 'E', sizeof a);

    printf("== storage switch FELUCCA_EASEL_STORAGE=%d\n", T_EASEL);

    /* the Felucca objects: sectors fixed, whatever the switch */
    check("settings pair 0xFC000 / 0xFD000",
          st_sector(OBJ_SETTINGS, 0) == 0xFC000u && st_sector(OBJ_SETTINGS, 1) == 0xFD000u);
    check("project 0 at 0x97000", st_sector(OBJ_PROJECT0, 0) == 0x97000u);
    check("user presets 0xDC000..0xDFFFF",
          st_sector(OBJ_UPRESET0, 0) == 0xDC000u && st_sector(OBJ_UPRESET0 + 1, 1) == 0xDF000u);
    check("autosave pair 0xE5000 / 0xE6000",
          st_sector(OBJ_AUTOSAVE, 0) == 0xE5000u && st_sector(OBJ_AUTOSAVE, 1) == 0xE6000u);
    check("OBJ_COUNT is 10 (unchanged since v1.8.2)", OBJ_COUNT == 10u);
    check("ST_OBJ_END", ST_OBJ_END == (T_EASEL ? OBJ_COUNT + 32u : OBJ_COUNT));

    /* a Felucca object round-trips */
    check("Felucca object: save and load",
          st_save(OBJ_PROJECT0 + 1, a, sizeof a) == 0 && st_load(OBJ_PROJECT0 + 1, got, sizeof got) == (int)sizeof a &&
              !memcmp(a, got, sizeof a));

    /* ids that must never reach the flash */
    rejected(0xFFFFFFFFu, "0xFFFFFFFF (wrapped)");
    rejected(0x80000000u, "0x80000000");
    rejected(ST_OBJ_END, "ST_OBJ_END (first id past the last object)");
    rejected(ST_OBJ_END + 1u, "ST_OBJ_END + 1");
    rejected(OBJ_COUNT + 32u, "OBJ_COUNT + 32");
    rejected(OBJ_COUNT + 1000u, "OBJ_COUNT + 1000");
    rejected(OBJ_FM6VB + 32u, "OBJ_FM6VB + 32 (a record type, never an object)");
    rejected(0xFFFFFFE0u, "0xFFFFFFE0 (OBJ_EASEL0 - 2^32 wrap)");
#if T_EASEL
    /* Easel: the 32 slots */
    check("Easel slot 0 copy A at 0xA0000", st_sector(OBJ_EASEL0, 0) == 0xA0000u);
    check("Easel slot 31 copy B at 0xDF000 (ends at 0xE0000)",
          st_sector(OBJ_EASEL0 + 31, 1) == 0xDF000u && st_sector(OBJ_EASEL0 + 31, 1) + 4096u == 0xE0000u);
    for (o = 0; o < OBJ_EASEL_N; o++) {
        memset(a, (int)(0x30 + o), sizeof a);
        if (st_save(OBJ_EASEL0 + o, a, sizeof a) != 0) { check("every Easel slot saves", 0); break; }
    }
    for (o = 0; o < OBJ_EASEL_N; o++) {
        memset(a, (int)(0x30 + o), sizeof a);
        if (st_load(OBJ_EASEL0 + o, got, sizeof got) != (int)sizeof a || memcmp(a, got, sizeof a)) {
            check("every Easel slot reads back its own data", 0);
            break;
        }
    }
    check("32 Easel slots written and read back", o == OBJ_EASEL_N);
#else
    /* Felucca: the Easel range is not reachable and its flash is not touched */
    {
        uint32_t i, untouched = 1;
        for (i = 0xA0000u; i < 0xDC000u; i++)           /* the sample slots below the user presets */
            if (nor[i] != 0xFF) { untouched = 0; break; }
        check("Felucca build: the sample area 0xA0000..0xDBFFF is still erased", untouched);
        rejected(OBJ_COUNT, "OBJ_COUNT (formerly the first Easel slot)");
    }
    (void)o;
#endif
    if (bad) { printf("%d check(s) failed\n", bad); return 1; }
    printf("ok: storage switch %d\n", T_EASEL);
    return 0;
}
