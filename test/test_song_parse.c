// SPDX-License-Identifier: MIT
/* Host tests for main/song_parse.c (see test/run.sh). */
#include <stdio.h>
#include <string.h>
#include "song_parse.h"

static int s_failed;

#define CHECK(cond) do { \
    if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); s_failed++; } \
} while (0)
#define CHECK_STR(a, b) do { \
    if (strcmp((a), (b)) != 0) { \
        printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); s_failed++; } \
} while (0)

static audiotag_result_t parse(const char *json, char *token, song_match_t *m, char *err)
{
    memset(m, 0, sizeof(*m));
    err[0] = '\0';
    return audiotag_parse(json, token, 40, m, err, 64);
}

static void test_audiotag(void)
{
    song_match_t m;
    char token[40] = "", err[64];

    /* The examples of the AudioTag documentation */
    CHECK(parse("{ \"success\": true, \"job_status\": \"wait\", \"token\": \"7c0e41b2f9\","
                " \"start_time\": 0, \"time_len\": 14 }", token, &m, err) == AT_WAIT);
    CHECK_STR(token, "7c0e41b2f9");

    CHECK(parse("{ \"success\": true, \"result\": \"found\", \"data\": [ { \"time\": \"0 - 14\","
                " \"confidence\": 9, \"tracks\": [ [ \"Bohemian Rhapsody\", \"Queen\","
                " \"Greatest Hits\", 1981 ] ] } ] }", token, &m, err) == AT_FOUND);
    CHECK_STR(m.title, "Bohemian Rhapsody");
    CHECK_STR(m.artist, "Queen");
    CHECK_STR(m.album, "Greatest Hits");
    CHECK(m.year == 1981 && m.confidence == 9);

    /* What the service really sends: more keys, "error" is null or "" */
    CHECK(parse("{\"success\": true, \"error\": null, \"token\": \"8e72c524e4629fc43abbe29fcf7714e2\","
                " \"start_time\": 0, \"time_len\": 20, \"job_status\": \"wait\"}", token, &m, err) == AT_WAIT);
    CHECK_STR(token, "8e72c524e4629fc43abbe29fcf7714e2");
    CHECK(parse("{\"success\": true, \"error\": \"\", \"result\": \"found\", \"data\": [{\"time\": \"0 - 20\","
                " \"confidence\": 145, \"tracks\": [[\"World That He Wants\", \"Jamiroquai\", \"Dynamite\", 2004]],"
                " \"aid\": 10068760}], \"raw\": [{\"time\": \"0 - 20\", \"confidence\": 145, \"tracks\": [],"
                " \"aid\": 10068760}]}", token, &m, err) == AT_FOUND);
    CHECK_STR(m.title, "World That He Wants");
    CHECK_STR(m.album, "Dynamite");
    CHECK(m.year == 2004 && m.confidence == 145);
    strcpy(token, "7c0e41b2f9");

    /* Still waiting, without a new token: the old one stays */
    CHECK(parse("{\"success\":true,\"result\":\"wait\"}", token, &m, err) == AT_WAIT);
    CHECK_STR(token, "7c0e41b2f9");

    /* The oldest album wins; one without a year only if none has one */
    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":[{\"confidence\":5,\"tracks\":["
                "[\"Song\",\"Band\",\"Best Of\",1999],"
                "[\"Song\",\"Band\",\"Bootleg\",0],"
                "[\"Song\",\"Band\",\"First Album\",\"1975\"],"
                "[\"Song\",\"Band\",\"Live\",1980]]}]}", token, &m, err) == AT_FOUND);
    CHECK_STR(m.album, "First Album");
    CHECK(m.year == 1975);

    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":[{\"confidence\":5,\"tracks\":["
                "[\"Song\",\"Band\",\"One\",0],[\"Song\",\"Band\",\"Two\",null]]}]}",
                token, &m, err) == AT_FOUND);
    CHECK_STR(m.album, "One");
    CHECK(m.year == 0);

    /* Several candidates: the highest confidence, then its oldest album */
    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":["
                "{\"confidence\":3,\"tracks\":[[\"Wrong\",\"Other\",\"Old\",1960]]},"
                "{\"confidence\":8,\"tracks\":[[\"Right\",\"Band\",\"Hits\",1990],"
                "[\"Right\",\"Band\",\"Album\",1984]]}]}", token, &m, err) == AT_FOUND);
    CHECK_STR(m.title, "Right");
    CHECK_STR(m.album, "Album");

    /* Missing album and artist are fine, a missing title is not */
    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":[{\"confidence\":1,"
                "\"tracks\":[[\"Only Title\"]]}]}", token, &m, err) == AT_FOUND);
    CHECK_STR(m.title, "Only Title");
    CHECK_STR(m.artist, "");
    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":[{\"confidence\":1,"
                "\"tracks\":[[\"\",\"Band\",\"Album\",1990]]}]}", token, &m, err) == AT_NOT_FOUND);
    CHECK(parse("{\"success\":true,\"result\":\"found\",\"data\":[]}", token, &m, err) == AT_NOT_FOUND);
    CHECK(parse("{\"success\":true,\"result\":\"found\"}", token, &m, err) == AT_NOT_FOUND);

    CHECK(parse("{\"success\":true,\"result\":\"not found\"}", token, &m, err) == AT_NOT_FOUND);

    /* A refusal is not the same as an answer that makes no sense: the
     * device does not try again after one. The real answer has more keys. */
    CHECK(parse("{\"success\": false, \"error\": \"audio is too short\", \"token\": null,"
                " \"start_time\": 0, \"time_len\": 10, \"job_status\": null}", token, &m, err) == AT_REJECTED);
    CHECK_STR(err, "AudioTag: audio is too short");
    CHECK(parse("{\"success\":false,\"error\":\"invalid API key\"}", token, &m, err) == AT_REJECTED);
    CHECK_STR(err, "AudioTag: invalid API key");
    CHECK(parse("{\"success\":false}", token, &m, err) == AT_REJECTED);
    CHECK_STR(err, "AudioTag rejected the request");
    CHECK(parse("<html>502 Bad Gateway</html>", token, &m, err) == AT_ERROR);
    CHECK(parse("", token, &m, err) == AT_ERROR);
    CHECK(parse("[1,2]", token, &m, err) == AT_ERROR);
    CHECK(parse("{\"success\":true}", token, &m, err) == AT_ERROR);
    CHECK(parse("{\"success\":true,\"result\":\"exploded\"}", token, &m, err) == AT_ERROR);
    CHECK_STR(err, "AudioTag: exploded");

    /* A title longer than the buffer is cut at a character boundary */
    char json[600], longtitle[200];
    memset(longtitle, 0, sizeof(longtitle));
    for (int i = 0; i < 60; i++) strcat(longtitle, "\xC3\xA4");     /* 60 x a-umlaut */
    snprintf(json, sizeof(json), "{\"success\":true,\"result\":\"found\",\"data\":[{\"confidence\":1,"
             "\"tracks\":[[\"%s\",\"B\",\"A\",2000]]}]}", longtitle);
    CHECK(parse(json, token, &m, err) == AT_FOUND);
    CHECK(strlen(m.title) == 94);

    /* A token that does not fit is not copied */
    char small[4] = "";
    CHECK(audiotag_parse("{\"success\":true,\"job_status\":\"wait\",\"token\":\"toolong\"}",
                         small, sizeof(small), &m, err, sizeof(err)) == AT_WAIT);
    CHECK_STR(small, "");
}

