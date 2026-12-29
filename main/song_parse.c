// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "song_parse.h"

#define MB_SEARCH    "https://musicbrainz.org/ws/2/release-group/?fmt=json&limit=5&query="
#define MB_MIN_SCORE 90

static void set_err(char *err, size_t errlen, const char *msg)
{
    if (err && errlen) snprintf(err, errlen, "%s", msg);
}

/* Copies a string and cuts it at a UTF-8 character boundary if needed */
static void copy_text(char *dst, size_t len, const char *src)
{
    size_t n = strlen(src);
    if (n >= len) {
        n = len - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* ------------------------------------------------------------------------ */
/* AudioTag                                                                 */
/* ------------------------------------------------------------------------ */

static bool is_true(const cJSON *v)
{
    if (cJSON_IsBool(v)) return cJSON_IsTrue(v);
    if (cJSON_IsNumber(v)) return v->valueint != 0;
    if (cJSON_IsString(v)) return !strcmp(v->valuestring, "true") || !strcmp(v->valuestring, "1");
    return false;
}

static const char *str_or_null(const cJSON *v)
{
    return cJSON_IsString(v) && v->valuestring[0] ? v->valuestring : NULL;
}

static int year_of(const cJSON *v)
{
    int y = 0;
    if (cJSON_IsNumber(v)) y = v->valueint;
    else if (cJSON_IsString(v)) y = atoi(v->valuestring);
    return y >= 1000 && y <= 9999 ? y : 0;
}

/* One entry of "tracks": [title, artist, album, year] */
static bool read_track(const cJSON *t, song_match_t *out)
{
    const char *title = str_or_null(cJSON_GetArrayItem(t, 0));
    if (!cJSON_IsArray(t) || !title) return false;
    const char *artist = str_or_null(cJSON_GetArrayItem(t, 1));
    const char *album = str_or_null(cJSON_GetArrayItem(t, 2));
    copy_text(out->title, sizeof(out->title), title);
    copy_text(out->artist, sizeof(out->artist), artist ? artist : "");
    copy_text(out->album, sizeof(out->album), album ? album : "");
    out->year = (uint16_t)year_of(cJSON_GetArrayItem(t, 3));
    return true;
}

/* The oldest album of one candidate; an album without a year only wins if
 * none has one.                                                           */
static bool oldest_track(const cJSON *tracks, song_match_t *out)
{
    bool have = false;
    const cJSON *t;
    cJSON_ArrayForEach(t, tracks) {
        song_match_t m = { 0 };
        if (!read_track(t, &m)) continue;
        if (!have || (m.year && (!out->year || m.year < out->year))) {
            *out = m;
            have = true;
        }
    }
    return have;
}

static bool best_match(const cJSON *data, song_match_t *out)
{
    bool have = false;
    const cJSON *item;
    cJSON_ArrayForEach(item, data) {
        song_match_t m = { 0 };
        if (!oldest_track(cJSON_GetObjectItem(item, "tracks"), &m)) continue;
        const cJSON *conf = cJSON_GetObjectItem(item, "confidence");
        m.confidence = cJSON_IsNumber(conf) ? conf->valueint : 0;
        if (!have || m.confidence > out->confidence) {
            *out = m;
            have = true;
        }
    }
    return have;
}

audiotag_result_t audiotag_parse(const char *json, char *token, size_t token_len,
                                 song_match_t *out, char *err, size_t errlen)
{
    audiotag_result_t res = AT_ERROR;
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsObject(root)) {
        set_err(err, errlen, "AudioTag: unexpected answer");
        goto done;
    }

    if (!is_true(cJSON_GetObjectItem(root, "success"))) {
        /* The error format is not documented: take whatever text there is */
        static const char *const keys[] = { "error", "msg", "message", "reason" };
        const char *msg = NULL;
        for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]) && !msg; i++) {
            msg = str_or_null(cJSON_GetObjectItem(root, keys[i]));
        }
        if (msg) snprintf(err, errlen, "AudioTag: %s", msg);
        else set_err(err, errlen, "AudioTag rejected the request");
        res = AT_REJECTED;
        goto done;
    }

    const char *result = str_or_null(cJSON_GetObjectItem(root, "result"));
    if (!result) result = str_or_null(cJSON_GetObjectItem(root, "job_status"));
    if (!result) {
        set_err(err, errlen, "AudioTag: unexpected answer");
    } else if (!strcmp(result, "wait")) {
        const char *t = str_or_null(cJSON_GetObjectItem(root, "token"));
        if (t && token && strlen(t) < token_len) strcpy(token, t);
        res = AT_WAIT;
    } else if (!strcmp(result, "found")) {
        res = best_match(cJSON_GetObjectItem(root, "data"), out) ? AT_FOUND : AT_NOT_FOUND;
    } else if (!strcmp(result, "not found")) {
        res = AT_NOT_FOUND;
    } else {
        snprintf(err, errlen, "AudioTag: %s", result);
    }

