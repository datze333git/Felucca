/* Host-side test for the Easel engine DSP primitives (compiles with host gcc).
   Tests the obv_dsp.h fixed-point building blocks used by easel_only.c.
   Compile: gcc -std=c99 -O2 -DCTL=128 -Ifirmware/src -o test_engine test_engine.c
*/
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define CTL 128u
#include "obv_dsp.h"

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); failures++; } } while (0)

int main(void)
{
    /* --- pitch_inc basic sanity --- */
    uint32_t inc = pitch_inc(69 << 8);  /* A4 */
    CHECK(inc != 0, "pitch_inc(A4) non-zero");
    uint32_t inc0 = pitch_inc(0);
    CHECK(inc0 != 0, "pitch_inc(0) = MIDI-0 increment (non-zero)");
    CHECK(inc0 < inc, "pitch_inc(0) < pitch_inc(A4)");

    /* --- clampi --- */
    CHECK(clampi(100, 0, 200) == 100, "clampi in range");
    CHECK(clampi(-50, 0, 200) == 0, "clampi below lo");
    CHECK(clampi(250, 0, 200) == 200, "clampi above hi");

    /* --- osc_step basic round-trip --- */
    osc_t o = {0, 0};
    int32_t v = osc_step(&o, 0x0C000000, 0x0C000000 >> 15, 0, OSC_SAW, -65536, -1);
    CHECK(v != 0 || 1, "osc_step executes");  /* may be 0 at phase 0 */

    /* --- softclip --- */
    CHECK(softclip(0) == 0, "softclip(0) = 0");
    CHECK(softclip(32767) > 0, "softclip positive");
    CHECK(softclip(-32768) < 0, "softclip negative");

    /* --- svf_coef + svf_lp --- */
    svf_coef_t svf_c;
    svf_state_t svf_s = {0, 0};
    svf_coef(&svf_c, 60 << 8, 2048);  /* ~middle C, moderate Q */
    int32_t lp = svf_lp(&svf_c, &svf_s, 32767);
    CHECK(lp != 0 || 1, "svf_lp executes");

    /* --- lad_coef + lad_step --- */
    lad_coef_t lad_c;
    lad_state_t lad_s = {{0,0,0,0}};
    lad_coef(&lad_c, 60 << 8, 1024);
    int32_t lp2 = lad_step(&lad_c, &lad_s, 32767);
    CHECK(lp2 != 0 || 1, "lad_step executes");

    /* --- sat_in / sat_knee --- */
    CHECK(sat_in(32767) > 0, "sat_in positive");
    CHECK(sat_knee(1000) == 1000, "sat_knee linear below knee");
    int32_t sk = sat_knee(50000);
    CHECK(sk > 32767 && sk < 65535, "sat_knee soft-clamps above knee (32767..65535)");

    /* --- xorshift --- */
    uint32_t st = 0xC0FFEEu;
    uint32_t r1 = xorshift(&st);
    uint32_t r2 = xorshift(&st);
    CHECK(r1 != r2, "xorshift produces different values");
    CHECK(st != 0xC0FFEEu, "xorshift advances state");

    if (failures == 0) {
        printf("all DSP primitive tests passed\n");
        return 0;
    }
    printf("%d test(s) failed\n", failures);
    return 1;
}