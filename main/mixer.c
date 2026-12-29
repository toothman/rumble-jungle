// SPDX-License-Identifier: MIT
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "mixer.h"

#define LEVEL_FALL_DB_PER_S  20.0f
#define LEVEL_FLOOR_DBFS     (-120.0f)
#define TRACK_LOUD_BLOCKS    3      /* a click in the gap is not music */
#define QUIET_MAX_MS         60000
#define MUSIC_DB_NONE        (-120.0f)
#define MUSIC_ATTACK         0.05f  /* per block: about half a second    */
#define MUSIC_DECAY_DB_S     0.5f

typedef struct {
    uint8_t  mode;
    uint8_t  priority;
    bool     two_inputs;
    float    trim[NUM_INPUTS];          /* linear */
    float    threshold[NUM_INPUTS];     /* linear peak */
    uint32_t on_ms, off_ms, xfade_ms;
} mixer_cfg_t;

/* Hand-over from the settings listener */
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static mixer_cfg_t s_pending;
static volatile bool s_has_pending;
static volatile bool s_fade_in;

/* Owned by the audio task */
static mixer_cfg_t s_cfg;
static bool s_configured;
static float s_peak[NUM_INPUTS];        /* linear, with fall-back */
static uint32_t s_above_ms[NUM_INPUTS], s_below_ms[NUM_INPUTS];
static bool s_signal[NUM_INPUTS];
static int s_selected = INPUT_A;        /* auto mode: input on air */
static float s_pos[NUM_INPUTS];         /* fade position 0..1 */
static volatile uint32_t s_quiet_ms = SONG_GAP_MS;   /* how long the output has been quiet */
static int s_loud_blocks;
static float s_track_threshold = 1.0f;
static float s_music_db = MUSIC_DB_NONE;     /* level of the music, dBFS RMS */

/* Published status, read by other tasks */
static volatile float s_level_dbfs[NUM_INPUTS] = { LEVEL_FLOOR_DBFS, LEVEL_FLOOR_DBFS };
static volatile bool s_status_signal[NUM_INPUTS];
static volatile active_source_t s_active = ACTIVE_NONE;
static volatile uint32_t s_track_seq;

static inline float db_to_lin(float db) { return powf(10.0f, db / 20.0f); }

void mixer_configure(const audio_settings_t *a, bool two_inputs)
{
    mixer_cfg_t c = {
        .two_inputs = two_inputs,
        .mode = a->source_mode,
        .priority = a->priority,
        .on_ms = a->signal_on_ms,
        .off_ms = a->signal_off_ms,
        .xfade_ms = a->xfade_ms ? a->xfade_ms : 1,
    };
    for (int i = 0; i < NUM_INPUTS; i++) {
        c.trim[i] = db_to_lin(a->input[i].trim_db);
        c.threshold[i] = db_to_lin(a->input[i].threshold_dbfs);
    }
    taskENTER_CRITICAL(&s_mux);
    s_pending = c;
    s_has_pending = true;
    taskEXIT_CRITICAL(&s_mux);
}

void mixer_fade_in(void) { s_fade_in = true; }

const char *mixer_active_token(active_source_t a)
{
    switch (a) {
    case ACTIVE_A:   return "a";
    case ACTIVE_B:   return "b";
    case ACTIVE_MIX: return "mix";
    default:         return "none";
    }
}

void mixer_get_status(mixer_status_t *out)
{
    for (int i = 0; i < NUM_INPUTS; i++) {
        out->level_dbfs[i] = s_level_dbfs[i];
        out->signal[i] = s_status_signal[i];
    }
    out->active = s_active;
    out->track_seq = s_track_seq;
    out->quiet_ms = s_quiet_ms;
}

