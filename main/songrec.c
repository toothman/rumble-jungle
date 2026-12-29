// SPDX-License-Identifier: MIT
/*
 * Song recognition (see songrec.h).
 *
 * The mixer counts the starts of tracks. For each one this task waits a
 * moment, lets the audio task copy SONG_CLIP_SECONDS of the AAC stream into
 * a buffer, uploads that clip to AudioTag and polls for the answer. A song
 * that is not found is tried again a little later, SONG_ATTEMPTS times in
 * all; a request that AudioTag refuses is not, because refused clips are
 * counted against the allowance too. The cover comes from the Cover Art Archive, looked up through a
 * MusicBrainz search for artist and album.
 *
 * Nothing here runs, and no request leaves the device, unless the feature
 * is switched on and an API key is set.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "app_config.h"
#include "settings.h"
#include "mixer.h"
#include "network.h"
#include "song_parse.h"
#include "songrec.h"

#define TICK_MS            100
#define HTTP_TIMEOUT_MS    15000
#define RESULT_TIMEOUT_MS  45000
#define RESULT_POLL_MS     1500
#define MAX_RESPONSE       (64 * 1024)
#define REJECT_BACKOFF_MS   (60 * 60 * 1000)   /* after AudioTag refused a request */
#define UPLOAD_CHUNK       4096
#define BOUNDARY           "----RumbleJungle7d3a91c4"

/* An AAC-LC frame holds 1024 samples per channel */
#define CLIP_MS            (SONG_CLIP_SECONDS * 1000 + SONG_CLIP_MARGIN_MS)
#define FRAMES_FOR(ms)     (((ms) * (AUDIO_SAMPLE_RATE / 100) / 10 + 1023) / 1024)
#define CLIP_FRAMES        FRAMES_FOR(CLIP_MS)
#define CLIP_MAX_SECONDS   30      /* longest clip that can be asked for */
/* Room for the highest bitrate, plus a quarter */
#define CLIP_MAX_BYTES     ((CLIP_MAX_SECONDS + 1) * (320000 / 8) * 5 / 4)

#define MAX_COVER_TRIES    3
#define MB_ATTEMPTS        4
#define MB_RETRY_MS        3000
#define COVER_URL          "https://coverartarchive.org/release-group/%s/front-500"

static const char *TAG = "song";
static const char *const k_state[] = { "off", "idle", "listening", "identifying",
                                       "found", "not_found", "error" };

static TaskHandle_t s_task;
static char s_user_agent[128];

/* Clip, filled by the audio task */
static portMUX_TYPE s_clip_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t *s_clip;
static size_t s_clip_len;
static int s_clip_frames;
static int s_clip_wanted = CLIP_FRAMES;
static volatile bool s_capturing;

/* Status, guarded by s_lock */
static SemaphoreHandle_t s_lock;
static song_status_t s_status;
static volatile uint32_t s_seq;

static volatile bool s_req_identify;
static volatile int s_req_seconds;      /* 0 = the usual length */
static volatile bool s_cfg_dirty = true;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

/* ------------------------------------------------------------------------ */
/* Status                                                                   */
/* ------------------------------------------------------------------------ */

/* st must have been cleared with memset (it is compared byte by byte).
 * Returns true if it differs from the current status.                   */
static bool publish(const song_status_t *st)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool changed = memcmp(&s_status, st, sizeof(*st)) != 0;
    if (changed) {
        s_status = *st;
        s_seq = s_seq + 1;
    }
    xSemaphoreGive(s_lock);
    return changed;
}

/* A state without a song. Called over and over with the same state. */
static void set_state(song_state_t state, const char *error)
{
    song_status_t st;
    memset(&st, 0, sizeof(st));
    st.state = state;
    if (error) strlcpy(st.error, error, sizeof(st.error));
    if (publish(&st) && error) ESP_LOGW(TAG, "%s", error);
}

