#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""
Serves the web UI from web/ with a simulated device behind it, for working
on the UI without hardware and for the screenshots in docs/. Python 3
standard library only.

    ./tools/build_web.sh            # once, and after changing Tailwind classes
    python3 tools/mock_ui.py        # http://localhost:8080/

The simulated device has one input (--inputs 2 for two), plays a record on
input A, has found three Sonos speakers and remembers every setting you
change until it is stopped.
http://localhost:8080/demo shows three phone-sized pages side by side.
"""
import argparse
import json
import math
import re
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = {
    "/": ("web/index.html", "text/html; charset=utf-8"),
    "/index.html": ("web/index.html", "text/html; charset=utf-8"),
    "/app.js": ("web/app.js", "application/javascript"),
    "/app.css": ("web/.build/app.css", "text/css"),
}
VERSION = (ROOT / "version.txt").read_text().strip()
START = time.time()

SPEAKERS = [
    {"name": "Bedroom", "ip": "192.168.1.62", "uuid": "RINCON_CCCCCCCCCCCC01400"},
    {"name": "Kitchen", "ip": "192.168.1.61", "uuid": "RINCON_BBBBBBBBBBBB01400"},
    {"name": "Living Room", "ip": "192.168.1.60", "uuid": "RINCON_AAAAAAAAAAAA01400"},
]

# The settings table of main/settings.c, as far as the UI needs it
fields, settings = {}, {}


def number(key, name, value, lo, hi, step, unit=None):
    fields[key] = {"name": name, "min": lo, "max": hi, "step": step, **({"unit": unit} if unit else {})}
    settings[key] = value


def choice(key, name, value, options):
    fields[key] = {"name": name, "options": [{"value": v, "label": l} for v, l in options]}
    settings[key] = value


def text(key, name, value, maxlen=31):
    fields[key] = {"name": name, "maxlen": maxlen}
    settings[key] = value


def switch(key, name, value):
    fields[key] = {"name": name}
    settings[key] = value


switch("two_inputs", "Second Input", True)
choice("source_mode", "Source Mode", "auto", [("auto", "Auto"), ("a", "Input A"), ("b", "Input B"), ("mix", "Mix")])
choice("priority", "Priority Input", "a", [("a", "Input A"), ("b", "Input B")])
for i, (label, trim, thr) in zip("ab", [("Turntable", 0.0, -50), ("CD Player", -3.0, -55)]):
    text(f"in_{i}_name", f"Input {i.upper()} Name", label, 23)
    number(f"in_{i}_trim", f"Input {i.upper()} Trim", trim, -12, 12, 0.5, "dB")
    number(f"in_{i}_threshold", f"Input {i.upper()} Threshold", thr, -90, -10, 1, "dBFS")
number("signal_on_ms", "Signal On Delay", 1500, 100, 10000, 100, "ms")
number("signal_off_ms", "Signal Off Delay", 20000, 1000, 300000, 1000, "ms")
number("xfade_ms", "Crossfade Time", 300, 10, 3000, 10, "ms")
switch("rumble", "Rumble Filter", True)
number("rumble_freq", "Rumble Filter Frequency", 20, 10, 60, 1, "Hz")
switch("eq", "Equalizer", True)
for n, (freq, q, gain) in enumerate([(60, 0.7, 3.0), (250, 1.0, -1.5), (1000, 1.0, 0.0),
                                     (4000, 1.0, 1.0), (12000, 0.7, 2.5)], 1):
    number(f"eq{n}_gain", f"EQ {n} Gain", gain, -12, 12, 0.5, "dB")
    number(f"eq{n}_freq", f"EQ {n} Frequency", freq, 20, 20000, 1, "Hz")
    number(f"eq{n}_q", f"EQ {n} Q", q, 0.3, 5, 0.05)
number("output_gain", "Output Gain", 0.0, -24, 12, 0.5, "dB")
switch("auto_headroom", "Auto Headroom", True)
choice("bitrate", "Stream Bitrate", "192000",
       [(str(b * 1000), f"{b} kbit/s") for b in (128, 160, 192, 256, 320)])
text("stream_name", "Stream Name", "Rumble Jungle")
text("sonos_ip", "Sonos Speaker", SPEAKERS[2]["ip"], 15)
text("sonos_name", "Sonos Room", SPEAKERS[2]["name"])
text("sonos_uuid", "Sonos UUID", SPEAKERS[2]["uuid"])
switch("sonos_autoplay", "Sonos Auto Play", True)
switch("sonos_autostop", "Sonos Auto Stop", True)
switch("song_enabled", "Song Recognition", True)
text("song_api_key", "AudioTag API Key", "", 64)
switch("mqtt_enabled", "MQTT", True)
text("mqtt_uri", "Broker", "mqtt://homeassistant.local:1883", 95)
text("mqtt_user", "User", "rumble")
text("mqtt_password", "Password", "", 63)
text("mqtt_base_topic", "Base Topic", "rumble_jungle")
text("mqtt_discovery_prefix", "Discovery Prefix", "homeassistant")
text("device_name", "Device Name", "Rumble Jungle")
text("hostname", "Hostname", "rumble-jungle")
switch("dhcp", "DHCP", True)
for key, name in [("ip", "IP Address"), ("netmask", "Netmask"), ("gateway", "Gateway"), ("dns", "DNS Server")]:
    text(key, name, "", 15)
settings["mqtt_password_set"] = True
settings["song_api_key_set"] = True

state = {"rev": 1, "sonos": "playing", "scan_until": 0.0, "song_since": 0.0}

# The song the simulated record plays; the cover is drawn, not downloaded
COVER = ("data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'%3E"
         "%3Crect width='100' height='100' fill='%23ffc35c'/%3E%3Ccircle cx='68' cy='36' r='22' fill='%23ff6b5b'/%3E"
         "%3Cpath d='M0 100 L0 62 L30 40 L52 60 L74 46 L100 70 L100 100Z' fill='%2312301f'/%3E%3C/svg%3E")
SONG = {"title": "Night Train to Nowhere", "artist": "The Fern Collective", "album": "Canopy",
        "year": 1978, "cover": COVER}
NO_SONG = {"title": "", "artist": "", "album": "", "year": 0, "cover": ""}


def song_json():
    if not settings["song_enabled"]:
        return {"enabled": False, "state": "off", **NO_SONG, "error": ""}
    if not settings["song_api_key_set"]:
        return {"enabled": True, "state": "error", **NO_SONG, "error": "API key missing"}
    # "Recognise again" takes a moment, like the real thing
    age = time.time() - state["song_since"]
    if age < 2:
        return {"enabled": True, "state": "listening", **NO_SONG, "error": ""}
    if age < 4:
        return {"enabled": True, "state": "identifying", **NO_SONG, "error": ""}
    return {"enabled": True, "state": "found", **SONG, "error": ""}


def settings_json():
    return {"settings": settings, "fields": fields, "eq_bands": 5, "sample_rate": 44100,
            "settings_rev": state["rev"], "restart_required": False}


def status_json():
    t = time.time() - START
    level_a = -14 + 5 * math.sin(t * 2.3) * math.sin(t * 0.7)
    selected = bool(settings["sonos_ip"])
    return {
        "fw": VERSION, "idf": "v5.5.6", "uptime_s": int(t) + 93784, "hostname": settings["hostname"],
        "ip": "192.168.1.50", "netmask": "255.255.255.0", "gateway": "192.168.1.1",
        "mac": "e8:f6:0a:12:34:56", "link": True, "speed": 100,
        "stream_url": "http://192.168.1.50:8000/stream.aac",
        "listeners": 2 if state["sonos"] == "playing" and selected else 1,
        "clipping": False, "bitrate": int(settings["bitrate"]), "audio_running": True,
        "active_source": {"b": "b", "mix": "mix"}.get(settings["source_mode"], "a")
                         if settings["two_inputs"] else "a",
        "inputs": [{"name": settings["in_a_name"], "level": round(level_a, 1), "signal": True},
                   {"name": settings["in_b_name"], "level": round(-72 + math.sin(t), 1), "signal": False}
                   ][:2 if settings["two_inputs"] else 1],
        "mqtt": {"enabled": settings["mqtt_enabled"], "connected": settings["mqtt_enabled"], "error": "",
                 "device_id": "rumble_jungle_123456"},
        "sonos": {"state": state["sonos"] if selected else "idle", "error": ""},
        "song": song_json(),
        "heap_free": 412 * 1024, "psram_free": 31.2 * 1048576, "settings_rev": state["rev"],
        "restart_required": False,
    }


DEMO = """<!doctype html><meta charset="utf-8"><title>Rumble Jungle</title>
<style>body{margin:0;background:#06110c;display:flex;gap:35px}iframe{border:0;width:443px;height:957px}</style>
<iframe src="/#live"></iframe><iframe src="/#sound"></iframe><iframe src="/#connect"></iframe>"""


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, body, ctype="application/json", status=200):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(status)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = self.path.partition("?")[0]
        if path in FILES:
            name, ctype = FILES[path]
            file = ROOT / name
            if not file.exists():
                return self.send(b"Run tools/build_web.sh first\n", "text/plain", 500)
            return self.send(file.read_bytes(), ctype)
        if path == "/demo":
            return self.send(DEMO.encode(), "text/html; charset=utf-8")
        if path == "/api/status":
            return self.send(status_json())
        if path == "/api/settings":
            return self.send(settings_json())
        if path == "/api/sonos":
            scanning = time.time() < state["scan_until"]
            return self.send({"scanning": scanning, "scanned": not scanning,
                              "speakers": [] if scanning else SPEAKERS})
        self.send({"error": "not found"}, status=404)

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0)))
        path = self.path
        if path == "/api/settings":
            patch = json.loads(body or b"{}")
            unknown = [k for k in patch if k not in fields]
            if unknown:
                return self.send({"error": f"{unknown[0]}: unknown setting"}, status=400)
            if "sonos_ip" in patch and patch["sonos_ip"] and not re.fullmatch(r"(\d{1,3}\.){3}\d{1,3}", patch["sonos_ip"]):
                return self.send({"error": "sonos_ip: invalid value"}, status=400)
            if patch.get("sonos_ip") != settings["sonos_ip"] and "sonos_ip" in patch:
                state["sonos"] = "idle"
            settings.update(patch)
            if "mqtt_password" in patch:
                settings["mqtt_password_set"] = bool(patch["mqtt_password"])
                settings["mqtt_password"] = ""
            if "song_api_key" in patch:
                settings["song_api_key_set"] = bool(patch["song_api_key"])
                settings["song_api_key"] = ""
            state["rev"] += 1
            return self.send(settings_json())
        if path == "/api/eq/reset":
            for n, freq in enumerate([60, 250, 1000, 4000, 12000], 1):
                settings[f"eq{n}_gain"], settings[f"eq{n}_freq"] = 0.0, freq
            state["rev"] += 1
            return self.send(settings_json())
        if path == "/api/sonos/scan":
            state["scan_until"] = time.time() + 2.5
        elif path in ("/api/sonos/play", "/api/sonos/stop"):
            if not settings["sonos_ip"]:
                return self.send({"error": "no Sonos speaker selected"}, status=409)
            state["sonos"] = "playing" if path.endswith("play") else "idle"
        elif path == "/api/song/identify":
            if not settings["song_enabled"]:
                return self.send({"error": "song recognition is switched off"}, status=409)
            state["song_since"] = time.time()
        elif path not in ("/api/restart", "/api/factory_reset", "/api/ota"):
            return self.send({"error": "not found"}, status=404)
        self.send({"ok": True})

    do_PATCH = do_POST


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--inputs", type=int, choices=(1, 2), default=1,
                    help="one input like a new device (default) or two")
    args = ap.parse_args()
    settings["two_inputs"] = args.inputs == 2
    print(f"Rumble Jungle web UI with a simulated device: http://localhost:{args.port}/")
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