done:
    cJSON_Delete(root);
    return res;
}

/* ------------------------------------------------------------------------ */
/* MusicBrainz                                                              */
/* ------------------------------------------------------------------------ */

typedef struct { char *buf; size_t len, used; bool overflow; } out_t;

/* Appends one byte of the query, percent-encoded where a URL needs it */
static void put(out_t *o, unsigned char c)
{
    static const char hex[] = "0123456789ABCDEF";
    const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                       c == '-' || c == '_' || c == '.' || c == '~';
    const size_t need = plain ? 1 : 3;
    if (o->used + need >= o->len) { o->overflow = true; return; }
    if (plain) {
        o->buf[o->used++] = (char)c;
    } else {
        o->buf[o->used++] = '%';
        o->buf[o->used++] = hex[c >> 4];
        o->buf[o->used++] = hex[c & 15];
    }
}

static void put_str(out_t *o, const char *s)
{
    while (*s) put(o, (unsigned char)*s++);
}

/* A quoted phrase of the Lucene search syntax */
static void put_phrase(out_t *o, const char *s)
{
    put(o, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') put(o, '\\');
        put(o, (unsigned char)*s);
    }
    put(o, '"');
}

bool musicbrainz_search_url(char *buf, size_t len, const char *artist, const char *album)
{
    const size_t prefix = strlen(MB_SEARCH);
    if (len <= prefix || !album[0]) return false;
    memcpy(buf, MB_SEARCH, prefix);

    out_t o = { .buf = buf, .len = len, .used = prefix };
    put_str(&o, "releasegroup:");
    put_phrase(&o, album);
    if (artist[0]) {
        put_str(&o, " AND artist:");
        put_phrase(&o, artist);
    }
    buf[o.used] = '\0';
    return !o.overflow;
}

/* 0 = an album proper, 1 = an album with a twist (compilation, live...),
 * 2 = anything else                                                       */
static int group_rank(const cJSON *group)
{
    const char *type = str_or_null(cJSON_GetObjectItem(group, "primary-type"));
    if (!type || strcmp(type, "Album") != 0) return 2;
    return cJSON_GetArraySize(cJSON_GetObjectItem(group, "secondary-types")) > 0 ? 1 : 0;
}

int musicbrainz_parse(const char *json, char ids[][MBID_LEN], int max)
{
    int count = 0;
    cJSON *root = cJSON_Parse(json);
    const cJSON *groups = cJSON_GetObjectItem(root, "release-groups");

    for (int rank = 0; rank <= 2; rank++) {
        const cJSON *group;
        cJSON_ArrayForEach(group, groups) {
            const cJSON *score = cJSON_GetObjectItem(group, "score");
            const char *id = str_or_null(cJSON_GetObjectItem(group, "id"));
            if (count >= max || group_rank(group) != rank) continue;
            /* The id ends up in a URL: accept nothing but a UUID */
            if (id && cJSON_IsNumber(score) && score->valueint >= MB_MIN_SCORE &&
                strlen(id) == 36 && strspn(id, "0123456789abcdefABCDEF-") == 36) {
                strcpy(ids[count++], id);
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

/* ------------------------------------------------------------------------ */
/* Stream title                                                             */
/* ------------------------------------------------------------------------ */

size_t icy_title_block(uint8_t *buf, size_t cap, const char *title)
{
    static const char head[] = "StreamTitle='", tail[] = "';";
    const size_t fixed = sizeof(head) - 1 + sizeof(tail) - 1;

    /* One length byte, then up to 255 blocks of 16 bytes */
    size_t room = cap > 1 ? ((cap - 1) / 16) * 16 : 0;
    if (room > 255 * 16) room = 255 * 16;
    if (room < 16) return 0;

    size_t n = strlen(title);
    if (n > room - fixed) {
        n = room - fixed;
        while (n > 0 && ((unsigned char)title[n] & 0xC0) == 0x80) n--;
    }

    char *p = (char *)buf + 1;
    memcpy(p, head, sizeof(head) - 1);
    p += sizeof(head) - 1;
    for (size_t i = 0; i < n; i++) {
        /* Players read up to "';": keep control characters and a stray
         * end mark out of the title                                     */
        const unsigned char c = (unsigned char)title[i];
        *p++ = (c < 0x20 || (c == '\'' && title[i + 1] == ';')) ? ' ' : (char)c;
    }
    memcpy(p, tail, sizeof(tail) - 1);
    p += sizeof(tail) - 1;

    const size_t text = (size_t)(p - (char *)buf - 1);
    const size_t blocks = (text + 15) / 16;
    memset(p, 0, blocks * 16 - text);
    buf[0] = (uint8_t)blocks;
    return 1 + blocks * 16;
}