static void test_musicbrainz(void)
{
    char url[400];

    CHECK(musicbrainz_search_url(url, sizeof(url), "Queen", "A Night at the Opera"));
    CHECK_STR(url, "https://musicbrainz.org/ws/2/release-group/?fmt=json&limit=5&query="
                   "releasegroup%3A%22A%20Night%20at%20the%20Opera%22%20AND%20artist%3A%22Queen%22");

    /* Quotes and backslashes are escaped for the search, then for the URL */
    CHECK(musicbrainz_search_url(url, sizeof(url), "AC/DC", "\"Heroes\" \\ Bj\xC3\xB6rk"));
    CHECK(strstr(url, "releasegroup%3A%22%5C%22Heroes%5C%22%20%5C%5C%20Bj%C3%B6rk%22") != NULL);
    CHECK(strstr(url, "artist%3A%22AC%2FDC%22") != NULL);

    CHECK(musicbrainz_search_url(url, sizeof(url), "", "Album"));
    CHECK(strstr(url, "artist") == NULL);
    CHECK(!musicbrainz_search_url(url, sizeof(url), "Queen", ""));
    CHECK(!musicbrainz_search_url(url, 90, "Queen", "A Night at the Opera"));

    char ids[3][MBID_LEN];
    const char *good = "{\"count\":1,\"release-groups\":[{\"id\":\"6b47c9a0-b9e1-3df9-a5e8-50a6ce0dbdbd\","
                       "\"score\":100,\"title\":\"A Night at the Opera\"}]}";
    CHECK(musicbrainz_parse(good, ids, 3) == 1);
    CHECK_STR(ids[0], "6b47c9a0-b9e1-3df9-a5e8-50a6ce0dbdbd");
    CHECK(musicbrainz_parse(good, ids, 0) == 0);

    /* A single that has the name of the album comes first in the answer:
     * the album is tried first, then the compilation, then the single. A
     * poor match is left out, and so is whatever exceeds the limit.      */
    const char *many = "{\"release-groups\":["
        "{\"id\":\"11111111-1111-1111-1111-111111111111\",\"score\":100,\"primary-type\":\"Single\"},"
        "{\"id\":\"22222222-2222-2222-2222-222222222222\",\"score\":95,\"primary-type\":\"Album\","
            "\"secondary-types\":[\"Compilation\"]},"
        "{\"id\":\"33333333-3333-3333-3333-333333333333\",\"score\":70,\"primary-type\":\"Album\"},"
        "{\"id\":\"44444444-4444-4444-4444-444444444444\",\"score\":92,\"primary-type\":\"Album\"},"
        "{\"id\":\"55555555-5555-5555-5555-555555555555\",\"score\":91}]}";
    CHECK(musicbrainz_parse(many, ids, 3) == 3);
    CHECK_STR(ids[0], "44444444-4444-4444-4444-444444444444");
    CHECK_STR(ids[1], "22222222-2222-2222-2222-222222222222");
    CHECK_STR(ids[2], "11111111-1111-1111-1111-111111111111");
    CHECK(musicbrainz_parse(many, ids, 1) == 1);
    CHECK_STR(ids[0], "44444444-4444-4444-4444-444444444444");

    CHECK(musicbrainz_parse("{\"release-groups\":[{\"id\":\"6b47c9a0-b9e1-3df9-a5e8-50a6ce0dbdbd\","
                            "\"score\":60}]}", ids, 3) == 0);
    CHECK(musicbrainz_parse("{\"release-groups\":[{\"id\":\"../../etc/passwd?x=aaaaaaaaaaaaaaaaaaaaa\","
                            "\"score\":100}]}", ids, 3) == 0);
    CHECK(musicbrainz_parse("{\"release-groups\":[]}", ids, 3) == 0);
    CHECK(musicbrainz_parse("{\"error\":\"busy\"}", ids, 3) == 0);
    CHECK(musicbrainz_parse("nonsense", ids, 3) == 0);
}

