// SPDX-License-Identifier: MIT
/*
 * The parts of the song recognition that need no network and no ESP-IDF
 * (only cJSON), so that the host tests can run them: reading the answers
 * of AudioTag and MusicBrainz, building the MusicBrainz search and the
 * title block of the stream.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char     title[96];
    char     artist[96];
    char     album[96];
    uint16_t year;          /* 0 = unknown */
    int      confidence;
} song_match_t;

typedef enum { AT_WAIT, AT_FOUND, AT_NOT_FOUND, AT_REJECTED, AT_ERROR } audiotag_result_t;

/* Reads an answer of the AudioTag API ("identify" or "get_result").
 *
 *   AT_WAIT       not ready yet; token receives the job token if the answer
 *                 has one, otherwise it is left alone
 *   AT_FOUND      out is the song. Of several candidates the one with the
 *                 highest confidence wins, and of the albums it appears on
 *                 the oldest (usually the original, not a compilation)
 *   AT_NOT_FOUND  AudioTag does not know the song
 *   AT_REJECTED   AudioTag refuses the request (wrong key, allowance used
 *                 up, clip too short); err is its message. Trying again
 *                 will not help, and what was sent is counted all the same
 *   AT_ERROR      the answer makes no sense; err says why
 */
audiotag_result_t audiotag_parse(const char *json, char *token, size_t token_len,
                                 song_match_t *out, char *err, size_t errlen);

/* Writes the URL of a MusicBrainz search for the album (release group).
 * Returns false if it does not fit.                                      */
bool musicbrainz_search_url(char *buf, size_t len, const char *artist, const char *album);

#define MBID_LEN 37     /* a UUID and its NUL */

/* Reads the answer of that search: the ids of the release groups that are a
 * good match, the most likely one first. An album of the same name is
 * more likely than a single or a compilation (a single often has the name
 * of the album, and no cover). Returns how many were written.             */
int musicbrainz_parse(const char *json, char ids[][MBID_LEN], int max);

/* Builds one ICY metadata block (length byte, StreamTitle='...';, padding)
 * for the stream. Returns its size; buf needs room for at least 17 bytes. */
size_t icy_title_block(uint8_t *buf, size_t cap, const char *title);
