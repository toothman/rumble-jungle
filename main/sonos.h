// SPDX-License-Identifier: MIT
/*
 * Sonos remote control: finds the speakers on the network and starts or
 * stops the stream on one of them via UPnP, without TuneIn, Home Assistant
 * or the Sonos app.
 *
 * All network traffic happens in one background task; the functions below
 * only queue a request and return immediately.
 */
#pragma once
#include <stdbool.h>
#include "cJSON.h"

/* Starts the background task. Call after settings_init(). */
void sonos_start(void);

void sonos_request_scan(void);
void sonos_request_play(void);
void sonos_request_stop(void);

/* {"state": "idle|starting|playing|stopping|error", "error": ""} */
cJSON *sonos_status_json(void);

/* {"scanning": bool, "scanned": bool, "speakers": [{"name","ip","uuid"}]} */
cJSON *sonos_speakers_json(void);
