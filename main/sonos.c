// SPDX-License-Identifier: MIT
/*
 * Sonos remote control via UPnP (see sonos.h).
 *
 * Finding speakers: an SSDP search yields the address of any speaker, and a
 * single speaker knows the whole household (GetZoneGroupState). Speakers in
 * another VLAN do not answer SSDP; for those the address is entered by hand.
 *
 * The selected speaker is remembered by its UUID as well, so it is found
 * again after the router assigned a new address.
 *
 * In a group only the coordinator accepts transport commands, so every
 * command goes to the coordinator of the group the speaker is in.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "lwip/sockets.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "app_config.h"
#include "settings.h"
#include "audio.h"
#include "network.h"
#include "sonos_xml.h"
#include "sonos.h"

#define SONOS_PORT         1400
#define MAX_SPEAKERS       32
#define MAX_RESPONDERS     32
#define MAX_RESPONSE       (256 * 1024)
#define TICK_MS            250
#define HTTP_TIMEOUT_MS    4000
#define SCAN_MS            2500
#define START_TIMEOUT_MS   10000
#define RETRY_DELAY_MS     5000
#define AUTOPLAY_ATTEMPTS  3
#define CHECK_INTERVAL_MS  10000

#define AVT_SERVICE  "urn:schemas-upnp-org:service:AVTransport:1"
#define AVT_PATH     "/MediaRenderer/AVTransport/Control"
#define ZGT_SERVICE  "urn:schemas-upnp-org:service:ZoneGroupTopology:1"
#define ZGT_PATH     "/ZoneGroupTopology/Control"
#define INSTANCE     "<InstanceID>0</InstanceID>"

static const char *TAG = "sonos";

typedef enum { ST_IDLE, ST_STARTING, ST_PLAYING, ST_STOPPING, ST_ERROR } state_t;
static const char *const k_state[] = { "idle", "starting", "playing", "stopping", "error" };

/* Requests from other tasks */
static volatile bool s_req_scan, s_req_play, s_req_stop;

/* Shared with the web server, guarded by s_lock */
static SemaphoreHandle_t s_lock;
static state_t s_state;
static char s_error[64];
static bool s_scanned;
static sonos_speaker_t s_found[MAX_SPEAKERS];
static int s_num_found;

/* Owned by the task */
static sonos_speaker_t s_work[MAX_SPEAKERS];
static char s_playing_on[16];           /* coordinator we started */
static char s_sel_ip[16], s_sel_uuid[32];   /* speaker the state belongs to */

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void set_state(state_t st, const char *error)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_state = st;
    strlcpy(s_error, error ? error : "", sizeof(s_error));
    xSemaphoreGive(s_lock);
    if (error) ESP_LOGW(TAG, "%s", error);
}

/* ------------------------------------------------------------------------ */
/* SOAP                                                                     */
/* ------------------------------------------------------------------------ */