/* Signal detection with on/off hold times, once per block */
static void detect(int i, float block_peak, uint32_t block_ms, float fall)
{
    s_peak[i] = fmaxf(block_peak, s_peak[i] * fall);

    if (s_peak[i] > s_cfg.threshold[i]) {
        s_below_ms[i] = 0;
        if (s_above_ms[i] < s_cfg.on_ms) s_above_ms[i] += block_ms;
        if (s_above_ms[i] >= s_cfg.on_ms) s_signal[i] = true;
    } else {
        s_above_ms[i] = 0;
        if (s_below_ms[i] < s_cfg.off_ms) s_below_ms[i] += block_ms;
        if (s_below_ms[i] >= s_cfg.off_ms) s_signal[i] = false;
    }

    s_level_dbfs[i] = s_peak[i] > 1e-6f ? 20.0f * log10f(s_peak[i]) : LEVEL_FLOOR_DBFS;
    s_status_signal[i] = s_signal[i];
}

/* Track detection for the song recognition: music that comes back after
 * SONG_GAP_MS of quiet is the start of a track - the gap between two songs
 * on a record, or the needle dropping.
 *
 * The signal threshold alone is of no use for this: the groove between two
 * songs crackles above it. Quiet is therefore relative: a block RMS that is
 * SONG_GAP_DROP_DB below the level of the music that was playing
 * (s_music_db, which follows the block RMS quickly upwards and slowly
 * downwards, and stands still while it is quiet). An RMS below the signal
 * threshold, which is set on the peak meter, is quiet in any case; that
 * is what tells the run-in groove from the first song.
 *
 * Music is TRACK_LOUD_BLOCKS loud blocks in a row. Fewer are a click in
 * the gap: they neither end the gap nor count as quiet.                  */
static void detect_track(float rms, float threshold, uint32_t block_ms)
{
    const float db = 20.0f * log10f(rms + 1e-9f);

    if (rms < threshold || db < s_music_db - SONG_GAP_DROP_DB) {
        s_loud_blocks = 0;
        if (s_quiet_ms < QUIET_MAX_MS) s_quiet_ms += block_ms;
        /* Nothing for a long time: the next record may be a quieter one */
        if (s_quiet_ms >= QUIET_MAX_MS) s_music_db = MUSIC_DB_NONE;
        return;
    }
    if (db > s_music_db) s_music_db += (db - s_music_db) * MUSIC_ATTACK;
    else s_music_db -= MUSIC_DECAY_DB_S * (float)block_ms / 1000.0f;

    if (++s_loud_blocks >= TRACK_LOUD_BLOCKS) {
        if (s_quiet_ms >= SONG_GAP_MS) s_track_seq = s_track_seq + 1;
        s_quiet_ms = 0;
    }
}

/* Decides which inputs should be audible; returns the reported source */
static active_source_t select_source(float target[NUM_INPUTS])
{
    if (!s_cfg.two_inputs) {
        s_selected = INPUT_A;
        target[0] = 1; target[1] = 0;
        return s_signal[0] ? ACTIVE_A : ACTIVE_NONE;
    }
    switch (s_cfg.mode) {
    case SRC_MODE_A:
        target[0] = 1; target[1] = 0;
        return ACTIVE_A;
    case SRC_MODE_B:
        target[0] = 0; target[1] = 1;
        return ACTIVE_B;
    case SRC_MODE_MIX:
        target[0] = 1; target[1] = 1;
        return ACTIVE_MIX;
    default:
        break;
    }

    /* Auto: keep the current input while it plays, no interruptions */
    if (!s_signal[s_selected]) {
        const int other = 1 - s_selected;
        if (s_signal[0] && s_signal[1]) s_selected = s_cfg.priority;
        else if (s_signal[other])       s_selected = other;
    }
    target[0] = s_selected == INPUT_A ? 1 : 0;
    target[1] = s_selected == INPUT_B ? 1 : 0;

    if (!s_signal[0] && !s_signal[1]) return ACTIVE_NONE;
    return s_selected == INPUT_A ? ACTIVE_A : ACTIVE_B;
}