static void set_found(const song_match_t *m, const char *cover)
{
    song_status_t st;
    memset(&st, 0, sizeof(st));
    st.state = SONG_FOUND;
    st.year = m->year;
    strlcpy(st.title, m->title, sizeof(st.title));
    strlcpy(st.artist, m->artist, sizeof(st.artist));
    strlcpy(st.album, m->album, sizeof(st.album));
    strlcpy(st.cover, cover, sizeof(st.cover));
    publish(&st);
}

void songrec_get_status(song_status_t *out)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_status;
    xSemaphoreGive(s_lock);
}

uint32_t songrec_seq(void) { return s_seq; }

const char *songrec_state_token(song_state_t s) { return k_state[s]; }

void songrec_stream_title(char *buf, size_t len)
{
    song_status_t st;
    songrec_get_status(&st);
    if (st.state != SONG_FOUND) buf[0] = '\0';
    else if (st.artist[0]) snprintf(buf, len, "%s - %s", st.artist, st.title);
    else strlcpy(buf, st.title, len);
}

cJSON *songrec_status_json(void)
{
    song_status_t st;
    songrec_get_status(&st);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "enabled", st.state != SONG_OFF);
    cJSON_AddStringToObject(o, "state", k_state[st.state]);
    cJSON_AddStringToObject(o, "title", st.title);
    cJSON_AddStringToObject(o, "artist", st.artist);
    cJSON_AddStringToObject(o, "album", st.album);
    cJSON_AddNumberToObject(o, "year", st.year);
    cJSON_AddStringToObject(o, "cover", st.cover);
    cJSON_AddStringToObject(o, "error", st.error);
    return o;
}

/* Music is on air. "active" alone does not say so: with the source fixed
 * to an input, that input is on air even while it is silent. And the
 * signal of an input does not say so either: the crackle of the run-out
 * groove keeps it on long after the last song.                            */
static bool is_playing(const mixer_status_t *m)
{
    if (m->quiet_ms >= SONG_END_MS) return false;
    switch (m->active) {
    case ACTIVE_A:   return m->signal[INPUT_A];
    case ACTIVE_B:   return m->signal[INPUT_B];
    case ACTIVE_MIX: return m->signal[INPUT_A] || m->signal[INPUT_B];
    default:         return false;
    }
}

bool songrec_request(int seconds)
{
    mixer_status_t m;
    mixer_get_status(&m);
    song_status_t st;
    songrec_get_status(&st);
    if (st.state == SONG_OFF || !is_playing(&m)) return false;
    /* A clip shorter than the usual one is rejected, and counted */
    if (seconds > 0 && seconds < SONG_CLIP_SECONDS) seconds = SONG_CLIP_SECONDS;
    if (seconds > CLIP_MAX_SECONDS) seconds = CLIP_MAX_SECONDS;
    s_req_seconds = seconds > 0 ? seconds : 0;
    s_req_identify = true;
    return true;
}

/* ------------------------------------------------------------------------ */
/* Clip                                                                     */
/* ------------------------------------------------------------------------ */

void songrec_feed(const uint8_t *frame, size_t len)
{
    if (!s_capturing) return;

    bool done = false;
    taskENTER_CRITICAL(&s_clip_mux);
    if (s_capturing) {
        if (s_clip_len + len <= CLIP_MAX_BYTES) {
            memcpy(s_clip + s_clip_len, frame, len);
            s_clip_len += len;
        }
        if (++s_clip_frames >= s_clip_wanted) {
            s_capturing = false;
            done = true;
        }
    }
    taskEXIT_CRITICAL(&s_clip_mux);
    if (done) xTaskNotifyGive(s_task);
}

static bool clip_start(int frames)
{
    if (!s_clip) s_clip = heap_caps_malloc(CLIP_MAX_BYTES, MALLOC_CAP_SPIRAM);
    if (!s_clip) return false;
    taskENTER_CRITICAL(&s_clip_mux);
    s_clip_len = 0;
    s_clip_frames = 0;
    s_clip_wanted = frames;
    s_capturing = true;
    taskEXIT_CRITICAL(&s_clip_mux);
    return true;
}