/* Calls a UPnP action. Returns the response body (free it) or NULL. */
static char *soap(const char *ip, const char *path, const char *service, const char *action,
                  const char *args)
{
    static const char k_env[] =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
        "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
        "<u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>";
    char header[128];
    snprintf(header, sizeof(header), "\"%s#%s\"", service, action);

    char *body = NULL;
    const int body_len = asprintf(&body, k_env, action, service, args, action);
    if (body_len < 0) return NULL;

    const esp_http_client_config_t cfg = {
        .host = ip,
        .port = SONOS_PORT,
        .path = path,
        .method = HTTP_METHOD_POST,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .transport_type = HTTP_TRANSPORT_OVER_TCP,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    char *resp = NULL;
    size_t used = 0, cap = 0;
    int status = 0;
    bool ok = false;
    if (!c) goto out;
    esp_http_client_set_header(c, "Content-Type", "text/xml; charset=\"utf-8\"");
    esp_http_client_set_header(c, "SOAPACTION", header);
    esp_http_client_set_header(c, "Connection", "close");

    if (esp_http_client_open(c, body_len) != ESP_OK) goto out;
    if (esp_http_client_write(c, body, body_len) != body_len) goto out;
    if (esp_http_client_fetch_headers(c) < 0) goto out;
    status = esp_http_client_get_status_code(c);

    while (true) {
        if (cap - used < 1024) {
            cap = cap ? cap * 2 : 4096;
            char *bigger = cap <= MAX_RESPONSE ? realloc(resp, cap) : NULL;
            if (!bigger) goto out;
            resp = bigger;
        }
        const int n = esp_http_client_read(c, resp + used, cap - used - 1);
        if (n < 0) goto out;
        if (n == 0) break;
        used += n;
    }
    resp[used] = '\0';
    ok = status == 200;
    if (!ok) {
        char code[8];
        sonos_xml_text(resp, "errorCode", code, sizeof(code));
        ESP_LOGW(TAG, "%s: %s failed (HTTP %d, UPnP error %s)", ip, action, status, code);
    }

out:
    if (c) esp_http_client_cleanup(c);
    free(body);
    if (!ok) {
        free(resp);
        return NULL;
    }
    return resp;
}

static bool avt(const char *ip, const char *action, const char *args)
{
    char *r = soap(ip, AVT_PATH, AVT_SERVICE, action, args);
    const bool ok = r != NULL;
    free(r);
    return ok;
}

/* Reads one text element of an AVTransport response */
static bool avt_query(const char *ip, const char *action, const char *tag, char *out, size_t len)
{
    out[0] = '\0';
    char *r = soap(ip, AVT_PATH, AVT_SERVICE, action, INSTANCE);
    const bool ok = r && sonos_xml_text(r, tag, out, len);
    free(r);
    return ok;
}

/* Adds the household of the speaker at ip to s_work. Returns the new count,
 * or -1 if the speaker does not answer.                                    */
static int topology(const char *ip, int count)
{
    char *r = soap(ip, ZGT_PATH, ZGT_SERVICE, "GetZoneGroupState", "");
    if (!r) return -1;
    count = sonos_xml_topology(r, s_work, count, MAX_SPEAKERS);
    free(r);
    return count;
}

/* ------------------------------------------------------------------------ */
/* Discovery                                                                */
/* ------------------------------------------------------------------------ */

/* Sends an SSDP search and collects the addresses that answer */
static int ssdp_search(char ips[][16], int max)
{
    static const char k_search[] =
        "M-SEARCH * HTTP/1.1\r\n"
        "HOST: 239.255.255.250:1900\r\n"
        "MAN: \"ssdp:discover\"\r\n"
        "MX: 1\r\n"
        "ST: urn:schemas-upnp-org:device:ZonePlayer:1\r\n\r\n";
    /* Some networks filter multicast, so the search is broadcast as well */
    static const char *const k_dest[] = { "239.255.255.250", "255.255.255.255" };

    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0) return 0;
    const int yes = 1;
    const uint8_t ttl = 4;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof(yes));
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    const struct timeval tv = { .tv_usec = 200 * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    int count = 0;
    const int64_t start = now_ms();
    int64_t next_send = start;
    while (now_ms() - start < SCAN_MS) {
        /* UDP may get lost: repeat the search every 800 ms */
        if (now_ms() >= next_send) {
            next_send += 800;
            for (size_t i = 0; i < sizeof(k_dest) / sizeof(k_dest[0]); i++) {
                struct sockaddr_in to = {
                    .sin_family = AF_INET,
                    .sin_port = htons(1900),
                    .sin_addr.s_addr = inet_addr(k_dest[i]),
                };
                sendto(fd, k_search, sizeof(k_search) - 1, 0, (struct sockaddr *)&to, sizeof(to));
            }
        }
        char buf[768], ip[16];
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        const int n = recvfrom(fd, buf, sizeof(buf) - 1, 0, (struct sockaddr *)&from, &flen);
        if (n <= 0) continue;
        buf[n] = '\0';
        if (!strstr(buf, "ZonePlayer")) continue;   /* other UPnP devices */

        inet_ntoa_r(from.sin_addr, ip, sizeof(ip));
        bool known = false;
        for (int i = 0; i < count && !known; i++) known = !strcmp(ips[i], ip);
        if (!known && count < max) strcpy(ips[count++], ip);
    }
    close(fd);
    return count;
}