static void test_icy(void)
{
    uint8_t buf[1 + 16 * 14];

    /* "StreamTitle='Queen - Bohemian Rhapsody';" is 41 bytes: three blocks */
    size_t n = icy_title_block(buf, sizeof(buf), "Queen - Bohemian Rhapsody");
    CHECK(n == 1 + 48 && buf[0] == 3);
    CHECK(memcmp(buf + 1, "StreamTitle='Queen - Bohemian Rhapsody';", 41) == 0);
    for (size_t i = 42; i < n; i++) CHECK(buf[i] == 0);

    /* No song: an empty title clears the display of the player */
    n = icy_title_block(buf, sizeof(buf), "");
    CHECK(n == 17 && buf[0] == 1);
    CHECK(memcmp(buf + 1, "StreamTitle='';\0", 16) == 0);

    /* Exactly one block: 15 fixed bytes and one character */
    n = icy_title_block(buf, sizeof(buf), "x");
    CHECK(n == 17 && buf[0] == 1);
    n = icy_title_block(buf, sizeof(buf), "xy");
    CHECK(n == 33 && buf[0] == 2);

    /* Nothing in the title may end the block early */
    n = icy_title_block(buf, sizeof(buf), "It's a';trap\n");
    CHECK(memcmp(buf + 1, "StreamTitle='It's a ;trap ';", 28) == 0);

    /* Too long: cut at a character boundary, never beyond the buffer */
    char longtitle[400] = "";
    for (int i = 0; i < 150; i++) strcat(longtitle, "\xC3\xA4");
    n = icy_title_block(buf, sizeof(buf), longtitle);
    CHECK(n == sizeof(buf) && buf[0] == 14);
    CHECK(memcmp(buf + 1 + 13 + 208, "';", 2) == 0);   /* 104 whole characters */

    uint8_t small[20];
    n = icy_title_block(small, sizeof(small), "A long title that does not fit");
    CHECK(n == 17 && small[0] == 1);
    CHECK(memcmp(small + 1, "StreamTitle='A';", 16) == 0);
    CHECK(icy_title_block(small, 16, "x") == 0);
}

int main(void)
{
    test_audiotag();
    test_musicbrainz();
    test_icy();
    if (s_failed) {
        printf("%d check(s) failed\n", s_failed);
        return 1;
    }
    printf("song_parse: all tests passed\n");
    return 0;
}
