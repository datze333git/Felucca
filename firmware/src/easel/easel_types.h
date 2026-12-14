/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 *
 * Buchla Easel-inspired synthesis engine types for Felucca FM1
 */

#ifndef EASEL_TYPES_H
#define EASEL_TYPES_H

#include <stdint.h>

/* Sample type: 32-bit fixed-point Q15 (or Q16 as needed). Audio ISR produces int32_t output. */
typedef int32_t easel_sample_t;

/* Fixed-point amplitude: Q15 where 32767 = full scale (0 dBFS). */
#define EASEL_Q15_MAX 32767

/* Engine return codes */
#define EASEL_OK 0
#define EASEL_ERR -1

/* Maximum number of modulation sources per engine */
#define EASEL_MOD_SOURCES 8

/* Block size used by the audio ISR (matches Felucca CTL). */
#ifndef CTL
#define CTL 128u
#endif

/* Number of steps in sequencers */
#define EASEL_SEQ_STEPS 64

/* --- Modulation source enum --- */
typedef enum {
    EASEL_MOD_SRC_NONE,
    EASEL_MOD_SRC_LFO,          /* modulator oscillator phase */
    EASEL_MOD_SRC_EUCLIDEAN,    /* Euclidean sequencer output */
    EASEL_MOD_SRC_RANDOM,       /* random sequencer output */
    EASEL_MOD_SRC_ENV_LPG,      /* LPG envelope */
    EASEL_MOD_SRC_COUNT
} easel_mod_source_t;

/* --- Parameter descriptor --- */
typedef struct {
    const char *label;
    uint8_t fmt;           /* F_* format from felucca_engine.h */
    int32_t min, max, def; /* parameter min/max/default ( widened to int32_t to accommodate Q15 ranges) */
    const char *unit;      /* optional unit string */
} easel_param_desc_t;

/* --- Patch parameter indices (EASAL) --- */
enum {
    EASEL_P_FREQ,
    EASEL_P_PITCH,
    EASEL_P_FM_DEPTH,
    EASEL_P_AM_DEPTH,
    EASEL_P_WAVEFOLDER,
    EASEL_P_LPG_STRIKE,
    EASEL_P_LPG_DECAY,
    EASEL_P_LPG_RES,
    EASEL_P_MOD_RATIO,
    EASEL_P_MOD_DETUNE,
    EASEL_P_MOD_WAVEFORM,
    EASEL_P_DELAY_TIME,
    EASEL_P_DELAY_FEEDBACK,
    EASEL_P_REVERB_DECAY,
    EASEL_P_COUNT
};

/* --- Modulation output value (normalized -1..1 or Q15) --- */
typedef int32_t easel_mod_val_t;  /* Q15: -32768..32767 */

/* --- Voice state for the single track --- */
typedef struct {
    easel_sample_t out[CTL];  /* output buffer for this block */
    uint32_t phase;           /* phase accumulator for oscillator */
    uint32_t mod_phase;       /* modulator phase */
    easel_mod_val_t mod_depth;/* FM/AM depth */
    uint8_t active;           /* voice active flag */
    uint8_t gate;             /* gate signal */
} easel_voice_state_t;

/* Parameter display formats (EASAL, independent of felucca_engine.h). */
enum {
    EASEL_F_INT,      /* plain integer */
    EASEL_F_Q15,      /* Q15 fraction 0..32767 */
    EASEL_F_NOTE,     /* MIDI note number 0..131<<8 (coarse semitone + fine) */
    EASEL_F_SEMI,     /* semitones */
    EASEL_F_MS,       /* milliseconds */
    EASEL_F_HZ,       /* hertz */
    EASEL_F_PERCENT,  /* percent 0..100 */
    EASEL_F_BOOL      /* off/on */
};

/* --- Preset parameter descriptors: one entry per EASEL_P_* index. ---
   Labels are short (fit the FM-1's 6-char knob display), fmt selects the
   display format, min/max/def are in raw parameter units (the same units
   easel_engine_set_param receives). */
static const easel_param_desc_t easel_param_descs[EASEL_P_COUNT] = {
    [EASEL_P_FREQ]        = {"FREQ",   EASEL_F_NOTE,   0,        131 << 8,   69 << 8,    "MIDI"},
    [EASEL_P_PITCH]       = {"PITCH",  EASEL_F_SEMI,   -12,      12,       0,          "st"},
    [EASEL_P_FM_DEPTH]    = {"FM",     EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_AM_DEPTH]    = {"AM",     EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_WAVEFOLDER]  = {"WFOLD",  EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_LPG_STRIKE]  = {"STRK",   EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_LPG_DECAY]   = {"DECAY",  EASEL_F_Q15,    0,        32767,    32767,      ""},
    [EASEL_P_LPG_RES]     = {"RESO",   EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_MOD_RATIO]   = {"RATIO",  EASEL_F_Q15,   32768,   524288,   65536,      ""},
    [EASEL_P_MOD_DETUNE]  = {"DETUNE", EASEL_F_SEMI,   -12,      12,       0,          "st"},
    [EASEL_P_MOD_WAVEFORM]= {"WAVE",   EASEL_F_BOOL,   0,        1,        0,          ""},
    [EASEL_P_DELAY_TIME]  = {"DLY.T",  EASEL_F_INT,    1,        CTL * 2,   CTL * 2,   "blk"},
    [EASEL_P_DELAY_FEEDBACK]={"FB",    EASEL_F_Q15,    0,        32767,    0,          ""},
    [EASEL_P_REVERB_DECAY]={"REV",     EASEL_F_Q15,    0,        32767,    24576,      ""},
};
#endif /* EASEL_TYPES_H */