/* Fills s_work with every speaker on the network. Returns the count. */
static int discover(void)
{
    static char ips[MAX_RESPONDERS][16];
    const int responders = ssdp_search(ips, MAX_RESPONDERS);

    int count = 0;
    for (int i = 0; i < responders; i++) {
        /* Usually the first answer covers all; others are only asked if they
         * are in a different household (e.g. S1 next to S2)                */
        bool known = false;
        for (int k = 0; k < count && !known; k++) known = !strcmp(s_work[k].ip, ips[i]);
        if (known) continue;
        const int n = topology(ips[i], count);
        if (n >= 0) count = n;
    }
    ESP_LOGI(TAG, "%d answers, %d speakers", responders, count);
    return count;
}

static int by_name(const void *a, const void *b)
{
    return strcasecmp(((const sonos_speaker_t *)a)->name, ((const sonos_speaker_t *)b)->name);
}

static void scan(void)
{
    const int count = discover();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_num_found = 0;
    for (int i = 0; i < count; i++) {
        if (!s_work[i].hidden) s_found[s_num_found++] = s_work[i];
    }
    qsort(s_found, s_num_found, sizeof(s_found[0]), by_name);
    s_scanned = true;
    xSemaphoreGive(s_lock);
}

/* ------------------------------------------------------------------------ */
/* Selected speaker                                                         */
/* ------------------------------------------------------------------------ */

static const sonos_speaker_t *find_speaker(int count, const char *uuid, const char *ip)
{
    for (int i = 0; i < count; i++) {
        if (uuid[0] ? !strcmp(s_work[i].uuid, uuid) : !strcmp(s_work[i].ip, ip)) return &s_work[i];
    }
    return NULL;
}

/* Stores address, room name and UUID if they are new, unless the user has
 * picked another speaker in the meantime                                   */
static void remember(const sonos_settings_t *old, const sonos_speaker_t *sp)
{
    if (!strcmp(old->ip, sp->ip) && !strcmp(old->uuid, sp->uuid) && !strcmp(old->name, sp->name)) return;
    settings_t s;
    settings_get(&s);
    if (strcmp(s.sonos.ip, old->ip) != 0 || strcmp(s.sonos.uuid, old->uuid) != 0) return;

    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "sonos_ip", sp->ip);
    cJSON_AddStringToObject(o, "sonos_name", sp->name);
    cJSON_AddStringToObject(o, "sonos_uuid", sp->uuid);
    char err[64];
    if (settings_apply_json(o, SET_FROM_DEVICE, err, sizeof(err)) != ESP_OK) {
        ESP_LOGW(TAG, "%s", err);
    } else {
        /* Still the same speaker: the state stays as it is */
        strlcpy(s_sel_ip, sp->ip, sizeof(s_sel_ip));
        strlcpy(s_sel_uuid, sp->uuid, sizeof(s_sel_uuid));
        ESP_LOGI(TAG, "Speaker is %s at %s", sp->name, sp->ip);
    }
    cJSON_Delete(o);
}

/* Finds the group coordinator of the selected speaker */
static bool resolve(const sonos_settings_t *cfg, char coordinator[16])
{
    int count = topology(cfg->ip, 0);
    const sonos_speaker_t *sp = count > 0 ? find_speaker(count, cfg->uuid, cfg->ip) : NULL;
    if (!sp && cfg->uuid[0]) {
        ESP_LOGI(TAG, "%s is not at %s any more, searching", cfg->name, cfg->ip);
        count = discover();
        sp = find_speaker(count, cfg->uuid, cfg->ip);
    }
    if (!sp) return false;
    remember(cfg, sp);

    const sonos_speaker_t *co = find_speaker(count, sp->coordinator, sp->ip);
    strlcpy(coordinator, co ? co->ip : sp->ip, 16);
    return true;
}

/* ------------------------------------------------------------------------ */
/* Playback                                                                 */
/* ------------------------------------------------------------------------ */

/* True if our stream is loaded and playing (or about to) */
static bool plays_our_stream(const char *ip)
{
    network_info_t net;
    network_get_info(&net);
    char want[48], value[256];
    snprintf(want, sizeof(want), "//%s:%d" STREAM_PATH, net.ip, STREAM_PORT);
    if (!avt_query(ip, "GetMediaInfo", "CurrentURI", value, sizeof(value)) || !strstr(value, want)) {
        return false;
    }
    return avt_query(ip, "GetTransportInfo", "CurrentTransportState", value, sizeof(value)) &&
           (!strcmp(value, "PLAYING") || !strcmp(value, "TRANSITIONING"));
}