static void clip_abort(void)
{
    taskENTER_CRITICAL(&s_clip_mux);
    s_capturing = false;
    s_clip_frames = 0;
    taskEXIT_CRITICAL(&s_clip_mux);
}

/* A notification can be left over from a clip that was aborted */
static bool clip_complete(void)
{
    taskENTER_CRITICAL(&s_clip_mux);
    const bool ok = !s_capturing && s_clip_frames >= s_clip_wanted && s_clip_len > 0;
    taskEXIT_CRITICAL(&s_clip_mux);
    return ok;
}

/* ------------------------------------------------------------------------ */
/* HTTP                                                                     */
/* ------------------------------------------------------------------------ */

static esp_http_client_handle_t http_new(const char *url, esp_http_client_method_t method)
{
    const esp_http_client_config_t cfg = {
        .url = url,
        .method = method,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .user_agent = s_user_agent,
        .buffer_size_tx = 2048,     /* the MusicBrainz query is long */
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (c) esp_http_client_set_header(c, "Connection", "close");
    return c;
}

/* Reads the response body (free it). NULL on error or if it is too large. */
static char *http_read_body(esp_http_client_handle_t c)
{
    char *resp = NULL;
    size_t used = 0, cap = 0;
    while (true) {
        if (cap - used < 1024) {
            cap = cap ? cap * 2 : 2048;
            char *bigger = cap <= MAX_RESPONSE ? realloc(resp, cap) : NULL;
            if (!bigger) { free(resp); return NULL; }
            resp = bigger;
        }
        const int n = esp_http_client_read(c, resp + used, cap - used - 1);
        if (n < 0) { free(resp); return NULL; }
        if (n == 0) break;
        used += n;
    }
    resp[used] = '\0';
    return resp;
}

static bool http_write(esp_http_client_handle_t c, const void *data, size_t len)
{
    const char *p = data;
    while (len > 0) {
        const int n = esp_http_client_write(c, p, len < UPLOAD_CHUNK ? len : UPLOAD_CHUNK);
        if (n <= 0) return false;
        p += n;
        len -= n;
    }
    return true;
}

typedef struct { const char *name, *value; } form_field_t;

/* POSTs a multipart form, optionally with the clip as field "file".
 * Returns the response body (free it) or NULL; status receives the HTTP
 * status.                                                                */
static char *http_post_form(const char *url, const form_field_t *fields, int count,
                            const uint8_t *file, size_t file_len, int *status)
{
    static const char k_tail[] = "\r\n--" BOUNDARY "--\r\n";
    char head[768];
    size_t n = 0;
    for (int i = 0; i < count; i++) {
        n += snprintf(head + n, sizeof(head) - n,
                      "--" BOUNDARY "\r\nContent-Disposition: form-data; name=\"%s\"\r\n\r\n%s\r\n",
                      fields[i].name, fields[i].value);
        if (n >= sizeof(head)) return NULL;
    }
    if (file) {
        n += snprintf(head + n, sizeof(head) - n,
                      "--" BOUNDARY "\r\nContent-Disposition: form-data; name=\"file\"; "
                      "filename=\"clip.aac\"\r\nContent-Type: audio/aac\r\n\r\n");
        if (n >= sizeof(head)) return NULL;
    } else {
        n -= 2;     /* the tail brings the line break */
    }

    char *resp = NULL;
    esp_http_client_handle_t c = http_new(url, HTTP_METHOD_POST);
    if (!c) return NULL;
    esp_http_client_set_header(c, "Content-Type", "multipart/form-data; boundary=" BOUNDARY);

    const size_t total = n + (file ? file_len : 0) + sizeof(k_tail) - 1;
    if (esp_http_client_open(c, total) == ESP_OK &&
        http_write(c, head, n) &&
        (!file || http_write(c, file, file_len)) &&
        http_write(c, k_tail, sizeof(k_tail) - 1) &&
        esp_http_client_fetch_headers(c) >= 0) {
        *status = esp_http_client_get_status_code(c);
        resp = http_read_body(c);
    }
    esp_http_client_cleanup(c);
    return resp;
}

/* GET. With body = NULL only the status is of interest. Redirects are not
 * followed.                                                              */
static bool http_get(const char *url, int *status, char **body)
{
    bool ok = false;
    esp_http_client_handle_t c = http_new(url, HTTP_METHOD_GET);
    if (!c) return false;
    if (esp_http_client_open(c, 0) == ESP_OK && esp_http_client_fetch_headers(c) >= 0) {
        *status = esp_http_client_get_status_code(c);
        ok = true;
        if (body) {
            *body = http_read_body(c);
            ok = *body != NULL;
        }
    }
    esp_http_client_cleanup(c);
    return ok;
}

/* ------------------------------------------------------------------------ */
/* AudioTag and the cover                                                   */
/* ------------------------------------------------------------------------ */

/* One call of the AudioTag API */
static audiotag_result_t audiotag_call(const form_field_t *fields, int count, bool with_clip,
                                       char *token, size_t token_len, song_match_t *out,
                                       char *err, size_t errlen)
{
    int status = 0;
    char *resp = http_post_form(AUDIOTAG_URL, fields, count, with_clip ? s_clip : NULL,
                                s_clip_len, &status);
    if (!resp) {
        strlcpy(err, "AudioTag is not reachable", errlen);
        return AT_ERROR;
    }
    audiotag_result_t r = audiotag_parse(resp, token, token_len, out, err, errlen);
    /* An error page instead of JSON: the status says more */
    if (r == AT_ERROR && status != 200) snprintf(err, errlen, "AudioTag: HTTP %d", status);
    free(resp);
    return r;
}

/* Uploads the clip and waits for the answer */
static audiotag_result_t identify(const char *api_key, song_match_t *out, char *err, size_t errlen)
{
    char token[64] = "";
    const form_field_t upload[] = { { "action", "identify" }, { "apikey", api_key } };
    ESP_LOGI(TAG, "Uploading %u bytes to AudioTag", (unsigned)s_clip_len);
    audiotag_result_t r = audiotag_call(upload, 2, true, token, sizeof(token), out, err, errlen);
    if (r != AT_WAIT) return r;
    if (!token[0]) {
        strlcpy(err, "AudioTag: unexpected answer", errlen);
        return AT_ERROR;
    }

    const form_field_t poll[] = { { "action", "get_result" }, { "apikey", api_key },
                                  { "token", token } };
    const int64_t deadline = now_ms() + RESULT_TIMEOUT_MS;
    while (now_ms() < deadline) {
        vTaskDelay(pdMS_TO_TICKS(RESULT_POLL_MS));
        r = audiotag_call(poll, 3, false, NULL, 0, out, err, errlen);
        if (r != AT_WAIT) return r;
    }
    strlcpy(err, "AudioTag did not answer in time", errlen);
    return AT_ERROR;
}

/* Finds the cover of the album. cover stays "" if there is none. */
static void find_cover(const song_match_t *m, char *cover, size_t len)
{
    char url[800], ids[MAX_COVER_TRIES][MBID_LEN];
    cover[0] = '\0';
    if (!musicbrainz_search_url(url, sizeof(url), m->artist, m->album)) return;

    int status = 0;
    char *body = NULL;
    for (int attempt = 0; attempt < MB_ATTEMPTS; attempt++) {
        if (http_get(url, &status, &body) && status == 200) break;
        free(body);
        body = NULL;
        /* MusicBrainz answers 503 when it is busy, which is often */
        if (status != 503) return;
        vTaskDelay(pdMS_TO_TICKS(MB_RETRY_MS));
    }
    const int count = body ? musicbrainz_parse(body, ids, MAX_COVER_TRIES) : 0;
    free(body);

    /* The archive redirects to the image if it has one, else 404 */
    for (int i = 0; i < count; i++) {
        snprintf(url, sizeof(url), COVER_URL, ids[i]);
        if (http_get(url, &status, NULL) && status >= 300 && status < 400) {
            strlcpy(cover, url, len);
            return;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Task                                                                     */
/* ------------------------------------------------------------------------ */

static void on_settings(uint32_t groups, settings_source_t src, void *ctx)
{
    if (groups & SG_SONG) s_cfg_dirty = true;
}

static bool online(void)
{
    network_info_t net;
    network_get_info(&net);
    return net.has_ip;
}

/* True if the song settings differ from cfg. A change that leaves them as
 * they were (switched off and on again) is none.                          */
static bool settings_differ(const song_settings_t *cfg)
{
    if (!s_cfg_dirty) return false;
    s_cfg_dirty = false;
    settings_t s;
    settings_get(&s);
    if (s.song.enabled == cfg->enabled && !strcmp(s.song.api_key, cfg->api_key)) return false;
    s_cfg_dirty = true;     /* the top of the loop takes it from here */
    return true;
}

/* What a clip was recorded from. If it differs later, the answer to the
 * clip belongs to the past.                                              */
typedef struct { uint32_t track; active_source_t source; } clip_origin_t;

static bool still_current(const clip_origin_t *o, const song_settings_t *cfg)
{
    mixer_status_t mix;
    mixer_get_status(&mix);
    return mix.track_seq == o->track && mix.active == o->source && is_playing(&mix) &&
           !settings_differ(cfg);
}

static void songrec_task(void *arg)
{
    song_settings_t cfg = { 0 };
    bool was_on = false, was_playing = false;
    bool pending = false;       /* the current track still has to be recognised */
    bool listening = false;     /* the clip is being recorded                   */
    uint32_t track = 0;
    active_source_t source = ACTIVE_NONE;
    clip_origin_t origin = { 0 };
    int attempts = 0, frames = CLIP_FRAMES;
    int64_t due = 0, last_start = -SONG_MIN_INTERVAL_MS;
    int64_t blocked_until = 0;  /* AudioTag refused: nothing is sent until then */
    char blocked_why[64] = "";

    while (true) {
        const bool notified = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(TICK_MS)) > 0;
        const int64_t now = now_ms();

        if (s_cfg_dirty) {
            s_cfg_dirty = false;
            settings_t s;
            settings_get(&s);
            /* A new key, or off and on again: a new chance right away */
            if (strcmp(s.song.api_key, cfg.api_key) != 0 || s.song.enabled != cfg.enabled) {
                was_on = false;
                blocked_until = 0;
            }
            cfg = s.song;
        }
        if (!cfg.enabled || !cfg.api_key[0]) {
            clip_abort();
            listening = pending = was_on = false;
            s_req_identify = false;
            if (cfg.enabled) set_state(SONG_ERROR, "API key missing");
            else set_state(SONG_OFF, NULL);
            continue;
        }

        mixer_status_t mix;
        mixer_get_status(&mix);
        const bool playing = is_playing(&mix);

        if (blocked_until) {
            /* AudioTag has refused a request, and every further one would
             * be refused and counted as well. Wait, unless asked.          */
            if (now < blocked_until && !s_req_identify) {
                clip_abort();
                listening = pending = false;
                if (playing) set_state(SONG_ERROR, blocked_why);
                else set_state(SONG_IDLE, NULL);
                continue;
            }
            blocked_until = 0;
            was_on = false;
        }

        if (!was_on) {
            /* Just switched on: recognise what is playing right now */
            was_on = true;
            was_playing = playing;
            track = mix.track_seq;
            source = mix.active;
            clip_abort();
            listening = false;
            pending = playing;
            attempts = 0;
            due = now;
            set_state(playing ? SONG_LISTENING : SONG_IDLE, NULL);
        }

        if (mix.track_seq != track || (playing && was_playing && mix.active != source)) {
            /* A new track, or another input was put on air: forget the old
             * song. A clip that spans the change is of no use.             */
            clip_abort();
            listening = false;
            pending = true;
            attempts = 0;
            due = now + SONG_START_DELAY_MS;
            set_state(playing ? SONG_LISTENING : SONG_IDLE, NULL);
        }
        track = mix.track_seq;
        source = mix.active;

        if (s_req_identify) {
            s_req_identify = false;
            if (playing && !listening) {
                const int seconds = s_req_seconds;
                if (seconds) frames = FRAMES_FOR(seconds * 1000 + SONG_CLIP_MARGIN_MS);
                pending = true;
                attempts = SONG_ATTEMPTS - 1;   /* asked for once: try once */
                due = now;
                last_start = now - SONG_MIN_INTERVAL_MS;
                set_state(SONG_LISTENING, NULL);
            }
        }
        if (playing != was_playing) {
            was_playing = playing;
            if (!playing) {
                /* The record has ended */
                clip_abort();
                listening = pending = false;
                set_state(SONG_IDLE, NULL);
            } else if (pending) {
                set_state(SONG_LISTENING, NULL);
            }
        }
        if (!playing) continue;

        /* Without an address nothing can be sent. After a start that takes
         * a while: the song waits until then.                              */
        if (pending && !listening && now >= due && now - last_start >= SONG_MIN_INTERVAL_MS &&
            online()) {
            pending = false;
            const bool ok = clip_start(frames);
            frames = CLIP_FRAMES;       /* a length that was asked for counts once */
            if (!ok) {
                set_state(SONG_ERROR, "Out of memory");
                continue;
            }
            listening = true;
            last_start = now;
            origin = (clip_origin_t){ .track = track, .source = source };
            set_state(SONG_LISTENING, NULL);
        }

        if (!notified || !listening || !clip_complete()) continue;
        listening = false;
        set_state(SONG_IDENTIFYING, NULL);

        song_match_t match = { 0 };
        char err[64] = "";
        const audiotag_result_t r = identify(cfg.api_key, &match, err, sizeof(err));

        if (r == AT_REJECTED) {
            /* Whatever is playing: the next request would fare no better */
            strlcpy(blocked_why, err, sizeof(blocked_why));
            blocked_until = now_ms() + REJECT_BACKOFF_MS;
            set_state(SONG_ERROR, err);
            continue;
        }

        /* That took a while. If the track, the source or the settings have
         * changed in the meantime, the answer belongs to the past; the top
         * of the loop deals with what is playing now.                      */
        if (!still_current(&origin, &cfg)) continue;

        if (r == AT_FOUND) {
            ESP_LOGI(TAG, "Found: %s - %s (%s, %u)", match.artist, match.title, match.album,
                     (unsigned)match.year);
            set_found(&match, "");
            char cover[128];
            find_cover(&match, cover, sizeof(cover));
            if (cover[0] && still_current(&origin, &cfg)) set_found(&match, cover);
            continue;
        }

        /* Not found, or the answer never came: another part of the song,
         * or another moment, may do better                                 */
        if (r == AT_ERROR) set_state(SONG_ERROR, err);
        if (++attempts < SONG_ATTEMPTS) {
            pending = true;
            due = now_ms() + SONG_RETRY_DELAY_MS;
            if (r != AT_ERROR) set_state(SONG_LISTENING, NULL);
        } else if (r != AT_ERROR) {
            ESP_LOGI(TAG, "Song not found");
            set_state(SONG_NOT_FOUND, NULL);
        }
    }
}

void songrec_start(void)
{
    snprintf(s_user_agent, sizeof(s_user_agent),
             "RumbleJungle/%s ( https://github.com/toothman/rumble-jungle )",
             esp_app_get_description()->version);
    s_lock = xSemaphoreCreateMutex();
    assert(s_lock);
    settings_add_listener(on_settings, NULL);
    xTaskCreatePinnedToCore(songrec_task, "songrec", 12288, NULL, 3, &s_task, NET_TASK_CORE);
}
