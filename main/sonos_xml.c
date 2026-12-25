// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sonos_xml.h"

bool sonos_xml_escape(const char *in, char *out, size_t len)
{
    size_t n = 0;
    for (; *in; in++) {
        const char *rep = NULL;
        switch (*in) {
        case '&':  rep = "&amp;";  break;
        case '<':  rep = "&lt;";   break;
        case '>':  rep = "&gt;";   break;
        case '"':  rep = "&quot;"; break;
        case '\'': rep = "&apos;"; break;
        }
        const size_t add = rep ? strlen(rep) : 1;
        if (n + add >= len) { out[n] = '\0'; return false; }
        if (rep) memcpy(out + n, rep, add);
        else     out[n] = *in;
        n += add;
    }
    out[n] = '\0';
    return true;
}

static char *put_utf8(char *w, unsigned long c)
{
    if (c < 0x80) {
        *w++ = c;
    } else if (c < 0x800) {
        *w++ = 0xC0 | (c >> 6);
        *w++ = 0x80 | (c & 0x3F);
    } else if (c < 0x10000) {
        *w++ = 0xE0 | (c >> 12);
        *w++ = 0x80 | ((c >> 6) & 0x3F);
        *w++ = 0x80 | (c & 0x3F);
    } else {
        *w++ = 0xF0 | (c >> 18);
        *w++ = 0x80 | ((c >> 12) & 0x3F);
        *w++ = 0x80 | ((c >> 6) & 0x3F);
        *w++ = 0x80 | (c & 0x3F);
    }
    return w;
}

void sonos_xml_unescape(char *s)
{
    static const struct { const char *ent; char c; } k_ent[] = {
        { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' },
    };
    char *w = s;
    while (*s) {
        if (*s == '&') {
            bool done = false;
            for (size_t i = 0; i < sizeof(k_ent) / sizeof(k_ent[0]) && !done; i++) {
                const size_t n = strlen(k_ent[i].ent);
                if (!strncmp(s, k_ent[i].ent, n)) {
                    *w++ = k_ent[i].c;
                    s += n;
                    done = true;
                }
            }
            if (!done && s[1] == '#') {
                const bool hex = s[2] == 'x' || s[2] == 'X';
                const char *digits = s + (hex ? 3 : 2);
                char *end;
                const unsigned long c = strtoul(digits, &end, hex ? 16 : 10);
                /* The result is never longer than the entity itself */
                if (end != digits && *end == ';' && c > 0 && c <= 0x10FFFF) {
                    w = put_utf8(w, c);
                    s = end + 1;
                    done = true;
                }
            }
            if (done) continue;
        }
        *w++ = *s++;
    }
    *w = '\0';
}

/* Copies n bytes, decodes entities and cuts at a UTF-8 character boundary */
static void copy_decoded(const char *src, size_t n, char *out, size_t len)
{
    char tmp[512];
    if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
    memcpy(tmp, src, n);
    tmp[n] = '\0';
    sonos_xml_unescape(tmp);

    size_t m = strlen(tmp);
    if (m >= len) {
        m = len - 1;
        while (m > 0 && ((unsigned char)tmp[m] & 0xC0) == 0x80) m--;
    }
    memcpy(out, tmp, m);
    out[m] = '\0';
}

bool sonos_xml_text(const char *xml, const char *tag, char *out, size_t len)
{
    char open[48], close[48];
    out[0] = '\0';
    snprintf(open, sizeof(open), "<%s>", tag);
    snprintf(close, sizeof(close), "</%s>", tag);
    const char *p = strstr(xml, open);
    if (!p) return false;
    p += strlen(open);
    const char *e = strstr(p, close);
    if (!e) return false;
    copy_decoded(p, e - p, out, len);
    return true;
}

/* Value of an attribute in the tag that spans [tag, end) */
static bool attr(const char *tag, const char *end, const char *name, char *out, size_t len)
{
    char pat[32];
    out[0] = '\0';
    const size_t n = snprintf(pat, sizeof(pat), " %s=\"", name);
    for (const char *p = tag; p + n < end; p++) {
        if (memcmp(p, pat, n) != 0) continue;
        p += n;
        const char *q = memchr(p, '"', end - p);
        if (!q) return false;
        copy_decoded(p, q - p, out, len);
        return true;
    }
    return false;
}

int sonos_xml_topology(char *xml, sonos_speaker_t *list, int count, int max)
{
    /* The topology is an XML document embedded as escaped text */
    sonos_xml_unescape(xml);

    char coordinator[32] = "";
    for (const char *p = xml; (p = strchr(p, '<')) != NULL; p++) {
        const char *end = strchr(p, '>');
        if (!end) break;
        if (!strncmp(p, "<ZoneGroup ", 11)) {
            attr(p, end, "Coordinator", coordinator, sizeof(coordinator));
            continue;
        }
        if (strncmp(p, "<ZoneGroupMember ", 17) != 0) continue;

        sonos_speaker_t sp = { 0 };
        char loc[96], flag[4];
        if (!attr(p, end, "UUID", sp.uuid, sizeof(sp.uuid)) ||
            !attr(p, end, "Location", loc, sizeof(loc)) ||
            sscanf(loc, "http://%15[0-9.]", sp.ip) != 1) {
            continue;
        }
        attr(p, end, "ZoneName", sp.name, sizeof(sp.name));
        sp.hidden = (attr(p, end, "Invisible", flag, sizeof(flag)) && flag[0] == '1') ||
                    (attr(p, end, "IsZoneBridge", flag, sizeof(flag)) && flag[0] == '1');
        memcpy(sp.coordinator, coordinator, sizeof(sp.coordinator));

        bool known = false;
        for (int i = 0; i < count && !known; i++) known = !strcmp(list[i].uuid, sp.uuid);
        if (!known && count < max) list[count++] = sp;
    }
    return count;
}