/* Loads the stream as a radio station, so that Sonos shows the station name
 * and does not try to seek or to detect the end of a file                  */
static bool set_uri(const char *ip, const char *title)
{
    static const char k_didl[] =
        "<DIDL-Lite xmlns:dc=\"http://purl.org/dc/elements/1.1/\" "
        "xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\" "
        "xmlns:r=\"urn:schemas-rinconnetworks-com:metadata-1-0/\" "
        "xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\">"
        "<item id=\"R:0/0/0\" parentID=\"R:0/0\" restricted=\"true\">"
        "<dc:title>%s</dc:title>"
        "<upnp:class>object.item.audioItem.audioBroadcast</upnp:class>"
        "<desc id=\"cdudn\" nameSpace=\"urn:schemas-rinconnetworks-com:metadata-1-0/\">"
        "SA_RINCON65031_</desc></item></DIDL-Lite>";

    network_info_t net;
    network_get_info(&net);
    char title_xml[200], didl[1024];
    sonos_xml_escape(title, title_xml, sizeof(title_xml));
    snprintf(didl, sizeof(didl), k_didl, title_xml);

    const size_t cap = 3072;
    char *meta = malloc(cap), *args = NULL;
    bool ok = false;
    if (meta && sonos_xml_escape(didl, meta, cap) &&
        asprintf(&args, INSTANCE "<CurrentURI>x-rincon-mp3radio://%s:%d" STREAM_PATH "</CurrentURI>"
                 "<CurrentURIMetaData>%s</CurrentURIMetaData>", net.ip, STREAM_PORT, meta) >= 0) {
        ok = avt(ip, "SetAVTransportURI", args);
        free(args);
    }
    free(meta);
    return ok;
}

