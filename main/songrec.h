// SPDX-License-Identifier: MIT
/*
 * Song recognition: finds out which song is playing and tells the web UI,
 * MQTT and the stream. Off unless the user switches it on and enters an
 * AudioTag API key, because it sends audio to a service on the internet:
 *
 *   - 12 s of the AAC stream go to AudioTag (audiotag.info)
 *   - artist and album go to MusicBrainz, which knows the cover
 *
 * A recognition runs when a track starts: when a record starts playing and
 * after every gap between two tracks. All network traffic happens in one
 * background task.
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"

typedef enum {
    SONG_OFF,           /* switched off                                  */
    SONG_IDLE,          /* nothing is playing                            */
    SONG_LISTENING,     /* a track plays, recording the clip             */
    SONG_IDENTIFYING,   /* waiting for the answer                        */
    SONG_FOUND,
    SONG_NOT_FOUND,
    SONG_ERROR,         /* error says why                                */
} song_state_t;

typedef struct {
    song_state_t state;
    char         title[96];
    char         artist[96];
    char         album[96];
    uint16_t     year;          /* 0 = unknown                           */
    char         cover[128];    /* image URL, "" = none                  */
    char         error[64];
} song_status_t;

/* Starts the background task. Call after settings_init() and before
 * audio_start().                                                        */
void songrec_start(void);

/* One encoded ADTS frame of the stream (audio task). Never blocks. */
void songrec_feed(const uint8_t *frame, size_t len);

/* Recognises the current track again, now, with a clip of the given
 * length (0 = the usual one). False if nothing is playing or the
 * recognition is off.                                                   */
bool songrec_request(int seconds);

void songrec_get_status(song_status_t *out);
const char *songrec_state_token(song_state_t s);   /* "found", "idle", ... */

/* Counts up whenever the status changes. */
uint32_t songrec_seq(void);

/* "Artist - Title" for the stream, "" if no song is known. */
void songrec_stream_title(char *buf, size_t len);

/* {"enabled", "state", "title", "artist", "album", "year", "cover", "error"} */
cJSON *songrec_status_json(void);