void mixer_process(const float *in_a, const float *in_b, float *out, int frames)
{
    if (s_has_pending) {
        taskENTER_CRITICAL(&s_mux);
        mixer_cfg_t c = s_pending;
        s_has_pending = false;
        taskEXIT_CRITICAL(&s_mux);
        const bool mode_changed = !s_configured || c.mode != s_cfg.mode ||
                                  c.two_inputs != s_cfg.two_inputs;
        s_cfg = c;
        if (!s_configured) s_selected = c.priority;
        /* Leaving a forced mode: start auto from the priority input */
        if (mode_changed && c.mode == SRC_MODE_AUTO && !s_signal[s_selected]) s_selected = c.priority;
        s_configured = true;
    }
    if (!s_configured) {
        memset(out, 0, frames * AUDIO_CHANNELS * sizeof(float));
        return;
    }
    if (s_fade_in) {
        s_fade_in = false;
        s_pos[0] = s_pos[1] = 0;
    }

    /* Metering on the trimmed inputs */
    const float *in[NUM_INPUTS] = { in_a, in_b };
    const uint32_t block_ms = (uint32_t)((frames * 1000 + AUDIO_SAMPLE_RATE / 2) / AUDIO_SAMPLE_RATE);
    const float fall = db_to_lin(-LEVEL_FALL_DB_PER_S * frames / (float)AUDIO_SAMPLE_RATE);
    for (int i = 0; i < NUM_INPUTS; i++) {
        float peak = 0;
        /* Without a second ADC its data pin is open and may read anything */
        if (i == INPUT_A || s_cfg.two_inputs) {
            for (int n = 0; n < frames * AUDIO_CHANNELS; n++) peak = fmaxf(peak, fabsf(in[i][n]));
        } else {
            s_peak[i] = 0;
            s_above_ms[i] = 0;
            s_below_ms[i] = s_cfg.off_ms;
        }
        detect(i, peak * s_cfg.trim[i], block_ms, fall);
    }

    float target[NUM_INPUTS];
    s_active = select_source(target);

    /* Raised-cosine cross-fade, one step per sample frame */
    const float step = 1000.0f / ((float)s_cfg.xfade_ms * AUDIO_SAMPLE_RATE);
    for (int f = 0; f < frames; f++) {
        float g[NUM_INPUTS];
        for (int i = 0; i < NUM_INPUTS; i++) {
            if (s_pos[i] < target[i])      s_pos[i] = fminf(target[i], s_pos[i] + step);
            else if (s_pos[i] > target[i]) s_pos[i] = fmaxf(target[i], s_pos[i] - step);
            const float shape = (s_pos[i] <= 0) ? 0 : (s_pos[i] >= 1) ? 1
                              : 0.5f - 0.5f * cosf((float)M_PI * s_pos[i]);
            g[i] = shape * s_cfg.trim[i];
        }
        for (int ch = 0; ch < AUDIO_CHANNELS; ch++) {
            const int n = f * AUDIO_CHANNELS + ch;
            out[n] = in_a[n] * g[0] + in_b[n] * g[1];
        }
    }

    /* Quiet in any case: below the threshold of every input that is on air */
    float threshold = 1.0f;
    for (int i = 0; i < NUM_INPUTS; i++) {
        if (target[i] > 0) threshold = fminf(threshold, s_cfg.threshold[i]);
    }
    s_track_threshold = threshold;
}

void mixer_listen(const float *out, int frames)
{
    const uint32_t block_ms = (uint32_t)((frames * 1000 + AUDIO_SAMPLE_RATE / 2) / AUDIO_SAMPLE_RATE);
    float sum_sq = 0;
    for (int n = 0; n < frames * AUDIO_CHANNELS; n++) sum_sq += out[n] * out[n];
    detect_track(sqrtf(sum_sq / (float)(frames * AUDIO_CHANNELS)), s_track_threshold, block_ms);
}
