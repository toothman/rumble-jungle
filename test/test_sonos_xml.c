// SPDX-License-Identifier: MIT
/*
 * Host test for main/sonos_xml.c. Build and run with test/run.sh.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sonos_xml.h"

static int s_failed, s_checks;

#define CHECK(cond) do { \
        s_checks++; \
        if (!(cond)) { s_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } \
    } while (0)

#define CHECK_STR(got, want) do { \
        s_checks++; \
        if (strcmp((got), (want)) != 0) { \
            s_failed++; \
            printf("FAIL %s:%d: got \"%s\", want \"%s\"\n", __FILE__, __LINE__, (got), (want)); \
        } \
    } while (0)

/* Wraps a topology the way a speaker sends it: escaped XML inside XML */
static char *response(const char *topology)
{
    static const char k_head[] =
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body>"
        "<u:GetZoneGroupStateResponse xmlns:u=\"urn:schemas-upnp-org:service:ZoneGroupTopology:1\">"
        "<ZoneGroupState>";
    static const char k_tail[] =
        "</ZoneGroupState></u:GetZoneGroupStateResponse></s:Body></s:Envelope>";
    const size_t cap = strlen(topology) * 6 + sizeof(k_head) + sizeof(k_tail);
    char *out = malloc(cap);
    strcpy(out, k_head);
    CHECK(sonos_xml_escape(topology, out + strlen(out), cap - strlen(out)));
    strcat(out, k_tail);
    return out;
}

static const sonos_speaker_t *by_uuid(const sonos_speaker_t *list, int count, const char *uuid)
{
    for (int i = 0; i < count; i++) {
        if (!strcmp(list[i].uuid, uuid)) return &list[i];
    }
    return NULL;
}

#define MEMBER(uuid, ip, name, extra) \
    "<ZoneGroupMember UUID=\"" uuid "\" Location=\"http://" ip ":1400/xml/device_description.xml\" " \
    "ZoneName=\"" name "\" Icon=\"\" Configuration=\"1\" SoftwareVersion=\"85.0-64200\" " extra "/>"

/* A household as a real speaker reports it: a group of two rooms, a stereo
 * pair, a room with special characters, a home theatre and a bridge       */
static const char k_household[] =
    "<ZoneGroupState><ZoneGroups>"
    "<ZoneGroup Coordinator=\"RINCON_AAAAAAAAAAAA01400\" ID=\"RINCON_AAAAAAAAAAAA01400:1\">"
        MEMBER("RINCON_AAAAAAAAAAAA01400", "192.168.1.21", "Wohnzimmer", "")
        MEMBER("RINCON_BBBBBBBBBBBB01400", "192.168.1.22", "K\xC3\xBC" "che", "")
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_CCCCCCCCCCCC01400\" ID=\"RINCON_CCCCCCCCCCCC01400:7\">"
        MEMBER("RINCON_CCCCCCCCCCCC01400", "192.168.1.23", "Schlafzimmer", "ChannelMapSet=\"x\"")
        MEMBER("RINCON_DDDDDDDDDDDD01400", "192.168.1.24", "Schlafzimmer", "Invisible=\"1\"")
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_EEEEEEEEEEEE01400\" ID=\"RINCON_EEEEEEEEEEEE01400:3\">"
        MEMBER("RINCON_EEEEEEEEEEEE01400", "192.168.1.25", "Kids &amp; Co", "")
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_FFFFFFFFFFFF01400\" ID=\"RINCON_FFFFFFFFFFFF01400:9\">"
        "<ZoneGroupMember UUID=\"RINCON_FFFFFFFFFFFF01400\" "
            "Location=\"http://192.168.1.26:1400/xml/device_description.xml\" ZoneName=\"TV\">"
            "<Satellite UUID=\"RINCON_111111111111101400\" "
                "Location=\"http://192.168.1.27:1400/xml/device_description.xml\" "
                "ZoneName=\"TV\" Invisible=\"1\"/>"
        "</ZoneGroupMember>"
    "</ZoneGroup>"
    "<ZoneGroup Coordinator=\"RINCON_999999999999901400\" ID=\"RINCON_999999999999901400:0\">"
        MEMBER("RINCON_999999999999901400", "192.168.1.28", "BRIDGE", "IsZoneBridge=\"1\"")
    "</ZoneGroup>"
    "</ZoneGroups><VanishedDevices>"
        "<Device UUID=\"RINCON_000000000000001400\" ZoneName=\"Old\" Reason=\"sleeping\"/>"
    "</VanishedDevices></ZoneGroupState>";

static void test_escape(void)
{
    char buf[64];
    CHECK(sonos_xml_escape("Tom & \"Jerry\" <'s>", buf, sizeof(buf)));
    CHECK_STR(buf, "Tom &amp; &quot;Jerry&quot; &lt;&apos;s&gt;");

    /* Too small: reports it and still terminates the string */
    char small[8];
    CHECK(!sonos_xml_escape("a&b&c", small, sizeof(small)));
    CHECK(strlen(small) < sizeof(small));
    CHECK(sonos_xml_escape("", small, sizeof(small)));
    CHECK_STR(small, "");
    /* Exact fit, including the terminator */
    CHECK(sonos_xml_escape("a&b", small, 8));
    CHECK_STR(small, "a&amp;b");
    CHECK(!sonos_xml_escape("a&b", small, 7));
}