static bool play(const settings_t *s)
{
    char ip[16];
    set_state(ST_STARTING, NULL);
    if (!resolve(&s->sonos, ip)) {
        set_state(ST_ERROR, "Speaker not reachable");
        return false;
    }
    if (!plays_our_stream(ip)) {
        if (!set_uri(ip, s->stream.name) || !avt(ip, "Play", INSTANCE "<Speed>1</Speed>")) {
            set_state(ST_ERROR, "Speaker rejected the stream");
            return false;
        }
        /* The speaker accepts any address; only its state tells if it could
         * actually open the stream                                         */
        char st[24] = "";
        const int64_t start = now_ms();
        while (strcmp(st, "PLAYING") != 0) {
            if (now_ms() - start > START_TIMEOUT_MS) {
                set_state(ST_ERROR, "Speaker cannot open the stream");
                return false;
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            avt_query(ip, "GetTransportInfo", "CurrentTransportState", st, sizeof(st));
        }
    }
    strlcpy(s_playing_on, ip, sizeof(s_playing_on));
    set_state(ST_PLAYING, NULL);
    ESP_LOGI(TAG, "Playing on %s", ip);
    return true;
}

/* Stops our stream; anything else that is playing is left alone */
static void stop(const settings_t *s)
{
    char ip[16];
    set_state(ST_STOPPING, NULL);
    if (!resolve(&s->sonos, ip)) {
        set_state(ST_ERROR, "Speaker not reachable");
        return;
    }
    if (plays_our_stream(ip) && !avt(ip, "Stop", INSTANCE)) {
        set_state(ST_ERROR, "Speaker did not stop");
        return;
    }
    set_state(ST_IDLE, NULL);
    ESP_LOGI(TAG, "Stopped");
}

/* ------------------------------------------------------------------------ */
/* Task                                                                     */
/* ------------------------------------------------------------------------ */

/* Signal on the input that is actually on air */
static bool on_air(void)
{
    audio_status_t a;
    audio_get_status(&a);
    switch (a.mix.active) {
    case ACTIVE_A:   return a.mix.signal[0];
    case ACTIVE_B:   return a.mix.signal[1];
    case ACTIVE_MIX: return a.mix.signal[0] || a.mix.signal[1];
    default:         return false;
    }
}

/* The user picked another speaker (or none): what we know about the old
 * one no longer applies. An address entered by hand is contacted once, to
 * learn the room name and to report a typo right away.                    */
static void selection_changed(const settings_t *s)
{
    strlcpy(s_sel_ip, s->sonos.ip, sizeof(s_sel_ip));
    strlcpy(s_sel_uuid, s->sonos.uuid, sizeof(s_sel_uuid));
    s_playing_on[0] = '\0';
    set_state(ST_IDLE, NULL);

    char coordinator[16];
    if (s->sonos.ip[0] && !s->sonos.uuid[0] && !resolve(&s->sonos, coordinator)) {
        set_state(ST_ERROR, "Speaker not reachable");
    }
}

static void sonos_task(void *arg)
{
    bool was_on_air = false;
    int attempts = 0;                   /* automatic starts left */
    int64_t next_attempt = 0, next_check = 0;

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));

        network_info_t net;
        network_get_info(&net);
        if (!net.ip[0]) continue;       /* requests wait for the network */

        if (s_req_scan) {
            scan();
            s_req_scan = false;         /* last: it also means "scanning" */
        }

        settings_t s;
        settings_get(&s);
        if (strcmp(s.sonos.ip, s_sel_ip) != 0 || strcmp(s.sonos.uuid, s_sel_uuid) != 0) {
            selection_changed(&s);
            attempts = 0;
            settings_get(&s);           /* room name and UUID may be new */
        }
        const bool selected = s.sonos.ip[0] != '\0';
        const bool signal = on_air();

        /* Only edges of the signal count: if somebody stops the speaker or
         * plays something else while the record is still running, that is
         * respected until the next record starts                           */
        const bool started = signal && !was_on_air;
        const bool ended = !signal && was_on_air;
        was_on_air = signal;

        if (started && selected && s.sonos.autoplay) {
            attempts = AUTOPLAY_ATTEMPTS;
            next_attempt = 0;
        }
        if (!signal || !selected || !s.sonos.autoplay) attempts = 0;

        if (s_req_stop || (ended && s.sonos.autostop)) {
            s_req_stop = false;
            attempts = 0;
            if (selected) stop(&s);
        }
        if (s_req_play || (attempts > 0 && now_ms() >= next_attempt)) {
            const bool manual = s_req_play;
            s_req_play = false;
            if (!selected)                attempts = 0;
            else if (play(&s) || manual)  attempts = 0;
            else                          attempts--;
            next_attempt = now_ms() + RETRY_DELAY_MS;
            next_check = now_ms() + CHECK_INTERVAL_MS;
        }

        /* Notice when somebody stops the speaker or plays something else */
        if (s_state == ST_PLAYING && now_ms() >= next_check) {
            if (!plays_our_stream(s_playing_on)) {
                ESP_LOGI(TAG, "%s plays something else or was stopped", s_playing_on);
                set_state(ST_IDLE, NULL);
            }
            next_check = now_ms() + CHECK_INTERVAL_MS;
        }
    }
}

/* ------------------------------------------------------------------------ */
/* Public API                                                               */
/* ------------------------------------------------------------------------ */

void sonos_request_scan(void) { s_req_scan = true; }
void sonos_request_play(void) { s_req_stop = false; s_req_play = true; }
void sonos_request_stop(void) { s_req_play = false; s_req_stop = true; }

cJSON *sonos_status_json(void)
{
    cJSON *o = cJSON_CreateObject();
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cJSON_AddStringToObject(o, "state", k_state[s_state]);
    cJSON_AddStringToObject(o, "error", s_error);
    xSemaphoreGive(s_lock);
    return o;
}

cJSON *sonos_speakers_json(void)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "scanning", s_req_scan);
    cJSON *list = cJSON_AddArrayToObject(o, "speakers");
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cJSON_AddBoolToObject(o, "scanned", s_scanned);
    for (int i = 0; i < s_num_found; i++) {
        cJSON *sp = cJSON_CreateObject();
        cJSON_AddStringToObject(sp, "name", s_found[i].name);
        cJSON_AddStringToObject(sp, "ip", s_found[i].ip);
        cJSON_AddStringToObject(sp, "uuid", s_found[i].uuid);
        cJSON_AddItemToArray(list, sp);
    }
    xSemaphoreGive(s_lock);
    return o;
}

void sonos_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    assert(s_lock);
    xTaskCreatePinnedToCore(sonos_task, "sonos", 10240, NULL, 3, NULL, NET_TASK_CORE);
}
