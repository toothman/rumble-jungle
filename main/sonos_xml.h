// SPDX-License-Identifier: MIT
/*
 * The little bit of XML needed to talk to Sonos speakers. No ESP-IDF
 * dependencies, so it can be tested on a PC (test/).
 */
#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct {
    char name[32];          /* room name, UTF-8 */
    char ip[16];
    char uuid[32];          /* RINCON_... */
    char coordinator[32];   /* UUID of the group coordinator */
    bool hidden;            /* second speaker of a stereo pair, bridge, ... */
} sonos_speaker_t;

/* Escapes text for use in XML. Returns false if it did not fit. */
bool sonos_xml_escape(const char *in, char *out, size_t len);

/* Decodes entities in place. */
void sonos_xml_unescape(char *s);

/* Copies the decoded text of the first <tag>...</tag>. */
bool sonos_xml_text(const char *xml, const char *tag, char *out, size_t len);

/* Parses a GetZoneGroupState response (modified in place) and appends the
 * speakers that are not in the list yet. Returns the new count.           */
int sonos_xml_topology(char *xml, sonos_speaker_t *list, int count, int max);