static void test_unescape(void)
{
    char a[] = "Tom &amp; &quot;Jerry&quot; &lt;&apos;s&gt;";
    sonos_xml_unescape(a);
    CHECK_STR(a, "Tom & \"Jerry\" <'s>");

    char b[] = "K&#252;che &#xFC; &#x20AC; &#128512;";
    sonos_xml_unescape(b);
    CHECK_STR(b, "K\xC3\xBC" "che \xC3\xBC \xE2\x82\xAC \xF0\x9F\x98\x80");

    /* Not entities: left alone */
    char c[] = "AT&T &unknown; &#; &#x; &#12 & &amp";
    sonos_xml_unescape(c);
    CHECK_STR(c, "AT&T &unknown; &#; &#x; &#12 & &amp");

    /* Only one level is decoded per call */
    char d[] = "Kids &amp;amp; Co";
    sonos_xml_unescape(d);
    CHECK_STR(d, "Kids &amp; Co");

    /* Out of range code points */
    char e[] = "&#0;&#x110000;";
    sonos_xml_unescape(e);
    CHECK_STR(e, "&#0;&#x110000;");
}

static void test_text(void)
{
    static const char k_xml[] =
        "<u:GetMediaInfoResponse><NrTracks>1</NrTracks>"
        "<CurrentURI>x-rincon-mp3radio://192.168.1.50:8000/stream.aac?a=1&amp;b=2</CurrentURI>"
        "<CurrentURIMetaData>&lt;CurrentURI&gt;no&lt;/CurrentURI&gt;</CurrentURIMetaData>"
        "<Empty></Empty></u:GetMediaInfoResponse>";
    char buf[128];
    CHECK(sonos_xml_text(k_xml, "CurrentURI", buf, sizeof(buf)));
    CHECK_STR(buf, "x-rincon-mp3radio://192.168.1.50:8000/stream.aac?a=1&b=2");
    CHECK(sonos_xml_text(k_xml, "NrTracks", buf, sizeof(buf)));
    CHECK_STR(buf, "1");
    CHECK(sonos_xml_text(k_xml, "Empty", buf, sizeof(buf)));
    CHECK_STR(buf, "");

    strcpy(buf, "stale");
    CHECK(!sonos_xml_text(k_xml, "Missing", buf, sizeof(buf)));
    CHECK_STR(buf, "");
    CHECK(!sonos_xml_text("<CurrentURI>never closed", "CurrentURI", buf, sizeof(buf)));
    CHECK_STR(buf, "");

    /* Too long for the buffer: cut, still terminated */
    char tiny[8];
    CHECK(sonos_xml_text(k_xml, "CurrentURI", tiny, sizeof(tiny)));
    CHECK_STR(tiny, "x-rinco");
}

static void test_household(void)
{
    sonos_speaker_t list[16];
    char *xml = response(k_household);
    const int n = sonos_xml_topology(xml, list, 0, 16);
    free(xml);
    CHECK(n == 7);      /* satellites and vanished devices are not members */

    const sonos_speaker_t *sp = by_uuid(list, n, "RINCON_AAAAAAAAAAAA01400");
    CHECK(sp != NULL);
    if (sp) {
        CHECK_STR(sp->name, "Wohnzimmer");
        CHECK_STR(sp->ip, "192.168.1.21");
        CHECK_STR(sp->coordinator, "RINCON_AAAAAAAAAAAA01400");
        CHECK(!sp->hidden);
    }
    /* Group member: UTF-8 name, coordinator is the other speaker */
    sp = by_uuid(list, n, "RINCON_BBBBBBBBBBBB01400");
    CHECK(sp != NULL);
    if (sp) {
        CHECK_STR(sp->name, "K\xC3\xBC" "che");
        CHECK_STR(sp->ip, "192.168.1.22");
        CHECK_STR(sp->coordinator, "RINCON_AAAAAAAAAAAA01400");
        CHECK(!sp->hidden);
    }
    /* Stereo pair: only one of the two is shown */
    sp = by_uuid(list, n, "RINCON_CCCCCCCCCCCC01400");
    CHECK(sp && !sp->hidden);
    sp = by_uuid(list, n, "RINCON_DDDDDDDDDDDD01400");
    CHECK(sp && sp->hidden);
    if (sp) CHECK_STR(sp->coordinator, "RINCON_CCCCCCCCCCCC01400");

    /* The name is escaped twice on the wire */
    sp = by_uuid(list, n, "RINCON_EEEEEEEEEEEE01400");
    CHECK(sp != NULL);
    if (sp) CHECK_STR(sp->name, "Kids & Co");

    /* Home theatre: the member that is not self-closing */
    sp = by_uuid(list, n, "RINCON_FFFFFFFFFFFF01400");
    CHECK(sp && !sp->hidden);
    if (sp) CHECK_STR(sp->ip, "192.168.1.26");
    CHECK(by_uuid(list, n, "RINCON_111111111111101400") == NULL);

    sp = by_uuid(list, n, "RINCON_999999999999901400");
    CHECK(sp && sp->hidden);
    CHECK(by_uuid(list, n, "RINCON_000000000000001400") == NULL);
}

static void test_append(void)
{
    sonos_speaker_t list[16];
    char *xml = response(k_household);
    int n = sonos_xml_topology(xml, list, 0, 16);
    free(xml);

    /* The same household again adds nothing */
    xml = response(k_household);
    CHECK(sonos_xml_topology(xml, list, n, 16) == n);
    free(xml);

    /* A second household (S1 next to S2) is appended */
    xml = response("<ZoneGroupState><ZoneGroups>"
                   "<ZoneGroup Coordinator=\"RINCON_222222222222201400\" ID=\"x\">"
                   MEMBER("RINCON_222222222222201400", "192.168.1.40", "Garage", "")
                   "</ZoneGroup></ZoneGroups></ZoneGroupState>");
    CHECK(sonos_xml_topology(xml, list, n, 16) == n + 1);
    free(xml);
    CHECK_STR(list[n].name, "Garage");
    CHECK_STR(list[n].coordinator, "RINCON_222222222222201400");

    /* A full list stays full */
    xml = response(k_household);
    CHECK(sonos_xml_topology(xml, list, 0, 3) == 3);
    free(xml);
}

static void test_long_names(void)
{
    sonos_speaker_t list[4];
    /* 40 x "ü" (80 bytes): cut to 15 whole characters, 30 bytes */
    char topo[1024] = "<ZoneGroupState><ZoneGroups><ZoneGroup Coordinator=\"RINCON_1\" ID=\"x\">"
                      "<ZoneGroupMember UUID=\"RINCON_1\" Location=\"http://10.0.0.1:1400/x\" ZoneName=\"";
    for (int i = 0; i < 40; i++) strcat(topo, "\xC3\xBC");
    strcat(topo, "\"/></ZoneGroup></ZoneGroups></ZoneGroupState>");
    char *xml = response(topo);
    CHECK(sonos_xml_topology(xml, list, 0, 4) == 1);
    free(xml);
    CHECK(strlen(list[0].name) == 30);
    CHECK(((unsigned char)list[0].name[29] & 0xC0) == 0x80);   /* ends with a whole character */

    /* 31 ASCII characters fit exactly, the 32nd is cut */
    strcpy(strstr(topo, "ZoneName=\"") + 10, "0123456789012345678901234567890X\"/></ZoneGroup>");
    xml = response(topo);
    CHECK(sonos_xml_topology(xml, list, 0, 4) == 1);
    free(xml);
    CHECK_STR(list[0].name, "0123456789012345678901234567890");
}

static void test_broken(void)
{
    sonos_speaker_t list[16];

    /* Cut off at every possible position: no crash, never more than the
     * complete document yields, and only complete members                 */
    char *full = response(k_household);
    const size_t len = strlen(full);
    for (size_t cut = 0; cut < len; cut++) {
        char *part = malloc(cut + 1);
        memcpy(part, full, cut);
        part[cut] = '\0';
        const int n = sonos_xml_topology(part, list, 0, 16);
        CHECK(n >= 0 && n <= 7);
        for (int i = 0; i < n; i++) {
            CHECK(list[i].uuid[0] && list[i].ip[0]);
        }
        free(part);
    }
    free(full);

    char empty[] = "";
    CHECK(sonos_xml_topology(empty, list, 0, 16) == 0);
    char fault[] = "<s:Fault><faultcode>s:Client</faultcode></s:Fault>";
    CHECK(sonos_xml_topology(fault, list, 0, 16) == 0);

    /* Members without an address or UUID are skipped */
    char *xml = response("<ZoneGroup Coordinator=\"A\" ID=\"x\">"
                         "<ZoneGroupMember UUID=\"A\" ZoneName=\"No address\"/>"
                         "<ZoneGroupMember Location=\"http://10.0.0.2:1400/x\" ZoneName=\"No UUID\"/>"
                         "<ZoneGroupMember UUID=\"B\" Location=\"https://host/x\" ZoneName=\"Odd\"/>"
                         "<ZoneGroupMember UUID=\"C\" Location=\"http://10.0.0.3:1400/x\"/>"
                         "</ZoneGroup>");
    CHECK(sonos_xml_topology(xml, list, 0, 16) == 1);
    free(xml);
    CHECK_STR(list[0].uuid, "C");
    CHECK_STR(list[0].name, "");
}

int main(void)
{
    test_escape();
    test_unescape();
    test_text();
    test_household();
    test_append();
    test_long_names();
    test_broken();
    printf("%d checks, %d failed\n", s_checks, s_failed);
    return s_failed ? 1 : 0;
}
